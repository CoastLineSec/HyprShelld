#include "component_folder_inbox.h"

#include "component/package_inspection_report.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <zip.h>

#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <memory>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

using namespace Components;

struct DirectoryCloser {
    void operator()(DIR *dir) const { ::closedir(dir); }
};
using Directory = std::unique_ptr<DIR, DirectoryCloser>;

Directory directory(int fd)
{
    auto *dir = fd >= 0 ? ::fdopendir(fd) : nullptr;
    if (!dir && fd >= 0) {
        ::close(fd);
    }
    return Directory(dir);
}

bool sameFile(const struct stat &a, const struct stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode
        && a.st_nlink == b.st_nlink && a.st_size == b.st_size
        && a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec
        && a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec;
}

Directory inboxDirectory(const QString &path, QString &error)
{
    const QFileInfo inbox(path);
    const QFileInfo parent(inbox.absolutePath());
    if (!inbox.isAbsolute() || path != QDir::cleanPath(path)
        || inbox.fileName().isEmpty() || parent.fileName().isEmpty()
        || path.contains(QChar::Null) || !QDir().mkpath(parent.absolutePath())) {
        error = QStringLiteral("The component inbox path is unavailable.");
        return {};
    }
    // The configured XDG data root is the anchor. Open or create the two
    // product-owned descendants relative to pinned directory descriptors.
    auto dir = directory(::open(QFile::encodeName(parent.absolutePath()).constData(),
                                O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (const auto &name : {parent.fileName(), inbox.fileName()}) {
        const auto encoded = QFile::encodeName(name);
        if (!dir || (::mkdirat(::dirfd(dir.get()), encoded.constData(), 0700) != 0
                     && errno != EEXIST)) {
            error = QStringLiteral("Cannot create the component inbox.");
            return {};
        }
        dir = directory(::openat(::dirfd(dir.get()), encoded.constData(),
                                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        struct stat info {};
        if (!dir || ::fstat(::dirfd(dir.get()), &info) != 0
            || info.st_uid != ::geteuid() || (info.st_mode & 0022) != 0) {
            error = QStringLiteral("The component inbox must use owned directories without symbolic links or shared write access.");
            return {};
        }
    }
    return dir;
}

int openBeneath(int parent, const QByteArray &name, int flags)
{
    struct open_how how {};
    how.flags = static_cast<quint64>(flags | O_CLOEXEC);
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_XDEV | RESOLVE_NO_SYMLINKS;
    return static_cast<int>(::syscall(SYS_openat2, parent, name.constData(), &how, sizeof(how)));
}

template <typename Visitor>
bool visitDirectory(DIR *dir, Visitor &&visitor, QString &error)
{
    for (;;) {
        errno = 0;
        auto *entry = ::readdir(dir);
        if (!entry) {
            if (errno == 0) {
                return true;
            }
            error = QStringLiteral("Cannot finish reading the component directory.");
            return false;
        }
        const QByteArray name(entry->d_name);
        if (name != "." && name != ".." && !visitor(name)) {
            return false;
        }
    }
}

struct FolderEntry {
    struct stat identity {};
    QByteArray data;
};

struct Snapshot {
    QMap<QString, FolderEntry> entries{};
    qint64 remaining = maximumComponentArchiveBytes;
    qint64 *scanBudget;
};

bool walkFolder(DIR *dir, const QString &prefix, Snapshot &snapshot, QString &error)
{
    const int dirFd = ::dirfd(dir);
    return visitDirectory(dir, [&](const QByteArray &name) {
        const auto part = QString::fromUtf8(name);
        const auto path = prefix + part;
        if (snapshot.entries.size() >= maximumComponentArchiveEntries
            || part.toUtf8() != name || !isCanonicalPackageFilePath(path)) {
            error = QStringLiteral("The folder contains an invalid path or too many entries.");
            return false;
        }
        const int pinned = openBeneath(dirFd, name, O_PATH | O_NOFOLLOW);
        if (pinned < 0) {
            error = QStringLiteral("Cannot safely open %1 inside the folder.").arg(path);
            return false;
        }
        const auto closePinned = qScopeGuard([pinned] { ::close(pinned); });
        FolderEntry entry;
        auto &info = entry.identity;
        if (::fstat(pinned, &info) != 0 || (info.st_mode & (S_ISUID | S_ISGID | S_ISVTX))) {
            error = QStringLiteral("The folder contains an unsafe entry at %1.").arg(path);
            return false;
        }
        if (S_ISDIR(info.st_mode)) {
            if (path != QStringLiteral("payload") && path != QStringLiteral("LICENSES")
                && !path.startsWith(QStringLiteral("payload/"))
                && !path.startsWith(QStringLiteral("LICENSES/"))) {
                error = QStringLiteral("Unsupported package directory %1.").arg(path);
                return false;
            }
            snapshot.entries.insert(path, entry);
            auto child = directory(::openat(pinned, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
            if (!child) {
                error = QStringLiteral("Cannot read directory %1.").arg(path);
                return false;
            }
            return walkFolder(child.get(), path + QLatin1Char('/'), snapshot, error);
        }
        if (!S_ISREG(info.st_mode) || info.st_nlink != 1 || !isAllowedComponentPackageFilePath(path)) {
            error = QStringLiteral("Only supported, ordinary, unlinked package files are allowed at %1.").arg(path);
            return false;
        }
        if (info.st_size < 0 || info.st_size > maximumComponentFileBytes
            || info.st_size > snapshot.remaining) {
            error = QStringLiteral("The folder exceeds the component snapshot size limit.");
            return false;
        }
        if (snapshot.scanBudget && info.st_size > *snapshot.scanBudget) {
            *snapshot.scanBudget = 0;
            error = QStringLiteral("The component inbox refresh exceeded its read limit.");
            return false;
        }
        snapshot.remaining -= info.st_size;
        if (snapshot.scanBudget) {
            *snapshot.scanBudget -= info.st_size;
        }
        // Reopen the pinned inode only after verifying its type. A replacement
        // in the source folder cannot redirect this open to a device or FIFO.
        QFile file(QStringLiteral("/proc/self/fd/%1").arg(pinned));
        if (!file.open(QIODevice::ReadOnly)) {
            error = QStringLiteral("Cannot read %1.").arg(path);
            return false;
        }
        entry.data = file.read(info.st_size + 1);
        struct stat after {};
        if (entry.data.size() != info.st_size || file.error() != QFileDevice::NoError
            || ::fstat(pinned, &after) != 0 || !sameFile(info, after)) {
            error = QStringLiteral("File %1 changed during inspection. Refresh to try again.").arg(path);
            return false;
        }
        snapshot.entries.insert(path, std::move(entry));
        return true;
    }, error);
}

bool stillCurrent(int inbox, const QByteArray &name, int root, const struct stat &rootIdentity,
                  const Snapshot &snapshot)
{
    struct stat current {};
    if (::fstatat(inbox, name.constData(), &current, AT_SYMLINK_NOFOLLOW) != 0
        || !sameFile(rootIdentity, current)) {
        return false;
    }
    for (auto it = snapshot.entries.cbegin(); it != snapshot.entries.cend(); ++it) {
        const int pinned = openBeneath(root, it.key().toUtf8(), O_PATH | O_NOFOLLOW);
        if (pinned < 0) {
            return false;
        }
        const auto closePinned = qScopeGuard([pinned] { ::close(pinned); });
        if (::fstat(pinned, &current) != 0 || !sameFile(it->identity, current)) {
            return false;
        }
    }
    return true;
}

bool writeSnapshotZip(const QString &output, const QMap<QString, FolderEntry> &entries)
{
    std::unique_ptr<zip_t, decltype(&zip_discard)> archive(
        zip_open(QFile::encodeName(output).constData(), ZIP_CREATE | ZIP_EXCL, nullptr), zip_discard);
    if (!archive) {
        return false;
    }
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
        auto name = it.key().toUtf8();
        const bool isDir = S_ISDIR(it->identity.st_mode);
        zip_int64_t index;
        if (isDir) {
            index = zip_dir_add(archive.get(), name.constData(), ZIP_FL_ENC_UTF_8);
        } else {
            auto *source = zip_source_buffer(archive.get(), it->data.constData(), it->data.size(), 0);
            if (!source) {
                return false;
            }
            index = zip_file_add(archive.get(), name.constData(), source, ZIP_FL_ENC_UTF_8);
            if (index < 0) {
                zip_source_free(source);
                return false;
            }
        }
        if (index < 0 || zip_file_set_dostime(archive.get(), index, 0, 33, 0) != 0
            || zip_set_file_compression(archive.get(), index, ZIP_CM_STORE, 0) != 0
            || zip_file_set_external_attributes(archive.get(), index, 0, ZIP_OPSYS_UNIX,
                    static_cast<zip_uint32_t>(isDir ? S_IFDIR | 0700 : S_IFREG | 0600) << 16) != 0) {
            return false;
        }
    }
    if (zip_close(archive.get()) != 0) {
        return false;
    }
    archive.release();
    return true;
}

} // namespace

QString componentFolderInboxPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("hyprshelld/plugins"));
}

QStringList listComponentFolders(const QString &inboxPath, QString &error)
{
    error.clear();
    auto dir = inboxDirectory(inboxPath, error);
    if (!dir) {
        return {};
    }
    QStringList names;
    int visited = 0;
    const bool complete = visitDirectory(dir.get(), [&](const QByteArray &raw) {
        if (++visited > maximumComponentArchiveEntries) {
            error = QStringLiteral("The inbox contains more than 512 entries.");
            return false;
        }
        struct stat info {};
        if (::fstatat(::dirfd(dir.get()), raw.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            error = QStringLiteral("The inbox changed while refreshing. Refresh again.");
            return false;
        }
        if (S_ISREG(info.st_mode)) {
            return true;
        }
        const auto name = QString::fromUtf8(raw);
        if (name.toUtf8() != raw || !isCanonicalPackageFilePath(name)) {
            // An unrepresentable name cannot identify a candidate over IPC.
            // Leave it untouched and continue discovering the other folders.
            return true;
        }
        if (names.size() >= 64) {
            error = QStringLiteral("The inbox contains more than 64 component folders.");
            return false;
        }
        names.append(name);
        return true;
    }, error);
    if (!complete) {
        return {};
    }
    names.sort();
    return names;
}

std::unique_ptr<QFile> snapshotComponentFolder(
    const QString &inboxPath, const QString &folderName, QString &archiveDigest,
    QString &error, qint64 *remainingReadBytes)
{
    error.clear();
    archiveDigest.clear();
    if (folderName.contains(QLatin1Char('/')) || !isCanonicalPackageFilePath(folderName)) {
        error = QStringLiteral("Invalid component folder name.");
        return {};
    }
    auto inbox = inboxDirectory(inboxPath, error);
    if (!inbox) {
        return {};
    }
    const auto name = folderName.toUtf8();
    const int inboxFd = ::dirfd(inbox.get());
    auto root = directory(openBeneath(inboxFd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
    struct stat rootIdentity {};
    if (!root || ::fstat(::dirfd(root.get()), &rootIdentity) != 0) {
        error = QStringLiteral("The inbox entry must be an accessible local folder without links.");
        return {};
    }

    Snapshot snapshot{.scanBudget = remainingReadBytes};
    if (!walkFolder(root.get(), {}, snapshot, error)) {
        return {};
    }
    if (!stillCurrent(inboxFd, name, ::dirfd(root.get()), rootIdentity, snapshot)) {
        error = QStringLiteral("The folder changed during inspection. Refresh to try again.");
        return {};
    }
    if (!snapshot.entries.contains(QStringLiteral("manifest.json"))) {
        error = QStringLiteral("The folder is missing its root manifest.json.");
        return {};
    }
    if (!snapshot.entries.contains(QStringLiteral("integrity.json"))) {
        QJsonObject hashes;
        for (auto it = snapshot.entries.cbegin(); it != snapshot.entries.cend(); ++it) {
            if (S_ISREG(it->identity.st_mode)) {
                hashes.insert(it.key(), QString::fromLatin1(
                    QCryptographicHash::hash(it->data, QCryptographicHash::Sha256).toHex()));
            }
        }
        FolderEntry integrity;
        integrity.data = QJsonDocument(QJsonObject{
            {QStringLiteral("integrityVersion"), 1},
            {QStringLiteral("algorithm"), QStringLiteral("sha256")},
            {QStringLiteral("files"), hashes}
        }).toJson(QJsonDocument::Compact);
        snapshot.entries.insert(QStringLiteral("integrity.json"), std::move(integrity));
    }

    QTemporaryDir staging;
    const auto output = staging.filePath(QStringLiteral("component.zip"));
    if (!staging.isValid() || !writeSnapshotZip(output, snapshot.entries)) {
        error = QStringLiteral("Cannot prepare the component folder for inspection.");
        return {};
    }
    auto result = std::make_unique<QFile>(output);
    if (!result->open(QIODevice::ReadOnly) || result->size() > maximumComponentArchiveBytes) {
        error = QStringLiteral("Cannot open a component folder snapshot within the archive size limit.");
        return {};
    }
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!digest.addData(result.get()) || !result->seek(0)) {
        error = QStringLiteral("Cannot finish the component folder snapshot.");
        return {};
    }
    archiveDigest = QString::fromLatin1(digest.result().toHex());
    return result;
}

} // namespace HyprShelld
