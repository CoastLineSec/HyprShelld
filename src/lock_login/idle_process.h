#pragma once

#include "config/idle_lock_config.h"
#include <QDBusConnection>
#include <QString>

namespace HyprShelld {

enum class IdleOwnerObservation { Clear, Conflict, Unknown };
[[nodiscard]] IdleOwnerObservation observeIdleProcesses(const QString &procRoot, qint64 ownedPid = 0);
[[nodiscard]] QByteArray renderIdleConfig(const IdleLockConfig &config, const QString &lockExecutable);
[[nodiscard]] bool idleReceiptMatches(const QString &runtimeRoot, qint64 pid, const IdleLockConfig &config);

struct IdleProcessPaths final {
    QString idleExecutable;
    QString lockExecutable;
    QString procRoot = QStringLiteral("/proc");
};

// Internal unit entrypoint: rechecks consent and competing owners, then execs
// upstream Hypridle. It never locks, unlocks, suspends or controls another unit.
int runIdleProcess(const IdleProcessPaths &paths, const QDBusConnection &connection);

} // namespace HyprShelld
