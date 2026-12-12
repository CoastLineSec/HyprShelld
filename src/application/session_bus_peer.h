#pragma once

#include <QDBusConnection>
#include <QString>

namespace HyprShelld {

// Identify a live bus sender by its managed user unit and/or installed executable.
[[nodiscard]] bool isSessionBusPeer(const QDBusConnection &bus, const QString &owner,
                                    const char *userUnit, const char *executable = nullptr);

} // namespace HyprShelld
