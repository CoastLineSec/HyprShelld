#pragma once

#include "draft_store.h"
#include "files/local_filesystem.h"
#include "files/secret_paths.h"
#include "note_library.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld::NoteLocalFile {

inline bool allowed(const QString &path)
{
    if (SecretPaths::Snapshot{}.excludes(path))
        return false;
    for (const auto &folder : {DraftStore::directoryPath(), NoteLibrary::directoryPath()})
        if (!folder.isEmpty() && (path == folder || path.startsWith(folder + '/')))
            return false;
    return true;
}

enum class Target { Folder, File };

inline int openPath(const QUrl &url, Target target)
{
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment())
        return -1;
    auto path = url.toLocalFile();
    if (QUrl::fromLocalFile(path) != url)
        return -1;
    if (target == Target::Folder && path.size() > 1 && path.endsWith('/'))
        path.chop(1);
    const auto name = QFile::encodeName(path);
    if (!path.startsWith('/') || path.contains(QChar::Null) || path != QDir::cleanPath(path)
        || QFile::decodeName(name) != path || !allowed(path))
        return -1;
    open_how how{};
    how.flags = O_CLOEXEC | (target == Target::Folder ? O_DIRECTORY | O_RDONLY : O_PATH);
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    const int fd = ::syscall(SYS_openat2, AT_FDCWD, name.constData(), &how, sizeof how);
    if (fd >= 0 && !localFilesystem(fd)) {
        ::close(fd);
        return -1;
    }
    return fd;
}

inline bool same(const struct stat &left, const struct stat &right)
{
    return left.st_dev == right.st_dev && left.st_ino == right.st_ino;
}

inline bool stillSelected(const QUrl &url, int folder)
{
    const int current = openPath(url, Target::Folder);
    if (current < 0)
        return false;
    const auto close = qScopeGuard([&] { ::close(current); });
    struct stat expected{}, actual{};
    return !::fstat(folder, &expected) && !::fstat(current, &actual) && same(expected, actual);
}

struct Entry {
    QByteArray name;
    struct stat created{};

    bool present(int folder) const
    {
        struct stat st{};
        return !::fstatat(folder, name.constData(), &st, AT_SYMLINK_NOFOLLOW) && same(st, created);
    }
};

inline bool writePrivate(int folder, Entry &entry, const QByteArray &bytes)
{
    const int fd = ::openat(folder, entry.name.constData(),
                            O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0)
        return false;
    const auto close = qScopeGuard([&] { ::close(fd); });
    auto &st = entry.created;
    if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()
        || (st.st_mode & 0777) != 0600 || st.st_nlink != 1)
        return false;
    QFile file;
    return file.open(fd, QIODevice::WriteOnly) && file.write(bytes) == bytes.size()
        && file.flush() && !::fsync(fd) && entry.present(folder);
}

} // namespace HyprShelld::NoteLocalFile
