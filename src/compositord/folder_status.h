#pragma once

#include "store.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <optional>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld::Compositor {

inline constexpr mode_t privateDirectoryMode = 0700;

[[nodiscard]] inline QString directoryProblem(
    const QString &path,
    const struct stat &info,
    const bool requirePrivate,
    const bool systemAncestor = false
)
{
    if (S_ISLNK(info.st_mode)) {
        return QStringLiteral("%1 is a symbolic link. Use a real folder.").arg(path);
    }
    if (!S_ISDIR(info.st_mode)) {
        return QStringLiteral("%1 is not a folder.").arg(path);
    }
    if (!systemAncestor && info.st_uid != ::geteuid()) {
        return QStringLiteral("%1 is owned by another user.").arg(path);
    }
    if ((info.st_mode & 0022) && !(systemAncestor && (info.st_mode & S_ISVTX))) {
        return requirePrivate
            ? QStringLiteral("%1 is writable by the group or others. Use mode 0700.").arg(path)
            : QStringLiteral("%1 is writable by the group or others.").arg(path);
    }
    if (requirePrivate && (info.st_mode & 0777) != privateDirectoryMode) {
        return QStringLiteral("%1 must have mode 0700.").arg(path);
    }
    return {};
}

// Advice is based only on evidence still in place. A linked or inaccessible
// parent must not be mistaken for an absent ownership or activation marker.
[[nodiscard]] inline std::optional<bool> managementEvidence(const StorePaths &paths)
{
    bool uncertain = false;
    for (const auto &path : {paths.ownershipPath(), paths.lastGoodPath(),
                             paths.activationPath(), paths.nextLoginPath()}) {
        const open_how how{.flags = O_PATH | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS};
        const int fd = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(),
                                 &how, sizeof how);
        if (fd >= 0) {
            ::close(fd);
            return true;
        }
        if (errno != ENOENT) uncertain = true;
    }
    if (uncertain) return std::nullopt;
    return false;
}

[[nodiscard]] inline QString missingPathMessage(const StorePaths &paths, const QStringList &missing)
{
    auto text = QStringLiteral("%1 is missing. Put it back to continue automatically.").arg(missing.first());
    const auto managed = managementEvidence(paths);
    if (!managed) return text;
    if (*managed && !std::ranges::all_of(missing, [&](const QString &path) {
            return path == paths.userCustomPath() || path == paths.managedConfigRoot
                || path == paths.configRoot;
        })) {
        return text + QStringLiteral(" HyprShelld cannot continue without it.");
    }
    return text + QStringLiteral(" If you removed it on purpose, use Restart for Compositor settings under Desktop services.");
}

} // namespace HyprShelld::Compositor
