#pragma once

#include "store.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <optional>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld::Compositor {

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
