#include "secret_documents.h"
#include "local_filesystem.h"
#include "secret_paths.h"

#include <QMimeDatabase>
#include <QObject>
#include <QScopeGuard>
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <linux/openat2.h>
#include <sys/syscall.h>

namespace HyprShelld::SecretDocuments {
namespace {
constexpr int maxItems = 4096;
constexpr qint64 minImage = 64LL << 20;

QString unavailable() { return QObject::tr("Choose an accessible local file or folder without links."); }
QString changed() { return QObject::tr("The file or folder changed. Refresh and try again."); }
QString writeError() { return QObject::tr("Could not save the file. Check permissions and available space."); }
QString occupied() { return QObject::tr("The destination already exists. Choose another name."); }
QString full() { return QObject::tr("Secret Folder supports up to 4,096 documents."); }

struct Descriptor {
    explicit Descriptor(int fd) : fd(fd) {}
    ~Descriptor() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY_MOVE(Descriptor)
    int fd;
};

bool validPath(const QString &path)
{
    return path.startsWith('/') && !path.contains(QChar::Null) && path == QDir::cleanPath(path)
        && QFile::decodeName(QFile::encodeName(path)) == path;
}

bool leaf(const QString &name)
{
    if (name.isEmpty() || name == "." || name == ".." || name == "lost+found" || name.contains('/')
        || name.contains('\\') || name.trimmed().isEmpty() || !name.isValidUtf16() || name.toUtf8().size() > 255)
        return false;
    for (const auto c : name) {
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
            || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

QString external(const QUrl &url)
{
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasFragment() || url.hasQuery())
        return {};
    const auto path = url.toLocalFile();
    return validPath(path) && !SecretPaths::protectedPath(path) ? path : QString{};
}

int directory(const QString &path, bool requirePrivate = true)
{
    if (!validPath(path))
        return -1;
    open_how how{};
    how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    const int fd = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how);
    if (fd < 0)
        return -1;
    struct stat info{};
    if (!::fstat(fd, &info) && localFilesystem(fd)
        && (!requirePrivate || (info.st_uid == ::geteuid() && !(info.st_mode & 0077))))
        return fd;
    ::close(fd);
    return -1;
}

bool same(const struct stat &a, const struct stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

bool current(int fd, const QString &path, bool requirePrivate)
{
    const Descriptor check(directory(path, requirePrivate));
    struct stat a{}, b{};
    return check.fd >= 0 && !::fstat(fd, &a) && !::fstat(check.fd, &b) && same(a, b);
}

bool regular(int dir, const QByteArray &name, struct stat &info)
{
    return dir >= 0 && !::fstatat(dir, name.constData(), &info, AT_SYMLINK_NOFOLLOW)
        && S_ISREG(info.st_mode) && info.st_nlink == 1 && info.st_uid == ::geteuid()
        && info.st_size >= 0;
}

QString revision(const struct stat &st)
{
    return QStringLiteral("%1-%2-%3-%4-%5").arg(st.st_dev).arg(st.st_ino).arg(st.st_size)
        .arg(st.st_ctim.tv_sec).arg(st.st_ctim.tv_nsec);
}

bool unchanged(const struct stat &a, const struct stat &b)
{
    return same(a, b) && a.st_size == b.st_size && a.st_ctim.tv_sec == b.st_ctim.tv_sec
        && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

int readFile(int dir, const QByteArray &name, struct stat &info)
{
    struct stat before{};
    if (!regular(dir, name, before))
        return -1;
    const auto fd = ::openat(dir, name.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd >= 0 && (::fstat(fd, &info) || !unchanged(before, info) || !localFilesystem(fd))) {
        ::close(fd);
        return -1;
    }
    return fd;
}

enum class Operation { Import, Export, Backup, Restore };

QString copyContent(int input, int output, const struct stat &original, bool image)
{
    QByteArray bytes(256 * 1024, Qt::Uninitialized);
    const auto wipe = qScopeGuard([&] { ::explicit_bzero(bytes.data(), bytes.size()); });
    const auto size = original.st_size;
    for (off_t offset = 0; offset < size;) {
        auto end = size;
        if (image) {
            // Only copy allocated data. A trailing hole still contributes to the
            // logical disk size, so preserve EOF separately after the last extent.
            const auto data = ::lseek(input, offset, SEEK_DATA);
            if (data < 0 && errno == ENXIO && offset > 0)
                break;
            if (data < 0)
                return QObject::tr("Cannot locate data in the encrypted image on this filesystem.");
            if (data < offset || data >= size || (!offset && data))
                return changed();
            end = ::lseek(input, data, SEEK_HOLE);
            // Some filesystems return EOF for every hole lookup. Refuse to
            // materialize a large sparse image when this mapping is unreliable.
            if (end < 0 || (!data && end == size && original.st_blocks < (size - minImage) / 512))
                return QObject::tr("This filesystem cannot identify unused space in the encrypted image.");
            if (end <= data || end > size)
                return changed();
            offset = data;
        }
        while (offset < end) {
            const auto n = ::pread(input, bytes.data(), qMin<qint64>(bytes.size(), end - offset), offset);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                return changed();
            for (ssize_t done = 0; done < n;) {
                const auto written = ::pwrite(output, bytes.constData() + done, n - done, offset + done);
                if (written < 0 && errno == EINTR)
                    continue;
                if (written <= 0)
                    return writeError();
                done += written;
            }
            offset += n;
        }
    }
    return image && ::ftruncate(output, size) ? writeError() : QString{};
}

QString copy(const QString &source, const QString &target, Operation action,
             const std::function<QString(qint64)> &ensureSpace = {})
{
    if (!validPath(source) || !validPath(target))
        return unavailable();
    const QFileInfo from(source), to(target);
    if (!leaf(from.fileName()) || !leaf(to.fileName()))
        return unavailable();
    const bool importing = action == Operation::Import || action == Operation::Restore;
    const bool image = action == Operation::Backup || action == Operation::Restore;
    const auto &outside = importing ? source : target;
    const auto inside = importing ? to.path() : from.path();
    if (outside.startsWith(inside + '/') || SecretPaths::protectedPath(outside))
        return unavailable();
    const Descriptor inputDir(directory(from.path(), !importing));
    const Descriptor outputDir(directory(to.path(), importing));
    const auto inputName = QFile::encodeName(from.fileName()), outputName = QFile::encodeName(to.fileName());
    struct stat original{}, existing{};
    const Descriptor input(readFile(inputDir.fd, inputName, original));
    if (input.fd < 0 || outputDir.fd < 0)
        return unavailable();
    if (image) {
        char header[8];
        if (original.st_size < minImage || ::pread(input.fd, header, sizeof header, 0) != sizeof header
            || std::memcmp(header, "LUKS\xba\xbe\0\2", sizeof header))
            return QObject::tr("Choose a LUKS2 backup of at least 64 MiB.");
    }
    if (!::fstatat(outputDir.fd, outputName.constData(), &existing, AT_SYMLINK_NOFOLLOW))
        return occupied();
    if (errno != ENOENT)
        return unavailable();

    // The output has no directory entry until the complete file is durable.
    // A crash or a full disk cannot leave a named partial plaintext export.
    const Descriptor output(::openat(outputDir.fd, ".", O_TMPFILE | O_WRONLY | O_CLOEXEC, 0600));
    if (output.fd < 0) {
        if (errno == EOPNOTSUPP || errno == EISDIR || errno == EINVAL)
            return QObject::tr("Choose a filesystem that supports private temporary files.");
        return writeError();
    }
    if (::fchmod(output.fd, 0600) || ::fstat(output.fd, &existing) || (existing.st_mode & 0777) != 0600)
        return writeError();
    if (action == Operation::Import && ensureSpace) {
        const auto error = ensureSpace(original.st_size);
        if (!error.isEmpty())
            return error;
    }
    if (const auto error = copyContent(input.fd, output.fd, original, image); !error.isEmpty())
        return error;
    if (::fsync(output.fd) || ::fstat(output.fd, &existing) || existing.st_size != original.st_size)
        return writeError();
    if (!regular(inputDir.fd, inputName, existing) || !unchanged(original, existing)
        || !current(inputDir.fd, from.path(), !importing) || !current(outputDir.fd, to.path(), importing)
        || SecretPaths::protectedPath(outside))
        return changed();

    const auto staged = QByteArray("/proc/self/fd/") + QByteArray::number(output.fd);
    if (::linkat(AT_FDCWD, staged.constData(), outputDir.fd, outputName.constData(), AT_SYMLINK_FOLLOW))
        return errno == EEXIST ? occupied() : writeError();
    return ::fsync(outputDir.fd) ? QObject::tr("The file was saved. Its folder could not be synchronized.") : QString{};
}
} // namespace

Result list(const QString &mount)
{
    Descriptor dir(directory(mount));
    auto *entries = dir.fd >= 0 ? ::fdopendir(dir.fd) : nullptr;
    if (!entries)
        return {{}, unavailable()};
    const auto close = qScopeGuard([&] { ::closedir(entries); });
    dir.fd = -1;
    Result result;
    for (;;) {
        errno = 0;
        const auto *entry = ::readdir(entries);
        if (!entry) {
            if (errno)
                return {{}, unavailable()};
            break;
        }
        const QByteArray bytes(entry->d_name);
        if (!bytes.isValidUtf8())
            continue;
        const auto name = QString::fromUtf8(bytes);
        struct stat file{};
        if (!leaf(name) || !regular(::dirfd(entries), bytes, file))
            continue;
        if (result.items.size() == maxItems) {
            result.error = full();
            break;
        }
        result.items.append(QVariantMap{{"name", name}, {"size", qint64(file.st_size)}, {"version", revision(file)}});
    }
    std::sort(result.items.begin(), result.items.end(), [](const auto &left, const auto &right) {
        return left.toMap().value("name").toString() < right.toMap().value("name").toString();
    });
    return result;
}

QString importFile(const QString &mount, const QUrl &source, const std::function<QString(qint64)> &ensureSpace)
{
    const auto path = external(source);
    if (path.isEmpty() || !validPath(mount))
        return unavailable();
    const auto contents = list(mount);
    if (!contents.error.isEmpty())
        return contents.error;
    if (contents.items.size() >= maxItems)
        return full();
    return copy(path, QDir(mount).filePath(QFileInfo(path).fileName()), Operation::Import, ensureSpace);
}

QString exportFile(const QString &mount, const QString &name, const QUrl &destination)
{
    if (!validPath(mount) || !leaf(name))
        return unavailable();
    return copy(QDir(mount).filePath(name), external(destination), Operation::Export);
}

QString remove(const QString &mount, const QString &name, const QString &version)
{
    const Descriptor dir(directory(mount));
    struct stat file{};
    if (!leaf(name) || !regular(dir.fd, QFile::encodeName(name), file))
        return unavailable();
    if (revision(file) != version)
        return changed();
    if (::unlinkat(dir.fd, QFile::encodeName(name).constData(), 0))
        return QObject::tr("Could not remove the document.");
    return ::fsync(dir.fd) ? QObject::tr("The document was removed. Its folder could not be synchronized.") : QString{};
}

bool canOpen(const QString &mount, const QString &name)
{
    if (!leaf(name))
        return false;
    const Descriptor dir(directory(mount));
    struct stat file{};
    const Descriptor input(readFile(dir.fd, QFile::encodeName(name), file));
    if (input.fd < 0 || (file.st_mode & 0111))
        return false;
    QByteArray header(16384, Qt::Uninitialized);
    const auto wipe = qScopeGuard([&] { ::explicit_bzero(header.data(), header.size()); });
    const auto length = ::read(input.fd, header.data(), header.size());
    if (length < 0)
        return false;
    header.truncate(length);
    auto prefix = QByteArrayView(header).trimmed();
    if (prefix.startsWith("\xef\xbb\xbf"))
        prefix = prefix.sliced(3).trimmed();
    if (prefix.startsWith("#!") || prefix.contains("[Desktop Entry]") || prefix.startsWith("MZ")
        || prefix.startsWith("\x7f" "ELF"))
        return false;
    const auto suffix = QFileInfo(name).suffix().toLower();
    const auto type = QMimeDatabase().mimeTypeForData(header).name();
    if (suffix == "txt" || suffix == "md" || suffix == "csv")
        return type == "text/plain" || type == "text/markdown" || type == "text/csv" || !file.st_size;
    static const QHash<QString, QString> allowed{
        {"pdf", "application/pdf"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},
        {"bmp", "image/bmp"}, {"webp", "image/webp"}, {"gif", "image/gif"}, {"tif", "image/tiff"},
        {"tiff", "image/tiff"}, {"odt", "application/vnd.oasis.opendocument.text"},
        {"ods", "application/vnd.oasis.opendocument.spreadsheet"},
        {"odp", "application/vnd.oasis.opendocument.presentation"},
        {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
        {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
        {"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"}};
    return allowed.contains(suffix) && type == allowed.value(suffix);
}

QString backup(const QString &image, const QUrl &destination)
{
    return copy(image, external(destination), Operation::Backup);
}

QString stageBackup(const QUrl &source, const QString &newImage)
{
    if (!validPath(newImage) || QFileInfo(newImage).fileName() != "restore.luks")
        return unavailable();
    return copy(external(source), newImage, Operation::Restore);
}
} // namespace HyprShelld::SecretDocuments
