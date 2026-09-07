#pragma once

#include <QString>

namespace HyprShelld {

// Runtime projection only: no clock, persistence, or image policy belongs here.
inline QString resolveAppearanceMode(const QString &preference,
                                     const QString &automaticSource,
                                     const QString &scheduledMode,
                                     const QString &desktopMode) {
  if (preference != QStringLiteral("automatic"))
    return preference == QStringLiteral("light") ? QStringLiteral("light")
                                                 : QStringLiteral("dark");
  if (automaticSource != QStringLiteral("desktop") &&
      (scheduledMode == QStringLiteral("light") ||
       scheduledMode == QStringLiteral("dark")))
    return scheduledMode;
  return desktopMode == QStringLiteral("light") ? QStringLiteral("light")
                                                : QStringLiteral("dark");
}

} // namespace HyprShelld
