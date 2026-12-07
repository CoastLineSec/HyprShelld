#pragma once

#include "launcher_favorites.h"

namespace HyprShelld::DockPin {

[[nodiscard]] inline bool isValid(const QStringView desktopId) {
  return desktopId.isEmpty() ||
      (LauncherFavorites::isValidDesktopId(desktopId) &&
       desktopId.size() > QStringView(u".desktop").size() &&
       desktopId.endsWith(u".desktop") && !desktopId.contains(u'/') &&
       desktopId != QStringLiteral(HYPRSHELLD_SETTINGS_DESKTOP_ID ".desktop"));
}

inline constexpr qsizetype maximumPins = LauncherFavorites::maximumDesktopIds;

[[nodiscard]] inline bool isValidList(const QStringList &pins) {
  if (pins.size() > maximumPins)
    return false;
  QSet<QString> seen;
  for (const auto &pin : pins) {
    if (pin.isEmpty() || !isValid(pin) || seen.contains(pin))
      return false;
    seen.insert(pin);
  }
  return true;
}

} // namespace HyprShelld::DockPin
