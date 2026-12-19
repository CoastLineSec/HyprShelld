#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

namespace HyprShelld::ConfigValues {

inline constexpr unsigned int minimumBarHeight = 24U;
inline constexpr unsigned int maximumBarHeight = 96U;
inline constexpr unsigned int defaultBarHeight = 40U;

inline const QString defaultStandaloneDockEdge = QStringLiteral("bottom");

inline const QString defaultBarEdge = QStringLiteral("top");
inline const QString defaultPanelVisibilityMode = QStringLiteral("always");

[[nodiscard]] inline bool isValidPanelEdge(const QString &edge) {
  return edge == defaultBarEdge || edge == defaultStandaloneDockEdge ||
         edge == QStringLiteral("left") || edge == QStringLiteral("right");
}

[[nodiscard]] inline bool isValidPanelVisibilityMode(const QString &mode) {
  return mode == defaultPanelVisibilityMode || mode == QStringLiteral("auto-hide") ||
         mode == QStringLiteral("dodge");
}

[[nodiscard]] inline QString panelVisibilityFromAutoHide(bool enabled) {
  return enabled ? QStringLiteral("auto-hide") : defaultPanelVisibilityMode;
}

inline constexpr unsigned int minimumDockIconSize = 24U;
inline constexpr unsigned int maximumDockIconSize = 96U;
inline constexpr unsigned int defaultDockIconSize = 42U;

[[nodiscard]] inline constexpr bool isValidDockIconSize(qint64 size) {
  return size >= minimumDockIconSize && size <= maximumDockIconSize;
}

inline constexpr unsigned int minimumDockItemSpacing = 0U;
inline constexpr unsigned int maximumDockItemSpacing = 32U;
inline constexpr unsigned int defaultDockItemSpacing = 8U;

[[nodiscard]] inline constexpr bool isValidDockItemSpacing(qint64 spacing) {
  return spacing >= minimumDockItemSpacing && spacing <= maximumDockItemSpacing;
}

inline constexpr unsigned int defaultTrayVisibleLimit = 0U;
inline constexpr unsigned int maximumTrayVisibleLimit = 20U;
inline constexpr unsigned int defaultTrayIconSpacing = 8U;
inline constexpr unsigned int maximumTrayIconSpacing = 20U;
inline const QString defaultTrayExpansion = QStringLiteral("popup");
inline const QString defaultTrayTint = QStringLiteral("none");
inline constexpr unsigned int defaultTrayTintStrength = 70U;
inline constexpr qsizetype maximumTrayIds = 256;

[[nodiscard]] inline bool isValidTrayAppearance(qint64 limit, qint64 spacing,
                                               const QString &expansion, const QString &tint,
                                               qint64 strength) {
  return limit >= 0 && limit <= maximumTrayVisibleLimit &&
         spacing >= 0 && spacing <= maximumTrayIconSpacing &&
         (expansion == defaultTrayExpansion || expansion == QStringLiteral("inline")) &&
         (tint == defaultTrayTint || tint == QStringLiteral("monochrome") ||
          tint == QStringLiteral("primary") || tint == QStringLiteral("secondary")) &&
         strength >= 0 && strength <= 100;
}

[[nodiscard]] inline bool isValidTrayId(const QString &id) {
  if (id.isEmpty() || id.size() > 256 || id != id.trimmed() || !id.isValidUtf16())
    return false;
  for (const auto codePoint : id.toUcs4()) {
    const auto category = QChar::category(codePoint);
    if (category == QChar::Other_Control || category == QChar::Other_Format ||
        category == QChar::Separator_Line || category == QChar::Separator_Paragraph)
      return false;
  }
  return true;
}

[[nodiscard]] inline bool isValidTrayIds(const QStringList &ids) {
  if (ids.size() > maximumTrayIds)
    return false;
  QSet<QString> seen;
  for (const auto &id : ids) {
    if (!isValidTrayId(id) || seen.contains(id))
      return false;
    seen.insert(id);
  }
  return true;
}

inline constexpr unsigned int minimumFrameRailThickness = 2U;
inline constexpr unsigned int maximumFrameRailThickness = 100U;
inline constexpr unsigned int defaultFrameRailThickness = 16U;

[[nodiscard]] inline constexpr bool isValidFrameRailThickness(qint64 thickness) {
  return thickness >= minimumFrameRailThickness && thickness <= maximumFrameRailThickness;
}

inline constexpr unsigned int minimumFrameInnerRadius = 0U;
inline constexpr unsigned int maximumFrameInnerRadius = 100U;
inline constexpr unsigned int defaultFrameInnerRadius = 23U;

[[nodiscard]] inline constexpr bool isValidFrameInnerRadius(qint64 radius) {
  return radius >= minimumFrameInnerRadius && radius <= maximumFrameInnerRadius;
}

inline const QString automaticBarAttachmentMode = QStringLiteral("automatic");
inline const QString alwaysAttachedBarMode = QStringLiteral("always-attached");

[[nodiscard]] inline bool isValidBarAttachmentMode(const QString &mode) {
  return mode == automaticBarAttachmentMode || mode == alwaysAttachedBarMode;
}

inline constexpr bool defaultShellBorderEnabled = true;
inline constexpr unsigned int minimumShellBorderWidth = 0U;
inline constexpr unsigned int maximumShellBorderWidth = 20U;
inline constexpr unsigned int defaultShellBorderWidth = 1U;
inline constexpr unsigned int minimumShellBorderRadius = 0U;
inline constexpr unsigned int maximumShellBorderRadius = 20U;
inline constexpr unsigned int defaultShellBorderRadius = 15U;
inline constexpr bool defaultSyncHyprlandWindowBorders = true;

inline constexpr unsigned int minimumShellSpacing = 0U;
inline constexpr unsigned int maximumShellSpacing = 32U;
inline constexpr unsigned int defaultShellInnerSpacing = 8U;
inline constexpr unsigned int defaultShellOuterSpacing = 12U;
inline constexpr bool defaultSyncHyprlandWindowSpacing = true;

inline const QString automaticAppearanceMode = QStringLiteral("automatic");
inline const QString lightAppearanceMode = QStringLiteral("light");
inline const QString darkAppearanceMode = QStringLiteral("dark");
// Preserve the established dark presentation when upgrading snapshots that
// predate the appearance-mode setting.
inline const QString defaultAppearanceMode = darkAppearanceMode;
inline const QString defaultMapProvider = QStringLiteral("ask");

[[nodiscard]] inline bool isValidMapProvider(const QString &provider) {
  return provider == defaultMapProvider || provider == QStringLiteral("apple") ||
         provider == QStringLiteral("google");
}

inline const QString defaultControlStyle = QStringLiteral("simple");

[[nodiscard]] inline bool isValidControlStyle(const QString &style) {
  return style == defaultControlStyle || style == QStringLiteral("fluid") ||
         style == QStringLiteral("structured") || style == QStringLiteral("precise");
}

inline const QString desktopAppearanceAutomationSource =
    QStringLiteral("desktop");
inline const QString scheduleAppearanceAutomationSource =
    QStringLiteral("schedule");
inline const QString nightLightAppearanceAutomationSource =
    QStringLiteral("night-light");
inline const QString defaultAppearanceAutomationSource =
    desktopAppearanceAutomationSource;

inline const QString timeScheduleMode = QStringLiteral("time");
inline const QString locationScheduleMode = QStringLiteral("location");
inline const QString defaultScheduleMode = timeScheduleMode;

inline const QString manualLocationSource = QStringLiteral("manual");
inline const QString geoclueLocationSource = QStringLiteral("geoclue");
inline const QString defaultLocationSource = manualLocationSource;

inline constexpr unsigned int minutesPerDay = 24U * 60U;
inline constexpr unsigned int maximumScheduleMinute = minutesPerDay - 1U;
inline constexpr unsigned int defaultAppearanceDarkStartMinute = 18U * 60U;
inline constexpr unsigned int defaultAppearanceLightStartMinute = 6U * 60U;
inline constexpr unsigned int defaultNightLightDarkStartMinute = 20U * 60U;
inline constexpr unsigned int defaultNightLightLightStartMinute = 6U * 60U;

inline constexpr unsigned int minimumNightLightTemperature = 2500U;
inline constexpr unsigned int maximumNightTemperature = 6000U;
inline constexpr unsigned int maximumNightLightTemperature = 10000U;
inline constexpr unsigned int defaultNightLightTemperature = 4000U;
inline constexpr unsigned int defaultNightLightDayTemperature = 6500U;
inline constexpr unsigned int minimumNightLightBrightness = 50U;
inline constexpr unsigned int maximumNightLightBrightness = 100U;

[[nodiscard]] inline constexpr bool isValidNightLightBrightness(
    const unsigned int value) {
  return value >= minimumNightLightBrightness &&
         value <= maximumNightLightBrightness;
}

[[nodiscard]] inline bool isValidAppearanceMode(const QString &mode) {
  return mode == automaticAppearanceMode || mode == lightAppearanceMode ||
         mode == darkAppearanceMode;
}

[[nodiscard]] inline bool
isValidAppearanceAutomationSource(const QString &source) {
  return source == desktopAppearanceAutomationSource ||
         source == scheduleAppearanceAutomationSource ||
         source == nightLightAppearanceAutomationSource;
}

[[nodiscard]] inline bool isValidScheduleMode(const QString &mode) {
  return mode == timeScheduleMode || mode == locationScheduleMode;
}

[[nodiscard]] inline bool isValidLocationSource(const QString &source) {
  return source == manualLocationSource || source == geoclueLocationSource;
}

} // namespace HyprShelld::ConfigValues
