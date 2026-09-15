#pragma once

#include <QString>

namespace HyprShelld {

struct LockProcessPaths {
    QString hyprlock;
    QString prepare;
    QString fallback;
    QString controls;
    QString controlHelper;
};

// Replaces this process with Hyprlock. Returns only on refusal or exec failure.
int runLockProcess(const LockProcessPaths &paths);

} // namespace HyprShelld
