#pragma once

#include "files/local_filesystem.h"
#include "files/secret_paths.h"

#include <QDir>
#include <QScopeGuard>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {

inline QString notepaddStateDirectory()
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return base.startsWith('/') ? QDir::cleanPath(base + "/hyprshelld/notepadd") : QString{};
}

// Returns an owned directory descriptor. Draft recovery additionally locks it
// for the session, while saved notes use SQLite's per-write serialization.
inline int openPrivateDatabase(const QString &path, const char *filename)
{
    if (path.isEmpty() || SecretPaths::protectedPath(path)
        || !QDir().mkpath(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return -1;

    open_how how{};
    how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
    how.resolve = RESOLVE_NO_SYMLINKS;
    const int directory = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how);
    if (directory < 0)
        return -1;
    auto failure = qScopeGuard([&] { ::close(directory); });
    struct stat st{};
    if (::fstat(directory, &st) || st.st_uid != ::geteuid() || (st.st_mode & 0077) || !localFilesystem(directory))
        return -1;

    // Check existing files without acquiring a descriptor whose close could
    // release another connection's SQLite locks in this process.
    for (const auto *suffix : {"-journal", "-wal", "-shm", ""}) {
        const auto name = QByteArray(filename) + suffix;
        int fd = ::openat(directory, name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0 && errno == ENOENT) {
            if (*suffix)
                continue;
            fd = ::openat(directory, name, O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
        }
        if (fd < 0)
            return -1;
        const auto close = qScopeGuard([&] { ::close(fd); });
        if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1
            || st.st_uid != ::geteuid() || (st.st_mode & 0077) || (st.st_mode & 0600) != 0600 || !localFilesystem(fd))
            return -1;
    }
    failure.dismiss();
    return directory;
}

} // namespace HyprShelld
