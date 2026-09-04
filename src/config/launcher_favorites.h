#pragma once

#include <QChar>
#include <QSet>
#include <QStringList>
#include <QStringView>
#include <QtTypes>

namespace HyprShelld::LauncherFavorites {

inline constexpr qsizetype maximumDesktopIds = 64;
inline constexpr qsizetype maximumDesktopIdCodeUnits = 512;

[[nodiscard]] inline bool isValidDesktopId(const QStringView desktopId) {
  if (desktopId.isEmpty() || desktopId.size() > maximumDesktopIdCodeUnits) {
    return false;
  }

  for (qsizetype index = 0; index < desktopId.size(); ++index) {
    char32_t scalar = desktopId.at(index).unicode();
    if (desktopId.at(index).isHighSurrogate()) {
      if (index + 1 >= desktopId.size() ||
          !desktopId.at(index + 1).isLowSurrogate()) {
        return false;
      }
      const auto highSurrogate = desktopId.at(index);
      ++index;
      scalar = QChar::surrogateToUcs4(highSurrogate, desktopId.at(index));
    } else if (desktopId.at(index).isLowSurrogate()) {
      return false;
    }

    if (QChar::category(scalar) == QChar::Other_Control) {
      return false;
    }
  }

  return true;
}

[[nodiscard]] inline bool isValid(const QStringList &desktopIds) {
  if (desktopIds.size() > maximumDesktopIds) {
    return false;
  }

  QSet<QString> seen;
  seen.reserve(desktopIds.size());
  for (const auto &desktopId : desktopIds) {
    if (!isValidDesktopId(desktopId) || seen.contains(desktopId)) {
      return false;
    }
    seen.insert(desktopId);
  }

  return true;
}

} // namespace HyprShelld::LauncherFavorites
