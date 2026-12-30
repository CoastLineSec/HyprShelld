#include "file_archive.h"
#include "secret_paths.h"
#include "transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QLocale>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtConcurrentRun>
#include <QtEndian>

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <zip.h>

namespace HyprShelld {
namespace {
constexpr int maxEntries = 4096;
constexpr int maxDepth = 32;
constexpr quint64 maxInput = 128ULL << 20;
constexpr quint64 maxZip = 160ULL << 20;
constexpr quint64 maxExpanded = 512ULL << 20;

struct Descriptor {
    explicit Descriptor(int fd) : fd(fd) {}
    ~Descriptor() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY(Descriptor)
    int fd;
};

using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
struct Report {
    QString error;
    QVariantList rows;
    quint64 total = 0;
};

QString unavailable() { return FileArchive::tr("An item changed or is unavailable. Refresh and try again."); }
QString invalid() { return FileArchive::tr("The ZIP is damaged, encrypted or uses an unsupported format."); }
QString unsafe() { return FileArchive::tr("Check for duplicate names, unsafe paths, links or special files."); }
QString tooLarge() { return FileArchive::tr("The archive exceeds the size, entry count or folder depth limit."); }
QString writeError() { return FileArchive::tr("Could not write the archive contents. Check free space and permissions."); }
QString stopped() { return FileArchive::tr("Cancelled. No output was saved."); }

bool validPart(const QString &name)
{
    if (name.trimmed().isEmpty() || name == "." || name == ".." || !name.isValidUtf16() || name.toUtf8().size() > 255)
        return false;
    for (const auto c : name)
        if (c == '/' || c == '\\' || c == ':' || c.category() == QChar::Other_Control)
            return false;
    return true;
}

// Reject case and normalization collisions, including a file used as a
// directory by another entry. An implicit folder may be declared once later.
struct Names {
    QHash<QString, QString> paths;
    QSet<QString> declared;

    bool add(const QString &name, bool directory)
    {
        if (name.size() > 2048 || name.count('/') >= maxDepth || declared.contains(name))
            return false;
        const auto parts = name.split('/');
        QString path;
        for (int i = 0; i < parts.size(); ++i) {
            const auto &part = parts[i];
            if (!validPart(part))
                return false;
            path += path.isEmpty() ? part : "/" + part;
            const auto key = path.normalized(QString::NormalizationForm_C).toCaseFolded();
            const auto kind = (directory || i + 1 < parts.size()) ? path + "/" : path;
            if (paths.contains(key) && paths.value(key) != kind)
                return false;
            paths.insert(key, kind);
            if (paths.size() > maxEntries)
                return false;
        }
        declared.insert(name);
        return true;
    }
};

int openFolder(int at, const QByteArray &path)
{
    return ::openat(at, path.constData(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
}

bool matches(int fd, const QVariantMap &expected)
{
    struct stat st{};
    return ::fstat(fd, &st) == 0 && Transfers::identity(st) == expected.value("identity").toString();
}

struct Builder {
    std::atomic_bool &stop;
    zip_t *zip;
    Names names;
    QList<QByteArray> buffers;
    quint64 size = 0;

    QString append(int at, const QByteArray &name, const QString &archiveName, const QString &identity,
                   const QVariant &modified = {})
    {
        if (stop)
            return stopped();
        struct stat original{};
        if (::fstatat(at, name.constData(), &original, AT_SYMLINK_NOFOLLOW) || Transfers::identity(original) != identity)
            return unavailable();
        const bool directory = S_ISDIR(original.st_mode);
        // Directory identities stay stable as siblings are added. Recheck the
        // selected folder's timestamp before accepting its current contents.
        if (directory && modified.isValid() && modified.toLongLong() !=
            qint64(original.st_mtim.tv_sec) * 1000 + original.st_mtim.tv_nsec / 1000000)
            return unavailable();
        if ((!directory && !S_ISREG(original.st_mode)) || !names.add(archiveName, directory))
            return unsafe();
        const Descriptor input(directory ? openFolder(at, name)
            : ::openat(at, name.constData(), O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_RDONLY));
        struct stat current{};
        if (::fstat(input.fd, &current) || Transfers::identity(current) != identity)
            return unavailable();
        const auto key = archiveName.toUtf8();
        if (directory) {
            const auto source = QFileInfo(QString("/proc/self/fd/%1").arg(input.fd)).symLinkTarget();
            if (source.isEmpty() || SecretPaths::Snapshot{}.excludes(source))
                return unsafe();
            if (zip_dir_add(zip, key.constData(), ZIP_FL_ENC_UTF_8) < 0)
                return writeError();
            Descriptor stream(::dup(input.fd));
            if (stream.fd < 0)
                return unavailable();
            DIR *dir = ::fdopendir(stream.fd);
            if (!dir)
                return unavailable();
            const auto close = qScopeGuard([&] { ::closedir(dir); });
            stream.fd = -1;
            for (;;) {
                errno = 0;
                const auto *entry = ::readdir(dir);
                if (!entry) {
                    if (errno)
                        return unavailable();
                    break;
                }
                const QByteArray part(entry->d_name);
                if (part == "." || part == "..")
                    continue;
                if (!part.isValidUtf8())
                    return unsafe();
                struct stat child{};
                if (::fstatat(input.fd, part.constData(), &child, AT_SYMLINK_NOFOLLOW))
                    return unavailable();
                if (auto error = append(input.fd, part, archiveName + "/" + QString::fromUtf8(part), Transfers::identity(child)); !error.isEmpty())
                    return error;
            }
        } else {
            if (quint64(original.st_size) > maxInput - size)
                return tooLarge();
            size += original.st_size;
            QFile file;
            if (!file.open(input.fd, QIODevice::ReadOnly))
                return unavailable();
            // libzip consumes file buffers at close. Holding this bounded
            // snapshot prevents a later path substitution during compression.
            buffers.append(file.read(original.st_size));
            const auto &buffer = buffers.last();
            if (buffer.size() != original.st_size)
                return unavailable();
            auto *source = zip_source_buffer(zip, buffer.constData(), buffer.size(), 0);
            if (!source)
                return writeError();
            if (zip_file_add(zip, key.constData(), source, ZIP_FL_ENC_UTF_8) < 0) {
                zip_source_free(source);
                return writeError();
            }
        }
        if (::fstat(input.fd, &current) || current.st_ctim.tv_sec != original.st_ctim.tv_sec
            || current.st_ctim.tv_nsec != original.st_ctim.tv_nsec)
            return unavailable();
        return {};
    }
};

QString createZip(int destination, const QString &path, const QVariantList &sources, std::atomic_bool &stop)
{
    Archive archive(zip_open(QFile::encodeName(path).constData(), ZIP_CREATE | ZIP_EXCL, nullptr), zip_discard);
    if (!archive)
        return writeError();
    Builder builder{stop, archive.get(), {}, {}};
    for (const auto &item : sources) {
        const auto source = item.toMap();
        const auto name = source.value("path").toString().section('/', -1);
        if (!validPart(name))
            return unsafe();
        if (auto error = builder.append(destination, QFile::encodeName(name), name,
                                        source.value("identity").toString(), source.value("modified")); !error.isEmpty())
            return error;
    }
    zip_register_cancel_callback_with_state(archive.get(), [](zip_t *, void *data) -> int {
        return static_cast<std::atomic_bool *>(data)->load();
    }, nullptr, &stop);
    if (zip_close(archive.get()))
        return stop ? stopped() : writeError();
    archive.release();
    const Descriptor result(::open(QFile::encodeName(path).constData(), O_NOFOLLOW | O_RDONLY | O_CLOEXEC));
    if (result.fd < 0 || ::fchmod(result.fd, 0600) || ::fsync(result.fd))
        return writeError();
    return {};
}

QString unpack(zip_t *zip, zip_uint64_t index, const QString &name, bool directory, quint64 size,
               int root, std::atomic_bool &stop)
{
    const auto parts = name.split('/');
    Descriptor at(::dup(root));
    for (int i = 0; i < parts.size() - (directory ? 0 : 1); ++i) {
        const auto part = QFile::encodeName(parts[i]);
        if (::mkdirat(at.fd, part.constData(), 0700) && errno != EEXIST)
            return writeError();
        const int child = openFolder(at.fd, part);
        if (child < 0)
            return writeError();
        ::close(at.fd);
        at.fd = child;
    }
    if (!directory) {
        const auto leaf = QFile::encodeName(parts.last());
        const Descriptor output(::openat(at.fd, leaf.constData(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (output.fd < 0)
            return writeError();
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen_index(zip, index, 0), zip_fclose);
        if (!file)
            return invalid();
        char buffer[65536];
        for (;;) {
            if (stop)
                return stopped();
            const auto count = zip_fread(file.get(), buffer, sizeof buffer);
            if (count < 0 || quint64(count) > size)
                return invalid();
            if (!count)
                break;
            if (::write(output.fd, buffer, count) != count)
                return writeError();
            size -= count;
        }
        if (size || zip_fclose(file.release()))
            return invalid();
        if (::fsync(output.fd))
            return writeError();
    }
    if (::fsync(at.fd))
        return writeError();
    return {};
}

// Bound the central directory before libzip allocates entry metadata. ZIP64,
// split archives and trailing data are outside these local archive limits.
bool boundedDirectory(int fd)
{
    struct stat st{};
    if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 22 || quint64(st.st_size) > maxZip)
        return false;
    const auto bytes = qMin<off_t>(65535 + 22, st.st_size);
    QByteArray tail(bytes, Qt::Uninitialized);
    if (::pread(fd, tail.data(), bytes, st.st_size - bytes) != bytes)
        return false;
    const auto pos = tail.lastIndexOf("PK\005\006");
    if (pos < 0 || pos + 22 > bytes)
        return false;
    const auto *end = tail.constData() + pos;
    const auto count = qFromLittleEndian<quint16>(end + 10);
    const auto span = qFromLittleEndian<quint32>(end + 12);
    const auto start = qFromLittleEndian<quint32>(end + 16);
    return qFromLittleEndian<quint32>(end + 4) == 0 && count == qFromLittleEndian<quint16>(end + 8)
        && count <= maxEntries && pos + 22 + qFromLittleEndian<quint16>(end + 20) == bytes
        && span <= 12 * 1024 * 1024 && quint64(start) + span == quint64(st.st_size - bytes + pos);
}

QString readZip(const QVariantMap &source, int destination, Report &result, std::atomic_bool &stop)
{
    const auto path = source.value("path").toString();
    if (!QDir::isAbsolutePath(path) || path.contains(QChar::Null) || SecretPaths::protectedPath(path))
        return unavailable();
    const Descriptor input(::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (!matches(input.fd, source))
        return unavailable();
    if (!boundedDirectory(input.fd))
        return invalid();
    Descriptor copy(::dup(input.fd));
    if (copy.fd < 0)
        return unavailable();
    Archive archive(zip_fdopen(copy.fd, ZIP_RDONLY | ZIP_CHECKCONS, nullptr), zip_discard);
    if (!archive)
        return invalid();
    copy.fd = -1;
    const auto count = zip_get_num_entries(archive.get(), 0);
    if (count < 0 || count > maxEntries)
        return tooLarge();
    Names names;
    for (zip_int64_t i = 0; i < count; ++i) {
        if (stop)
            return stopped();
        zip_stat_t entry{};
        zip_uint8_t platform{};
        zip_uint32_t attributes{};
        constexpr auto fields = ZIP_STAT_NAME | ZIP_STAT_SIZE | ZIP_STAT_ENCRYPTION_METHOD | ZIP_STAT_COMP_METHOD;
        if (zip_stat_index(archive.get(), i, 0, &entry) || (entry.valid & fields) != fields
            || entry.encryption_method != ZIP_EM_NONE || !entry.name
            || (entry.comp_method != ZIP_CM_STORE && entry.comp_method != ZIP_CM_DEFLATE)
            || zip_file_get_external_attributes(archive.get(), i, 0, &platform, &attributes))
            return invalid();
        const QByteArray bytes(entry.name);
        if (!bytes.isValidUtf8())
            return unsafe();
        const bool directory = bytes.endsWith('/');
        auto name = QString::fromUtf8(bytes);
        if (directory)
            name.chop(1);
        const auto type = (attributes >> 16) & S_IFMT;
        if ((type && type != (directory ? S_IFDIR : S_IFREG)) || !names.add(name, directory)
            || (directory && entry.size))
            return unsafe();
        if (entry.size > maxExpanded - result.total)
            return tooLarge();
        result.total += entry.size;
        result.rows.append(QVariantMap{{"path", name}, {"folder", directory},
            {"size", directory ? QString() : QLocale().formattedDataSize(entry.size)}});
        if (destination >= 0) {
            if (auto error = unpack(archive.get(), i, name, directory, entry.size, destination, stop); !error.isEmpty())
                return error;
        }
    }
    return matches(input.fd, source) ? QString() : unavailable();
}

QString process(const QVariantList &sources, const QVariantMap &folder, QString name,
                bool creating, Report &result, std::atomic_bool &stop)
{
    if (sources.isEmpty() || sources.size() > maxEntries)
        return unavailable();
    const auto source = sources.first().toMap();
    if (!creating && folder.isEmpty() && name.isEmpty())
        return readZip(source, -1, result, stop);
    const auto path = folder.value("path").toString();
    if (!QDir::isAbsolutePath(path) || path.contains(QChar::Null) || SecretPaths::protectedPath(path))
        return unavailable();
    if (creating && !name.isEmpty() && !name.endsWith(".zip", Qt::CaseInsensitive))
        name += ".zip";
    if (!validPart(name))
        return FileArchive::tr("Enter a single name without a slash or colon.");
    if (SecretPaths::protectedPath(QDir(path).filePath(name)))
        return unsafe();
    const auto bytes = QFile::encodeName(name);
    const Descriptor parent(openFolder(AT_FDCWD, QFile::encodeName(path)));
    if (!matches(parent.fd, folder))
        return unavailable();
    const auto conflict = FileArchive::tr("That name is already in use. Choose another name.");
    struct stat existing{};
    if (::fstatat(parent.fd, bytes.constData(), &existing, AT_SYMLINK_NOFOLLOW) == 0)
        return conflict;
    if (errno != ENOENT)
        return writeError();
    QTemporaryDir stage(QString("/proc/self/fd/%1/.hyprshelld-archive-XXXXXX").arg(parent.fd));
    if (!stage.isValid())
        return writeError();
    stage.setAutoRemove(false);
    const auto location = QDir(path).filePath(QFileInfo(stage.path()).fileName());
    const Descriptor workspace(openFolder(AT_FDCWD, QFile::encodeName(stage.path())));
    const auto finish = [&](const QString &message, bool keepContents = false) {
        struct stat actual{}, pinned{};
        const auto local = QFile::encodeName(stage.path());
        if (!::lstat(local.constData(), &actual) && workspace.fd >= 0 && !::fstat(workspace.fd, &pinned)
            && actual.st_ino == pinned.st_ino && actual.st_dev == pinned.st_dev) {
            // A lost directory rename can leave the extracted files
            // reachable at both paths. Never traverse that tree again.
            if (keepContents)
                ::rmdir(local.constData());
            else
                stage.remove();
        }
        if (::lstat(local.constData(), &actual) && errno == ENOENT)
            return message;
        return Transfers::withRecoveryFolder(message, location);
    };
    if (workspace.fd < 0)
        return finish(writeError());
    const auto unsupported = FileArchive::tr("This location does not support publishing archives safely.");
    if (creating) {
        if (const int error = Transfers::checkPublication(workspace.fd))
            return finish(error == EOPNOTSUPP ? unsupported : writeError());
        const auto output = QString("/proc/self/fd/%1/item").arg(workspace.fd);
        if (auto error = createZip(parent.fd, output, sources, stop); !error.isEmpty())
            return finish(error);
    } else {
        if (::mkdirat(workspace.fd, "item", 0700))
            return finish(writeError());
        const Descriptor output(openFolder(workspace.fd, "item"));
        if (output.fd < 0)
            return finish(writeError());
        if (auto error = readZip(source, output.fd, result, stop); !error.isEmpty())
            return finish(error);
    }
    if (stop)
        return finish(stopped());
    if (Transfers::describe(path).value("identity") != folder.value("identity"))
        return finish(unavailable());
    struct stat staged{};
    if (::fstatat(workspace.fd, "item", &staged, AT_SYMLINK_NOFOLLOW))
        return finish(writeError());
    if (const int error = Transfers::moveExclusive(workspace.fd, "item", staged, parent.fd, bytes)) {
        if (error == Transfers::Unconfirmed)
            return finish(Transfers::unconfirmedMessage(source.value("path").toString(),
                QDir(path).filePath(name), !creating), !creating);
        if (error == EOPNOTSUPP)
            return finish(unsupported);
        return finish(error == EEXIST || error == ENOTEMPTY ? conflict : writeError());
    }
    if (::fsync(parent.fd))
        return finish(FileArchive::tr("Saved. The destination could not be synchronized. Check the output."));
    return finish({});
}
}

void FileArchive::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (!enabled) {
        cancel();
        items_.clear();
        total_.clear();
        clearError();
    }
}

void FileArchive::clearError()
{
    error_.clear();
    emit changed();
}

void FileArchive::cancel()
{
    if (stop_)
        *stop_ = true;
}

void FileArchive::browse(const QVariantMap &source)
{
    run({source}, {}, {}, false);
}

void FileArchive::create(const QVariantList &sources, const QVariantMap &folder, const QString &name)
{
    run(sources, folder, name, true);
}

void FileArchive::extract(const QVariantMap &source, const QVariantMap &folder, const QString &name)
{
    if (!folder.isEmpty())
        run({source}, folder, name, false);
}

void FileArchive::run(const QVariantList &sources, const QVariantMap &folder, const QString &name, bool creating)
{
    if (!enabled_ || busy())
        return;
    const bool listing = !creating && folder.isEmpty();
    if (listing || creating) {
        items_.clear();
        total_.clear();
    }
    error_.clear();
    stop_ = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<Report>(this);
    connect(watcher, &QFutureWatcher<Report>::finished, this, [this, watcher, listing] {
        const auto report = watcher->result();
        watcher->deleteLater();
        stop_.reset();
        if (enabled_) {
            error_ = report.error;
            if (listing && error_.isEmpty()) {
                items_ = report.rows;
                total_ = QLocale().formattedDataSize(report.total);
            }
        }
        emit changed();
        if (enabled_ && !listing && error_.isEmpty())
            emit saved();
    });
    watcher->setFuture(QtConcurrent::run([sources, folder, name, creating, stop = stop_] {
        Report result;
        result.error = process(sources, folder, name, creating, result, *stop);
        return result;
    }));
    emit changed();
}

} // namespace HyprShelld
