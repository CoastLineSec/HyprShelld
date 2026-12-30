#pragma once

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {

// The parent contains sockets and session files owned by independent services.
// Never change the runtime root or a caller-supplied alternative directory.
inline bool ensureSharedRuntimeDirectory(const QString &path)
{
    if (!path.endsWith("/hyprshelld"))
        return false;
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty() || path != QDir(runtime).filePath("hyprshelld"))
        return false;

    constexpr int flags = O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_PATH;
    const int root = ::open(QFile::encodeName(runtime), flags);
    if (root < 0)
        return false;
    const auto closeRoot = qScopeGuard([root] { ::close(root); });
    struct stat st {};
    if (::fstat(root, &st) != 0 || st.st_uid != ::geteuid() || (st.st_mode & 0077))
        return false;
    if (::mkdirat(root, "hyprshelld", 0700) != 0 && errno != EEXIST)
        return false;

    const int shared = ::openat(root, "hyprshelld", flags);
    if (shared < 0)
        return false;
    const auto closeShared = qScopeGuard([shared] { ::close(shared); });
    if (::fstat(shared, &st) != 0 || st.st_uid != ::geteuid())
        return false;
    if ((st.st_mode & 07777) != 0700 && ::fchmodat(shared, "", 0700, AT_EMPTY_PATH) != 0)
        return false;
    struct stat current {};
    return ::fstatat(root, "hyprshelld", &current, AT_SYMLINK_NOFOLLOW) == 0
        && st.st_dev == current.st_dev && st.st_ino == current.st_ino
        && current.st_uid == ::geteuid() && (current.st_mode & 07777) == 0700;
}

} // namespace HyprShelld
