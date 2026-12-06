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

} // namespace HyprShelld::DockPin
