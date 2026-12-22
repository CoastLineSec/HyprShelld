#pragma once

#include "draft_store.h"
#include "files/local_filesystem.h"
#include "files/secret_paths.h"
#include "note_library.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>

#include <cerrno>
#include <cstdio>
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

inline bool unchanged(int folder, const QByteArray &name, const struct stat &expected, bool exchanged = false)
{
    struct stat now{};
    if (::fstatat(folder, name, &now, AT_SYMLINK_NOFOLLOW))
        return false;
    // Exchanging names changes ctime even when the contents stayed the same.
    return same(now, expected) && now.st_size == expected.st_size
        && now.st_nlink == expected.st_nlink && now.st_mode == expected.st_mode
        && now.st_mtim.tv_sec == expected.st_mtim.tv_sec && now.st_mtim.tv_nsec == expected.st_mtim.tv_nsec
        && (exchanged || (now.st_ctim.tv_sec == expected.st_ctim.tv_sec
                          && now.st_ctim.tv_nsec == expected.st_ctim.tv_nsec));
}

// Publish the staged file only over the confirmed version. If a different
// file wins the race, put it back and keep any unverified occupant intact.
inline QString publish(int folder, const Entry &staged, const QByteArray &name, const struct stat *original)
{
    const auto changed = NoteLibrary::tr("The destination changed. Choose the file again.");
    const auto failed = NoteLibrary::tr("Could not save the file. Check permissions and available space.");
    if (!staged.present(folder))
        return changed;
    if (!original) {
        if (::renameat2(folder, staged.name, folder, name, RENAME_NOREPLACE))
            return errno == EEXIST ? changed : failed;
    } else {
        if (!unchanged(folder, name, *original))
            return changed;
        const auto exchange = [&] { return ::renameat2(folder, staged.name, folder, name, RENAME_EXCHANGE); };
        if (exchange())
            return failed;
        if (!unchanged(folder, staged.name, *original, true)) {
            const Entry published{name, staged.created};
            if (!published.present(folder) || exchange())
                return NoteLibrary::tr("The destination changed. Check the folder for a recovery copy named %1.")
                    .arg(QString::fromLatin1(staged.name));
            return changed;
        }
        if (::unlinkat(folder, staged.name, 0))
            return NoteLibrary::tr("The file was saved. The previous file remains in the folder as %1.")
                .arg(QString::fromLatin1(staged.name));
    }
    if (::fsync(folder))
        return NoteLibrary::tr("The file was written but could not be synced to disk.");
    return {};
}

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
