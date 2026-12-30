#include "config_client.h"

#include "config/bluetooth_adapter.h"
#include "config/panel_layout.h"
#include "config/config_values.h"
#include "config/color_config.h"
#include "config/idle_lock_config.h"
#include "config/dock_pin.h"
#include "config/launcher_favorites.h"
#include "config/search_settings.h"
#include "config/time_preferences.h"
#include "config/lock_login_config.h"
#include "config/wallpaper_config.h"
#include "config1_interface.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QMetaType>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace HyprShelld {
namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Config1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");
const QString invalidSearchExperienceError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchExperience");
const QString invalidSearchFilesystemError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem");

const QString trayOperation = QStringLiteral("tray-preferences");

QVariantMap defaultTrayPreferences() {
  return {{QStringLiteral("visibleLimit"), ConfigValues::defaultTrayVisibleLimit},
          {QStringLiteral("iconSpacing"), ConfigValues::defaultTrayIconSpacing},
          {QStringLiteral("expansion"), ConfigValues::defaultTrayExpansion},
          {QStringLiteral("tint"), ConfigValues::defaultTrayTint},
          {QStringLiteral("tintStrength"), ConfigValues::defaultTrayTintStrength},
          {QStringLiteral("order"), QStringList{}},
          {QStringLiteral("hidden"), QStringList{}}};
}

std::optional<QVariantMap> decodeTrayPreferences(const QVariantMap &properties) {
  const auto limit = properties.value(QStringLiteral("TrayVisibleLimit"));
  const auto spacing = properties.value(QStringLiteral("TrayIconSpacing"));
  const auto expansion = properties.value(QStringLiteral("TrayExpansion"));
  const auto tint = properties.value(QStringLiteral("TrayTint"));
  const auto strength = properties.value(QStringLiteral("TrayTintStrength"));
  const auto order = properties.value(QStringLiteral("TrayOrder"));
  const auto hidden = properties.value(QStringLiteral("TrayHidden"));
  if (limit.metaType().id() != QMetaType::UInt ||
      spacing.metaType().id() != QMetaType::UInt ||
      expansion.metaType().id() != QMetaType::QString ||
      tint.metaType().id() != QMetaType::QString ||
      strength.metaType().id() != QMetaType::UInt ||
      order.metaType() != QMetaType::fromType<QStringList>() ||
      hidden.metaType() != QMetaType::fromType<QStringList>() ||
      !ConfigValues::isValidTrayAppearance(limit.toUInt(), spacing.toUInt(),
          expansion.toString(), tint.toString(), strength.toUInt()) ||
      !ConfigValues::isValidTrayIds(order.toStringList()) ||
      !ConfigValues::isValidTrayIds(hidden.toStringList()))
    return std::nullopt;
  return QVariantMap{{QStringLiteral("visibleLimit"), limit},
                     {QStringLiteral("iconSpacing"), spacing},
                     {QStringLiteral("expansion"), expansion},
                     {QStringLiteral("tint"), tint},
                     {QStringLiteral("tintStrength"), strength},
                     {QStringLiteral("order"), order},
                     {QStringLiteral("hidden"), hidden}};
}

QVariantList filesystemRootsToVariantList(const SearchFilesystemRoots &roots) {
  QVariantList values;
  values.reserve(roots.size());
  for (const auto &root : roots) {
    values.append(QVariantMap{
        {QStringLiteral("path"), root.path},
        {QStringLiteral("excludedRelativePathPrefixes"),
         root.excludedRelativePathPrefixes},
    });
  }
  return values;
}

bool variantListToFilesystemRoots(const QVariantList &values,
                                  SearchFilesystemRoots &roots) {
  SearchFilesystemRoots parsed;
  parsed.reserve(values.size());
  for (const auto &value : values) {
    if (value.metaType() != QMetaType::fromType<QVariantMap>()) {
      return false;
    }
    const auto object = value.toMap();
    if (object.size() != 2 || !object.contains(QStringLiteral("path")) ||
        !object.contains(QStringLiteral("excludedRelativePathPrefixes"))) {
      return false;
    }
    const auto path = object.value(QStringLiteral("path"));
    const auto exclusions =
        object.value(QStringLiteral("excludedRelativePathPrefixes"));
    if (path.metaType().id() != QMetaType::QString) {
      return false;
    }

    QStringList parsedExclusions;
    if (exclusions.metaType() == QMetaType::fromType<QStringList>()) {
      parsedExclusions = exclusions.toStringList();
    } else if (exclusions.metaType() == QMetaType::fromType<QVariantList>()) {
      const auto list = exclusions.toList();
      parsedExclusions.reserve(list.size());
      for (const auto &entry : list) {
        if (entry.metaType().id() != QMetaType::QString) {
          return false;
        }
        parsedExclusions.append(entry.toString());
      }
    } else {
      return false;
    }
    parsed.append({
        .path = path.toString(),
        .excludedRelativePathPrefixes = std::move(parsedExclusions),
    });
  }
  roots = std::move(parsed);
  return true;
}

} // namespace

ConfigClient::ConfigClient(QObject *parent)
    : ConfigClient(QDBusConnection::sessionBus(), parent) {}

ConfigClient::ConfigClient(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection)),
      barHeight_(ConfigValues::defaultBarHeight),
      dockIconSize_(ConfigValues::defaultDockIconSize),
      dockItemSpacing_(ConfigValues::defaultDockItemSpacing),
      trayPreferences_(defaultTrayPreferences()),
      frameRailThickness_(ConfigValues::defaultFrameRailThickness),
      frameInnerRadius_(ConfigValues::defaultFrameInnerRadius),
      standaloneDockEdge_(ConfigValues::defaultStandaloneDockEdge),
      standaloneBarEdge_(ConfigValues::defaultBarEdge),
      connectedFrameBarEdge_(ConfigValues::defaultBarEdge),
      connectedFrameDockEdge_(ConfigValues::defaultStandaloneDockEdge),
      standaloneBarVisibilityMode_(ConfigValues::defaultPanelVisibilityMode),
      dockVisibilityMode_(ConfigValues::defaultPanelVisibilityMode),
      barAttachmentMode_(ConfigValues::automaticBarAttachmentMode),
      shellBorderEnabled_(ConfigValues::defaultShellBorderEnabled),
      shellBorderWidth_(ConfigValues::defaultShellBorderWidth),
      shellBorderRadius_(ConfigValues::defaultShellBorderRadius),
      syncHyprlandWindowBorders_(
          ConfigValues::defaultSyncHyprlandWindowBorders),
      shellInnerSpacing_(ConfigValues::defaultShellInnerSpacing),
      shellOuterSpacing_(ConfigValues::defaultShellOuterSpacing),
      syncHyprlandWindowSpacing_(
          ConfigValues::defaultSyncHyprlandWindowSpacing),
      appearanceMode_(ConfigValues::defaultAppearanceMode),
      controlStyle_(ConfigValues::defaultControlStyle),
      mapProvider_(ConfigValues::defaultMapProvider),
      appearanceAutomationSource_(
          ConfigValues::defaultAppearanceAutomationSource),
      appearanceScheduleMode_(ConfigValues::defaultScheduleMode),
      appearanceDarkStartMinute_(
          ConfigValues::defaultAppearanceDarkStartMinute),
      appearanceLightStartMinute_(
          ConfigValues::defaultAppearanceLightStartMinute),
      appearanceLocationSource_(ConfigValues::defaultLocationSource),
      scheduledAppearanceMode_(QStringLiteral("system")),
      appearanceAutomationStatus_(QStringLiteral("desktop")),
      nightLightScheduleMode_(ConfigValues::defaultScheduleMode),
      nightLightDarkStartMinute_(
          ConfigValues::defaultNightLightDarkStartMinute),
      nightLightLightStartMinute_(
          ConfigValues::defaultNightLightLightStartMinute),
      nightLightLocationSource_(ConfigValues::defaultLocationSource),
      nightLightTemperature_(ConfigValues::defaultNightLightTemperature),
      nightLightDayTemperature_(ConfigValues::defaultNightLightDayTemperature),
      searchDefaultSurfaceMode_(SearchSettings::defaultSurfaceMode.toString()),
      searchWebEngine_(SearchSettings::defaultWebEngine.toString()),
      nightLightRuntimeState_(QStringLiteral("disabled")),
      nightLightStatus_(QStringLiteral("disabled")) {
  wallpaperSettings_ = wallpaperConfigToObject(WallpaperConfig()).toVariantMap();
  colorsSettings_ = colorConfigToObject(ColorConfig()).toVariantMap();
  connect(this, &ConfigClient::busyChanged, this, &ConfigClient::drainRememberedColors,
          Qt::QueuedConnection);
  connect(this, &ConfigClient::availableChanged, this, &ConfigClient::drainRememberedColors,
          Qt::QueuedConnection);
  qDBusRegisterMetaType<SearchFilesystemRoot>();
  qDBusRegisterMetaType<SearchFilesystemRoots>();
  interface_ = new OrgHyprshelldConfig1Interface(serviceName, objectPath,
                                                 connection_, this);

  serviceWatcher_ = new QDBusServiceWatcher(
      serviceName, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(serviceWatcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
          &ConfigClient::serviceOwnerChanged);

  connection_.connect(
      serviceName, objectPath, propertiesInterface,
      QStringLiteral("PropertiesChanged"), this,
      SLOT(propertiesChanged(QString, QVariantMap, QStringList)));

  refresh();
}

bool ConfigClient::available() const { return available_; }

bool ConfigClient::busy() const { return pendingOperations_ > 0; }

QVariantMap ConfigClient::wallpaperSettings() const { return wallpaperSettings_; }

bool ConfigClient::wallpaperSupported() const { return wallpaperSupported_; }
bool ConfigClient::wallpaperRotationSupported() const { return wallpaperRotationSupported_; }

QVariantMap ConfigClient::colorsSettings() const { return colorsSettings_; }

bool ConfigClient::colorsSupported() const { return colorsSupported_; }

QVariantList ConfigClient::recentColors() const { return recentColors_; }

uint ConfigClient::barHeight() const { return barHeight_; }
bool ConfigClient::dockEnabled() const { return dockEnabled_; }
bool ConfigClient::dockSupported() const { return available_ && dockSupported_; }
bool ConfigClient::notificationHistoryEnabled() const { return notificationHistoryEnabled_; }
bool ConfigClient::notificationHistorySupported() const { return available_ && notificationHistorySupported_; }
bool ConfigClient::batteryWarningsEnabled() const { return batteryWarningsEnabled_; }
QString ConfigClient::preferredBluetoothAdapter() const { return preferredBluetoothAdapter_; }
bool ConfigClient::preferredBluetoothAdapterSupported() const { return available_ && preferredBluetoothAdapterSupported_; }
bool ConfigClient::batteryWarningsSupported() const { return available_ && batteryWarningsSupported_; }
bool ConfigClient::hideLockScreenNotifications() const { return !lockNotificationPrivacySupported() || hideLockScreenNotifications_; }
bool ConfigClient::lockNotificationPrivacySupported() const { return available_ && lockNotificationPrivacySupported_; }
bool ConfigClient::connectedFrameEnabled() const { return connectedFrameEnabled_; }
bool ConfigClient::connectedFrameSupported() const { return available_ && connectedFrameSupported_; }
uint ConfigClient::dockIconSize() const { return dockIconSize_; }
bool ConfigClient::dockIconSizeSupported() const { return available_ && dockIconSizeSupported_; }
uint ConfigClient::minimumDockIconSize() const { return ConfigValues::minimumDockIconSize; }
uint ConfigClient::maximumDockIconSize() const { return ConfigValues::maximumDockIconSize; }
uint ConfigClient::defaultDockIconSize() const { return ConfigValues::defaultDockIconSize; }
uint ConfigClient::dockItemSpacing() const { return dockItemSpacing_; }
bool ConfigClient::dockItemSpacingSupported() const { return available_ && dockItemSpacingSupported_; }
uint ConfigClient::minimumDockItemSpacing() const { return ConfigValues::minimumDockItemSpacing; }
uint ConfigClient::maximumDockItemSpacing() const { return ConfigValues::maximumDockItemSpacing; }
uint ConfigClient::defaultDockItemSpacing() const { return ConfigValues::defaultDockItemSpacing; }
QVariantMap ConfigClient::trayPreferences() const { return trayPreferences_; }
bool ConfigClient::trayPreferencesSupported() const { return available_ && trayPreferencesSupported_; }
uint ConfigClient::frameRailThickness() const { return frameRailThickness_; }
bool ConfigClient::frameRailThicknessSupported() const { return available_ && frameRailThicknessSupported_; }
uint ConfigClient::minimumFrameRailThickness() const { return ConfigValues::minimumFrameRailThickness; }
uint ConfigClient::maximumFrameRailThickness() const { return ConfigValues::maximumFrameRailThickness; }
uint ConfigClient::defaultFrameRailThickness() const { return ConfigValues::defaultFrameRailThickness; }
uint ConfigClient::frameInnerRadius() const { return frameInnerRadius_; }
bool ConfigClient::frameInnerRadiusSupported() const { return available_ && frameInnerRadiusSupported_; }
uint ConfigClient::minimumFrameInnerRadius() const { return ConfigValues::minimumFrameInnerRadius; }
uint ConfigClient::maximumFrameInnerRadius() const { return ConfigValues::maximumFrameInnerRadius; }
uint ConfigClient::defaultFrameInnerRadius() const { return ConfigValues::defaultFrameInnerRadius; }
QStringList ConfigClient::dockPinnedDesktopIds() const { return dockPinnedDesktopIds_; }
uint ConfigClient::maximumDockPins() const {
  if (dockPinsSupported())
    return advertisedDockPinLimit_ ? advertisedDockPinLimit_ : 2;
  return dockPinSupported() ? 1 : 0;
}
bool ConfigClient::dockPinDropSupported() const { return dockPinReorderSupported() && dockPinDropSupported_; }
bool ConfigClient::dockPinReorderSupported() const { return dockPinsSupported() && advertisedDockPinLimit_ > 0; }
bool ConfigClient::dockPinsSupported() const { return available_ && dockPinsSupported_; }
QString ConfigClient::dockPinnedDesktopId() const { return dockPinnedDesktopIds_.value(0); }
bool ConfigClient::dockPinSupported() const { return available_ && dockPinSupported_; }
QString ConfigClient::standaloneBarOutput() const { return standaloneBarOutput_; }
bool ConfigClient::standaloneBarOutputSupported() const {
  return available_ && standaloneBarOutputSupported_;
}
QString ConfigClient::standaloneDockOutput() const { return standaloneDockOutput_; }
bool ConfigClient::standaloneDockOutputSupported() const {
  return available_ && standaloneDockOutputSupported_;
}
QString ConfigClient::standaloneBarEdge() const { return standaloneBarEdge_; }
bool ConfigClient::standaloneBarEdgeSupported() const { return available_ && standaloneBarEdgeSupported_; }
QString ConfigClient::connectedFrameBarEdge() const { return connectedFrameBarEdge_; }
bool ConfigClient::connectedFrameBarEdgeSupported() const { return available_ && connectedFrameBarEdgeSupported_; }
QString ConfigClient::connectedFrameDockEdge() const { return connectedFrameDockEdge_; }
bool ConfigClient::connectedFrameDockEdgeSupported() const { return available_ && connectedFrameDockEdgeSupported_; }
QString ConfigClient::standaloneBarVisibilityMode() const { return standaloneBarVisibilityMode_; }
bool ConfigClient::standaloneBarVisibilityModeSupported() const { return available_ && standaloneBarVisibilityModeSupported_; }
bool ConfigClient::standaloneBarAutoHide() const { return standaloneBarVisibilityMode_ != ConfigValues::defaultPanelVisibilityMode; }
bool ConfigClient::standaloneBarAutoHideSupported() const { return available_ && standaloneBarAutoHideSupported_; }
QString ConfigClient::dockVisibilityMode() const { return dockVisibilityMode_; }
bool ConfigClient::dockVisibilityModeSupported() const { return available_ && dockVisibilityModeSupported_; }
QString ConfigClient::standaloneDockEdge() const { return standaloneDockEdge_; }
bool ConfigClient::standaloneDockEdgeSupported() const {
  return available_ && standaloneDockEdgeSupported_;
}
QString ConfigClient::connectedFrameOutput() const { return connectedFrameOutput_; }
bool ConfigClient::connectedFrameOutputSupported() const {
  return available_ && connectedFrameOutputSupported_;
}
QString ConfigClient::barAttachmentMode() const { return barAttachmentMode_; }
bool ConfigClient::barAttachmentModeSupported() const {
  return available_ && barAttachmentModeSupported_;
}

bool ConfigClient::shellBorderEnabled() const { return shellBorderEnabled_; }

uint ConfigClient::shellBorderWidth() const { return shellBorderWidth_; }

uint ConfigClient::shellBorderRadius() const { return shellBorderRadius_; }

bool ConfigClient::syncHyprlandWindowBorders() const {
  return syncHyprlandWindowBorders_;
}

uint ConfigClient::shellInnerSpacing() const { return shellInnerSpacing_; }

uint ConfigClient::shellOuterSpacing() const { return shellOuterSpacing_; }

bool ConfigClient::syncHyprlandWindowSpacing() const {
  return syncHyprlandWindowSpacing_;
}

QString ConfigClient::appearanceMode() const { return appearanceMode_; }
bool ConfigClient::applicationThemesEnabled() const { return applicationThemesEnabled_; }
bool ConfigClient::applicationThemesSupported() const { return available_ && applicationThemesSupported_; }
QString ConfigClient::controlStyle() const { return controlStyle_; }
QString ConfigClient::mapProvider() const { return mapProvider_; }
bool ConfigClient::controlStyleSupported() const { return available_ && controlStyleSupported_; }
bool ConfigClient::mapProviderSupported() const { return available_ && mapProviderSupported_; }

QString ConfigClient::timeHourCycle() const { return timeHourCycle_; }
QString ConfigClient::timeLocale() const { return timeLocale_; }
bool ConfigClient::timeLeadingZero() const { return timeLeadingZero_; }
bool ConfigClient::timeShowPeriod() const { return timeShowPeriod_; }
bool ConfigClient::timeShowSeconds() const { return timeShowSeconds_; }
bool ConfigClient::timeShowSecondsSupported() const { return available_ && timeShowSecondsSupported_; }
QString ConfigClient::fontFamily() const { return fontFamily_; }
QString ConfigClient::iconTheme() const { return iconTheme_; }
bool ConfigClient::sharedTypographySupported() const { return available_ && sharedTypographySupported_; }
QVariantMap ConfigClient::lockLoginSettings() const {
  return lockLoginSettings_.isEmpty() ? lockLoginConfigToObject(LockLoginConfig()).toVariantMap() : lockLoginSettings_;
}
bool ConfigClient::lockLoginSettingsSupported() const { return available_ && lockLoginSettingsSupported_; }
QVariantMap ConfigClient::idleLockSettings() const {
  return idleLockSettings_.isEmpty() ? idleLockConfigToObject(IdleLockConfig()).toVariantMap() : idleLockSettings_;
}
bool ConfigClient::idleLockSettingsSupported() const { return available_ && idleLockSettingsSupported_; }
bool ConfigClient::timePreferencesSupported() const { return available_ && timePreferencesSupported_; }

QString ConfigClient::appearanceAutomationSource() const {
  return appearanceAutomationSource_;
}
QString ConfigClient::appearanceScheduleMode() const {
  return appearanceScheduleMode_;
}
uint ConfigClient::appearanceDarkStartMinute() const {
  return appearanceDarkStartMinute_;
}
uint ConfigClient::appearanceLightStartMinute() const {
  return appearanceLightStartMinute_;
}
QString ConfigClient::appearanceLocationSource() const {
  return appearanceLocationSource_;
}
bool ConfigClient::appearanceHasLocation() const {
  return appearanceHasLocation_;
}
double ConfigClient::appearanceLatitude() const { return appearanceLatitude_; }
double ConfigClient::appearanceLongitude() const {
  return appearanceLongitude_;
}
QString ConfigClient::scheduledAppearanceMode() const {
  return scheduledAppearanceMode_;
}

QString ConfigClient::effectiveAppearanceMode() const { return effectiveAppearanceMode_; }
bool ConfigClient::effectiveAppearanceSupported() const { return !effectiveAppearanceMode_.isEmpty(); }
QString ConfigClient::appearanceNextTransition() const {
  return appearanceNextTransition_;
}
QString ConfigClient::appearanceSunrise() const { return appearanceSunrise_; }
QString ConfigClient::appearanceSunset() const { return appearanceSunset_; }
QString ConfigClient::appearanceAutomationStatus() const {
  return appearanceAutomationStatus_;
}
bool ConfigClient::nightLightEnabled() const { return nightLightEnabled_; }
bool ConfigClient::nightLightAutomatic() const { return nightLightAutomatic_; }
QString ConfigClient::nightLightScheduleMode() const {
  return nightLightScheduleMode_;
}
uint ConfigClient::nightLightDarkStartMinute() const {
  return nightLightDarkStartMinute_;
}
uint ConfigClient::nightLightLightStartMinute() const {
  return nightLightLightStartMinute_;
}
QString ConfigClient::nightLightLocationSource() const {
  return nightLightLocationSource_;
}
bool ConfigClient::nightLightHasLocation() const {
  return nightLightHasLocation_;
}
double ConfigClient::nightLightLatitude() const { return nightLightLatitude_; }
double ConfigClient::nightLightLongitude() const {
  return nightLightLongitude_;
}
uint ConfigClient::nightLightTemperature() const {
  return nightLightTemperature_;
}
uint ConfigClient::nightLightDayTemperature() const {
  return nightLightDayTemperature_;
}
bool ConfigClient::nightLightGradual() const { return nightLightGradual_; }
bool ConfigClient::nightLightRoutineSupported() const {
  return available_ && nightLightRoutineSupported_;
}
uint ConfigClient::nightLightBrightness() const { return nightLightBrightness_; }
bool ConfigClient::nightLightTwilight() const { return nightLightTwilight_; }
QStringList ConfigClient::launcherFavoriteDesktopIds() const {
  return launcherFavoriteDesktopIds_;
}
QString ConfigClient::searchDefaultSurfaceMode() const {
  return searchDefaultSurfaceMode_;
}
bool ConfigClient::searchApplicationResultsEnabled() const {
  return searchApplicationResultsEnabled_;
}
bool ConfigClient::searchWebResultsEnabled() const {
  return searchWebResultsEnabled_;
}
QString ConfigClient::searchWebEngine() const { return searchWebEngine_; }
bool ConfigClient::searchFilesystemEnabled() const {
  return searchFilesystemEnabled_;
}
QVariantList ConfigClient::searchFilesystemRoots() const {
  return searchFilesystemRoots_;
}
bool ConfigClient::searchFilesystemIncludeHidden() const {
  return searchFilesystemIncludeHidden_;
}
bool ConfigClient::searchFilesystemFollowSymlinks() const {
  return searchFilesystemFollowSymlinks_;
}
bool ConfigClient::searchFilesystemIncludeNestedMounts() const {
  return searchFilesystemIncludeNestedMounts_;
}
bool ConfigClient::searchFilesystemAllowRemoteFilesystems() const {
  return searchFilesystemAllowRemoteFilesystems_;
}
bool ConfigClient::searchFilesystemSearchTextAndMarkupContents() const {
  return searchFilesystemSearchTextAndMarkupContents_;
}
bool ConfigClient::searchFilesystemSearchSourceCodeContents() const {
  return searchFilesystemSearchSourceCodeContents_;
}
bool ConfigClient::searchFilesystemSearchDocumentContents() const {
  return searchFilesystemSearchDocumentContents_;
}
bool ConfigClient::searchFilesystemSearchDocumentProperties() const {
  return searchFilesystemSearchDocumentProperties_;
}
bool ConfigClient::searchFilesystemSearchMediaMetadata() const {
  return searchFilesystemSearchMediaMetadata_;
}
bool ConfigClient::searchFilesystemSearchEmbeddedGpsLocation() const {
  return searchFilesystemSearchEmbeddedGpsLocation_;
}
bool ConfigClient::searchFilesystemSearchUserExtendedAttributes() const {
  return searchFilesystemSearchUserExtendedAttributes_;
}
uint ConfigClient::searchFilesystemMaximumExtractedInputSizeMiB() const {
  return searchFilesystemMaximumExtractedInputSizeMiB_;
}
bool ConfigClient::searchFilesystemShowMatchedExcerpts() const {
  return searchFilesystemShowMatchedExcerpts_;
}
bool ConfigClient::hyprsunsetAvailable() const { return hyprsunsetAvailable_; }
QString ConfigClient::nightLightRuntimeState() const {
  return nightLightRuntimeState_;
}
uint ConfigClient::nightLightCurrentTemperature() const {
  return nightLightCurrentTemperature_;
}
uint ConfigClient::nightLightCurrentBrightness() const {
  return nightLightCurrentBrightness_;
}
QString ConfigClient::nightLightOverride() const { return nightLightOverride_; }
QString ConfigClient::nightLightNextTransition() const {
  return nightLightNextTransition_;
}
QString ConfigClient::nightLightSunrise() const { return nightLightSunrise_; }
QString ConfigClient::nightLightSunset() const { return nightLightSunset_; }
QString ConfigClient::nightLightStatus() const { return nightLightStatus_; }

qulonglong ConfigClient::revision() const { return revision_; }

QString ConfigClient::revisionToken() const {
  return QString::number(revision_);
}

QString ConfigClient::recoveryState() const { return recoveryState_; }

uint ConfigClient::minimumBarHeight() const {
  return ConfigValues::minimumBarHeight;
}

uint ConfigClient::maximumBarHeight() const {
  return ConfigValues::maximumBarHeight;
}

uint ConfigClient::defaultBarHeight() const {
  return ConfigValues::defaultBarHeight;
}

bool ConfigClient::defaultShellBorderEnabled() const {
  return ConfigValues::defaultShellBorderEnabled;
}

uint ConfigClient::minimumShellBorderWidth() const {
  return ConfigValues::minimumShellBorderWidth;
}

uint ConfigClient::maximumShellBorderWidth() const {
  return ConfigValues::maximumShellBorderWidth;
}

uint ConfigClient::defaultShellBorderWidth() const {
  return ConfigValues::defaultShellBorderWidth;
}

uint ConfigClient::minimumShellBorderRadius() const {
  return ConfigValues::minimumShellBorderRadius;
}

uint ConfigClient::maximumShellBorderRadius() const {
  return ConfigValues::maximumShellBorderRadius;
}

uint ConfigClient::defaultShellBorderRadius() const {
  return ConfigValues::defaultShellBorderRadius;
}

bool ConfigClient::defaultSyncHyprlandWindowBorders() const {
  return ConfigValues::defaultSyncHyprlandWindowBorders;
}

uint ConfigClient::minimumShellSpacing() const {
  return ConfigValues::minimumShellSpacing;
}

uint ConfigClient::maximumShellSpacing() const {
  return ConfigValues::maximumShellSpacing;
}

uint ConfigClient::defaultShellInnerSpacing() const {
  return ConfigValues::defaultShellInnerSpacing;
}

uint ConfigClient::defaultShellOuterSpacing() const {
  return ConfigValues::defaultShellOuterSpacing;
}

bool ConfigClient::defaultSyncHyprlandWindowSpacing() const {
  return ConfigValues::defaultSyncHyprlandWindowSpacing;
}

QString ConfigClient::defaultAppearanceMode() const {
  return ConfigValues::defaultAppearanceMode;
}

QString ConfigClient::lastErrorName() const { return lastErrorName_; }

QString ConfigClient::lastErrorOperation() const { return lastErrorOperation_; }

QString ConfigClient::lastErrorMessage() const { return lastErrorMessage_; }

void ConfigClient::setDockEnabled(bool enabled) {
  if (!dockSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock settings are unavailable"), QStringLiteral("dock-enabled"));
    return;
  }
  beginMutation(interface_->SetDockEnabled(enabled), QStringLiteral("dock-enabled"));
}

void ConfigClient::resetDockEnabled() {
  if (!dockSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock settings are unavailable"), QStringLiteral("dock-enabled"));
    return;
  }
  beginMutation(interface_->ResetDockEnabled(), QStringLiteral("dock-enabled"));
}

void ConfigClient::setNotificationHistoryEnabled(bool enabled) {
  if (!notificationHistorySupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Notification history settings are unavailable"), QStringLiteral("notification-history-enabled"));
    return;
  }
  beginMutation(interface_->SetNotificationHistoryEnabled(enabled), QStringLiteral("notification-history-enabled"));
}

void ConfigClient::resetNotificationHistoryEnabled() {
  if (!notificationHistorySupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Notification history settings are unavailable"), QStringLiteral("notification-history-enabled"));
    return;
  }
  beginMutation(interface_->ResetNotificationHistoryEnabled(), QStringLiteral("notification-history-enabled"));
}

void ConfigClient::setBatteryWarningsEnabled(bool enabled) {
  if (!batteryWarningsSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Battery warning settings are unavailable"), QStringLiteral("battery-warnings-enabled"));
    return;
  }
  beginMutation(interface_->SetBatteryWarningsEnabled(enabled), QStringLiteral("battery-warnings-enabled"));
}

void ConfigClient::setPreferredBluetoothAdapter(const QString &address) {
  const auto operation = QStringLiteral("preferred-bluetooth-adapter");
  if (!preferredBluetoothAdapterSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Bluetooth adapter selection is unavailable"), operation);
    return;
  }
  beginMutation(interface_->SetPreferredBluetoothAdapter(address), operation);
}

void ConfigClient::resetBatteryWarningsEnabled() {
  if (!batteryWarningsSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Battery warning settings are unavailable"), QStringLiteral("battery-warnings-enabled"));
    return;
  }
  beginMutation(interface_->ResetBatteryWarningsEnabled(), QStringLiteral("battery-warnings-enabled"));
}

void ConfigClient::setHideLockScreenNotifications(bool enabled) {
  if (!lockNotificationPrivacySupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Lock notification privacy settings are unavailable"), QStringLiteral("lock-notification-privacy"));
    return;
  }
  beginMutation(interface_->SetHideLockScreenNotifications(enabled), QStringLiteral("lock-notification-privacy"));
}

void ConfigClient::resetHideLockScreenNotifications() {
  if (!lockNotificationPrivacySupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Lock notification privacy settings are unavailable"), QStringLiteral("lock-notification-privacy"));
    return;
  }
  beginMutation(interface_->ResetHideLockScreenNotifications(), QStringLiteral("lock-notification-privacy"));
}

void ConfigClient::setConnectedFrameEnabled(bool enabled) {
  if (!connectedFrameSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Connected frame settings are unavailable"), QStringLiteral("connected-frame-enabled"));
    return;
  }
  beginMutation(interface_->SetConnectedFrameEnabled(enabled), QStringLiteral("connected-frame-enabled"));
}

void ConfigClient::resetConnectedFrameEnabled() {
  if (!connectedFrameSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Connected frame settings are unavailable"), QStringLiteral("connected-frame-enabled"));
    return;
  }
  beginMutation(interface_->ResetConnectedFrameEnabled(), QStringLiteral("connected-frame-enabled"));
}

void ConfigClient::setDockIconSize(uint size) {
  if (!dockIconSizeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock icon size is unavailable"), QStringLiteral("dock-icon-size"));
    return;
  }
  beginMutation(interface_->SetDockIconSize(size), QStringLiteral("dock-icon-size"));
}

void ConfigClient::resetDockIconSize() {
  if (!dockIconSizeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock icon size is unavailable"), QStringLiteral("dock-icon-size"));
    return;
  }
  beginMutation(interface_->ResetDockIconSize(), QStringLiteral("dock-icon-size"));
}

void ConfigClient::setDockItemSpacing(uint spacing) {
  if (!dockItemSpacingSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock item spacing is unavailable"), QStringLiteral("dock-item-spacing"));
    return;
  }
  beginMutation(interface_->SetDockItemSpacing(spacing), QStringLiteral("dock-item-spacing"));
}

void ConfigClient::resetDockItemSpacing() {
  if (!dockItemSpacingSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock item spacing is unavailable"), QStringLiteral("dock-item-spacing"));
    return;
  }
  beginMutation(interface_->ResetDockItemSpacing(), QStringLiteral("dock-item-spacing"));
}

bool ConfigClient::isValidTrayId(const QString &id) const {
  return ConfigValues::isValidTrayId(id);
}

bool ConfigClient::canEditTrayPreferences() {
  if (trayPreferencesSupported() && !busy())
    return true;
  setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
           tr("Tray settings are unavailable or another change is still saving."), trayOperation);
  return false;
}

void ConfigClient::setTrayAppearance(uint limit, uint spacing, const QString &expansion,
                                     const QString &tint, uint strength) {
  if (!canEditTrayPreferences())
    return;
  if (!ConfigValues::isValidTrayAppearance(limit, spacing, expansion, tint, strength)) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayAppearance"),
             tr("Choose a supported tray icon limit, spacing, expansion and tint."), trayOperation);
    return;
  }
  beginMutation(interface_->SetTrayAppearance(limit, spacing, expansion, tint, strength),
                trayOperation);
}

void ConfigClient::setTrayOrganization(const QStringList &order, const QStringList &hidden,
                                       const QStringList &expectedOrder,
                                       const QStringList &expectedHidden) {
  if (!canEditTrayPreferences())
    return;
  if (!ConfigValues::isValidTrayIds(order) || !ConfigValues::isValidTrayIds(hidden) ||
      !ConfigValues::isValidTrayIds(expectedOrder) || !ConfigValues::isValidTrayIds(expectedHidden)) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayOrganization"),
             tr("The tray icon list contains invalid or duplicate application IDs."), trayOperation);
    return;
  }
  beginMutation(interface_->SetTrayOrganization(order, hidden, expectedOrder, expectedHidden),
                trayOperation);
}

void ConfigClient::resetTrayPreferences() {
  if (canEditTrayPreferences())
    beginMutation(interface_->ResetTrayPreferences(), trayOperation);
}

void ConfigClient::setFrameRailThickness(uint thickness) {
  if (!frameRailThicknessSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Frame rail thickness is unavailable"), QStringLiteral("frame-rail-thickness"));
    return;
  }
  beginMutation(interface_->SetFrameRailThickness(thickness), QStringLiteral("frame-rail-thickness"));
}

void ConfigClient::resetFrameRailThickness() {
  if (!frameRailThicknessSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Frame rail thickness is unavailable"), QStringLiteral("frame-rail-thickness"));
    return;
  }
  beginMutation(interface_->ResetFrameRailThickness(), QStringLiteral("frame-rail-thickness"));
}

void ConfigClient::setFrameInnerRadius(uint radius) {
  if (!frameInnerRadiusSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Frame inner corner radius is unavailable"), QStringLiteral("frame-inner-radius"));
    return;
  }
  beginMutation(interface_->SetFrameInnerRadius(radius), QStringLiteral("frame-inner-radius"));
}

void ConfigClient::resetFrameInnerRadius() {
  if (!frameInnerRadiusSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Frame inner corner radius is unavailable"), QStringLiteral("frame-inner-radius"));
    return;
  }
  beginMutation(interface_->ResetFrameInnerRadius(), QStringLiteral("frame-inner-radius"));
}

bool ConfigClient::canEditDockPins() {
  if (dockPinsSupported())
    return true;
  setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
           QStringLiteral("Editing the dock pins is unavailable"), QStringLiteral("dock-pin"));
  return false;
}

void ConfigClient::addDockPin(const QString &desktopId) {
  if (canEditDockPins())
    beginMutation(interface_->AddDockPin(desktopId), QStringLiteral("dock-pin"));
}

void ConfigClient::removeDockPin(const QString &desktopId) {
  if (canEditDockPins())
    beginMutation(interface_->RemoveDockPin(desktopId), QStringLiteral("dock-pin"));
}

void ConfigClient::moveDockPinBefore(const QString &desktopId, const QString &beforeId) {
  if (!dockPinReorderSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Reordering dock pins is unavailable"), QStringLiteral("dock-pin"));
    return;
  }
  beginMutation(interface_->MoveDockPinBefore(desktopId, beforeId), QStringLiteral("dock-pin"));
}

void ConfigClient::moveDockPinTo(const QString &desktopId, const QString &targetId,
                                 const QStringList &expectedPins) {
  if (!dockPinDropSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dragging a dock pin is unavailable"), QStringLiteral("dock-pin"));
    return;
  }
  beginMutation(interface_->MoveDockPinTo(desktopId, targetId, expectedPins), QStringLiteral("dock-pin"));
}

void ConfigClient::replaceDockPin(const QString &oldId, const QString &newId) {
  if (canEditDockPins())
    beginMutation(interface_->ReplaceDockPin(oldId, newId), QStringLiteral("dock-pin"));
}

void ConfigClient::setDockPinnedDesktopId(const QString &desktopId) {
  if (!dockPinSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock pinning is unavailable"), QStringLiteral("dock-pin"));
    return;
  }
  beginMutation(interface_->SetDockPinnedDesktopId(desktopId), QStringLiteral("dock-pin"));
}

void ConfigClient::setStandaloneBarOutput(const QString &output) {
  if (!standaloneBarOutputSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Bar display selection is unavailable"), QStringLiteral("standalone-bar-output"));
    return;
  }
  beginMutation(interface_->SetStandaloneBarOutput(output), QStringLiteral("standalone-bar-output"));
}

void ConfigClient::setStandaloneDockOutput(const QString &output) {
  if (!standaloneDockOutputSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock display selection is unavailable"), QStringLiteral("standalone-dock-output"));
    return;
  }
  beginMutation(interface_->SetStandaloneDockOutput(output), QStringLiteral("standalone-dock-output"));
}

void ConfigClient::setStandaloneDockEdge(const QString &edge) {
  if (!standaloneDockEdgeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Dock edge selection is unavailable"), QStringLiteral("standalone-dock-edge"));
    return;
  }
  beginMutation(interface_->SetStandaloneDockEdge(edge), QStringLiteral("standalone-dock-edge"));
}

void ConfigClient::setStandaloneBarEdge(const QString &edge) {
  if (!standaloneBarEdgeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Update the configuration service to change this preference."), QStringLiteral("standalone-bar-edge"));
    return;
  }
  beginMutation(interface_->SetStandaloneBarEdge(edge), QStringLiteral("standalone-bar-edge"));
}

void ConfigClient::setConnectedFrameBarEdge(const QString &edge) {
  if (!connectedFrameBarEdgeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Update the configuration service to change this preference."), QStringLiteral("connected-frame-bar-edge"));
    return;
  }
  beginMutation(interface_->SetConnectedFrameBarEdge(edge), QStringLiteral("connected-frame-bar-edge"));
}

void ConfigClient::setConnectedFrameDockEdge(const QString &edge) {
  if (!connectedFrameDockEdgeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Update the configuration service to change this preference."), QStringLiteral("connected-frame-dock-edge"));
    return;
  }
  beginMutation(interface_->SetConnectedFrameDockEdge(edge), QStringLiteral("connected-frame-dock-edge"));
}

void ConfigClient::setStandaloneBarAutoHide(bool enabled) {
  if (!standaloneBarAutoHideSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Bar auto-hide is unavailable"), QStringLiteral("standalone-bar-auto-hide"));
    return;
  }
  beginMutation(interface_->SetStandaloneBarAutoHide(enabled), QStringLiteral("standalone-bar-auto-hide"));
}

void ConfigClient::setStandaloneBarVisibilityMode(const QString &mode) {
  const auto operation = QStringLiteral("standalone-bar-visibility-mode");
  if (standaloneBarVisibilityModeSupported()) {
    beginMutation(interface_->SetStandaloneBarVisibilityMode(mode), operation);
  } else if (standaloneBarAutoHideSupported() &&
             (mode == ConfigValues::defaultPanelVisibilityMode || mode == QStringLiteral("auto-hide"))) {
    beginMutation(interface_->SetStandaloneBarAutoHide(mode == QStringLiteral("auto-hide")), operation);
  } else {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Update the configuration service to change this preference."), operation);
  }
}

void ConfigClient::setDockVisibilityMode(const QString &mode) {
  if (!dockVisibilityModeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Update the configuration service to change this preference."), QStringLiteral("dock-visibility-mode"));
    return;
  }
  beginMutation(interface_->SetDockVisibilityMode(mode), QStringLiteral("dock-visibility-mode"));
}

QString ConfigClient::edgeConflict(const QString &component, bool framed, const QString &edge) const {
  if ((component != QStringLiteral("bar") && component != QStringLiteral("dock")) ||
      !ConfigValues::isValidPanelEdge(edge))
    return tr("Unknown component or edge.");
  const PanelLayout layout{standaloneBarOutput_, standaloneDockOutput_, connectedFrameOutput_,
                           standaloneBarEdge_, standaloneDockEdge_, connectedFrameBarEdge_,
                           connectedFrameDockEdge_, dockEnabled_, connectedFrameEnabled_};
  return layout.conflict(component == QStringLiteral("bar"), framed, edge);
}

void ConfigClient::setConnectedFrameOutput(const QString &output) {
  if (!connectedFrameOutputSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Frame display selection is unavailable"), QStringLiteral("connected-frame-output"));
    return;
  }
  beginMutation(interface_->SetConnectedFrameOutput(output), QStringLiteral("connected-frame-output"));
}

void ConfigClient::setBarAttachmentMode(const QString &mode) {
  if (!barAttachmentModeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Bar placement is unavailable"), QStringLiteral("bar-attachment-mode"));
    return;
  }
  beginMutation(interface_->SetBarAttachmentMode(mode), QStringLiteral("bar-attachment-mode"));
}

void ConfigClient::resetBarAttachmentMode() {
  if (!barAttachmentModeSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Bar placement is unavailable"), QStringLiteral("bar-attachment-mode"));
    return;
  }
  beginMutation(interface_->ResetBarAttachmentMode(), QStringLiteral("bar-attachment-mode"));
}

void ConfigClient::setBarHeight(uint height) {
  beginMutation(interface_->SetBarHeight(height), QStringLiteral("bar-height"));
}

void ConfigClient::resetBarHeight() {
  beginMutation(interface_->ResetBarHeight(), QStringLiteral("bar-height"));
}

void ConfigClient::setSharedBorder(const bool enabled, const uint width,
                                   const uint radius,
                                   const bool syncHyprlandWindowBorders) {
  beginMutation(interface_->SetSharedBorder(enabled, width, radius,
                                            syncHyprlandWindowBorders),
                QStringLiteral("shared-border"));
}

void ConfigClient::resetSharedBorder() {
  beginMutation(interface_->ResetSharedBorder(),
                QStringLiteral("shared-border"));
}

void ConfigClient::setSharedSpacing(const uint inner, const uint outer,
                                    const bool syncHyprlandWindowSpacing) {
  beginMutation(
      interface_->SetSharedSpacing(inner, outer, syncHyprlandWindowSpacing),
      QStringLiteral("shared-spacing"));
}

void ConfigClient::resetSharedSpacing() {
  beginMutation(interface_->ResetSharedSpacing(),
                QStringLiteral("shared-spacing"));
}

void ConfigClient::setAppearanceMode(const QString &mode) {
  beginMutation(interface_->SetAppearanceMode(mode),
                QStringLiteral("appearance-mode"));
}

void ConfigClient::resetAppearanceMode() {
  beginMutation(interface_->ResetAppearanceMode(),
                QStringLiteral("appearance-mode"));
}

void ConfigClient::setApplicationThemesEnabled(bool enabled) {
  if (!applicationThemesSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Application themes are unavailable"), QStringLiteral("application-themes"));
    emit applicationThemesSaveFinished(false);
    return;
  }
  beginMutation(interface_->SetApplicationThemesEnabled(enabled, revision_),
                QStringLiteral("application-themes"));
}

void ConfigClient::setMapProvider(const QString &provider) {
  if (!mapProviderSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Map preferences are unavailable"), QStringLiteral("map-provider"));
    emit mapProviderSaveFinished(false);
    return;
  }
  beginMutation(interface_->SetMapProvider(provider, revision_), QStringLiteral("map-provider"));
}

void ConfigClient::resetMapProvider() {
  if (!mapProviderSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Map preferences are unavailable"), QStringLiteral("map-provider"));
    emit mapProviderSaveFinished(false);
    return;
  }
  beginMutation(interface_->ResetMapProvider(revision_), QStringLiteral("map-provider"));
}

void ConfigClient::setControlStyle(const QString &style) {
  if (!controlStyleSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Control styles are unavailable"), QStringLiteral("control-style"));
    return;
  }
  beginMutation(interface_->SetControlStyle(style), QStringLiteral("control-style"));
}

void ConfigClient::resetControlStyle() {
  if (!controlStyleSupported()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             tr("Control styles are unavailable"), QStringLiteral("control-style"));
    return;
  }
  beginMutation(interface_->ResetControlStyle(), QStringLiteral("control-style"));
}

void ConfigClient::setTimePreferences(const QString &hourCycle,
                                      const QString &localeName,
                                      const bool leadingZero,
                                      const bool showPeriod) {
  if (!available_ || !timePreferencesSupported_ || busy()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Time settings cannot be saved while configuration is unavailable or busy"),
             QStringLiteral("time-preferences"));
    return;
  }
  if (!TimePreferences::isValidHourCycle(hourCycle) ||
      !TimePreferences::isValidLocale(localeName)) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTimePreferences"),
             QStringLiteral("Choose 12-hour or 24-hour time and a supported regional time format"),
             QStringLiteral("time-preferences"));
    return;
  }
  beginMutation(interface_->SetTimePreferences(hourCycle, localeName, leadingZero, showPeriod),
                QStringLiteral("time-preferences"));
}

void ConfigClient::resetTimePreferences() {
  if (!available_ || !timePreferencesSupported_ || busy()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Time settings cannot be reset while configuration is unavailable or busy"),
             QStringLiteral("time-preferences"));
    return;
  }
  beginMutation(interface_->ResetTimePreferences(), QStringLiteral("time-preferences"));
}

void ConfigClient::setTimeShowSeconds(const bool showSeconds) {
  if (!available_ || !timeShowSecondsSupported_ || busy()) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Time settings cannot be saved while configuration is unavailable or busy"),
             QStringLiteral("time-preferences"));
    return;
  }
  beginMutation(interface_->SetTimeShowSeconds(showSeconds), QStringLiteral("time-preferences"));
}

bool ConfigClient::sharedPresentationMutationAllowed(const QString &expectedRevision,
                                                      quint64 &revision, const QString &operation) {
  const bool supported = operation == QStringLiteral("shared-typography")
      ? sharedTypographySupported_ : operation == QStringLiteral("idle-lock")
          ? idleLockSettingsSupported_ : lockLoginSettingsSupported_;
  bool converted = false;
  revision = expectedRevision.toULongLong(&converted);
  QString name;
  QString message;
  if (!available_ || !supported) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Unavailable");
    message = operation == QStringLiteral("idle-lock") ? QStringLiteral("Automatic locking settings are unavailable")
                                                       : QStringLiteral("Shared presentation settings are unavailable");
  } else if (busy()) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Busy");
    message = QStringLiteral("Wait for the current settings operation to finish");
  } else if (!converted || expectedRevision != QString::number(revision)) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision");
    message = QStringLiteral("The settings revision is invalid");
  }
  if (name.isEmpty()) return true;
  setError(name, message, operation);
  if (operation == QStringLiteral("shared-typography"))
    emit sharedTypographyMutationFinished(false, revisionToken());
  else if (operation == QStringLiteral("idle-lock"))
    emit idleLockMutationFinished(false, revisionToken());
  else
    emit lockLoginMutationFinished(false, revisionToken());
  return false;
}

void ConfigClient::setSharedTypography(const QString &fontFamily, const QString &iconTheme,
                                       const QString &expectedRevision) {
  quint64 revision = 0;
  if (!sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("shared-typography"))) return;
  if (!isValidSharedTypographyName(fontFamily) || !isValidSharedTypographyName(iconTheme)) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTypography"),
             QStringLiteral("Choose a valid font family and icon theme"), QStringLiteral("shared-typography"));
    emit sharedTypographyMutationFinished(false, revisionToken());
    return;
  }
  beginMutation(interface_->SetSharedTypography(fontFamily, iconTheme, revision), QStringLiteral("shared-typography"));
}

void ConfigClient::resetSharedTypography(const QString &expectedRevision) {
  quint64 revision = 0;
  if (sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("shared-typography")))
    beginMutation(interface_->ResetSharedTypography(revision), QStringLiteral("shared-typography"));
}

void ConfigClient::setLockLoginSettings(const QVariantMap &settings, const QString &expectedRevision) {
  quint64 revision = 0;
  if (!sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("lock-login"))) return;
  QString error;
  const auto parsed = lockLoginConfigFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson(QJsonDocument::Compact)), error);
  if (!parsed) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidLockLogin"), error, QStringLiteral("lock-login"));
    emit lockLoginMutationFinished(false, revisionToken());
    return;
  }
  beginMutation(interface_->SetLockLoginSettings(lockLoginConfigToJson(*parsed), revision), QStringLiteral("lock-login"));
}

void ConfigClient::resetLockLoginSettings(const QString &expectedRevision) {
  quint64 revision = 0;
  if (sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("lock-login")))
    beginMutation(interface_->ResetLockLoginSettings(revision), QStringLiteral("lock-login"));
}

void ConfigClient::setIdleLockSettings(const QVariantMap &settings, const QString &expectedRevision) {
  quint64 revision = 0;
  if (!sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("idle-lock"))) return;
  QString error;
  const auto parsed = idleLockConfigFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson(QJsonDocument::Compact)), error);
  if (!parsed) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidIdleLock"), error, QStringLiteral("idle-lock"));
    emit idleLockMutationFinished(false, revisionToken());
    return;
  }
  beginMutation(interface_->SetIdleLockSettings(idleLockConfigToJson(*parsed), revision), QStringLiteral("idle-lock"));
}

void ConfigClient::resetIdleLockSettings(const QString &expectedRevision) {
  quint64 revision = 0;
  if (sharedPresentationMutationAllowed(expectedRevision, revision, QStringLiteral("idle-lock")))
    beginMutation(interface_->ResetIdleLockSettings(revision), QStringLiteral("idle-lock"));
}

void ConfigClient::setAppearanceAutomation(
    const QString &source, const QString &scheduleMode,
    const uint darkStartMinute, const uint lightStartMinute,
    const QString &locationSource, const bool hasLocation,
    const double latitude, const double longitude) {
  beginMutation(interface_->SetAppearanceAutomation(
                    source, scheduleMode, darkStartMinute, lightStartMinute,
                    locationSource, hasLocation, latitude, longitude),
                QStringLiteral("appearance-automation"));
}

void ConfigClient::resetAppearanceAutomation() {
  beginMutation(interface_->ResetAppearanceAutomation(),
                QStringLiteral("appearance-automation"));
}

void ConfigClient::setNightLightSettings(
    const bool enabled, const bool automatic, const QString &scheduleMode,
    const uint darkStartMinute, const uint lightStartMinute,
    const QString &locationSource, const bool hasLocation,
    const double latitude, const double longitude, const uint nightTemperature,
    const uint dayTemperature, const bool gradual) {
  beginMutation(interface_->SetNightLightSettings(
                    enabled, automatic, scheduleMode, darkStartMinute,
                    lightStartMinute, locationSource, hasLocation, latitude,
                    longitude, nightTemperature, dayTemperature, gradual),
                QStringLiteral("night-light"));
}

bool ConfigClient::nightLightRoutineMutationAllowed() {
  if (nightLightRoutineSupported())
    return !busy();
  setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
           QStringLiteral("Update or reconnect the settings service to use the sunset routine"),
           QStringLiteral("night-light"));
  return false;
}

void ConfigClient::setNightLightDimming(const uint brightness) {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->SetNightLightDimming(brightness),
                  QStringLiteral("night-light"));
}

void ConfigClient::setNightLightTwilight(const bool twilight) {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->SetNightLightTwilight(twilight),
                  QStringLiteral("night-light"));
}

void ConfigClient::applySunsetRoutine() {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->ApplySunsetRoutine(), QStringLiteral("night-light"));
}

void ConfigClient::setNightLightOverride(const QString &mode) {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->SetNightLightOverride(mode),
                  QStringLiteral("night-light"));
}

void ConfigClient::setNightLightEnabled(const bool enabled) {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->SetNightLightEnabled(enabled),
                  QStringLiteral("night-light"));
}

void ConfigClient::setNightLightTemperature(const uint temperature) {
  if (nightLightRoutineMutationAllowed())
    beginMutation(interface_->SetNightLightTemperature(temperature),
                  QStringLiteral("night-light"));
}

void ConfigClient::resetNightLightSettings() {
  beginMutation(interface_->ResetNightLightSettings(),
                QStringLiteral("night-light"));
}

void ConfigClient::retryLocation() {
  if (busy()) {
    return;
  }
  beginMutation(interface_->RetryLocation(), QStringLiteral("location"));
}

void ConfigClient::setLauncherFavoriteDesktopIds(
    const QStringList &favoriteDesktopIds) {
  beginMutation(interface_->SetLauncherFavoriteDesktopIds(favoriteDesktopIds),
                QStringLiteral("launcher-favorites"));
}

void ConfigClient::resetLauncherFavoriteDesktopIds() {
  beginMutation(interface_->ResetLauncherFavoriteDesktopIds(),
                QStringLiteral("launcher-favorites"));
}

void ConfigClient::setSearchExperience(const QString &defaultSurfaceMode,
                                       const bool applicationResultsEnabled,
                                       const bool webResultsEnabled,
                                       const QString &webEngine) {
  const SearchExperienceConfig experience{
      .defaultSurfaceMode = defaultSurfaceMode,
      .applicationResultsEnabled = applicationResultsEnabled,
      .webResultsEnabled = webResultsEnabled,
      .webEngine = webEngine,
  };
  if (!SearchSettings::isValidExperience(experience)) {
    setError(invalidSearchExperienceError,
             QStringLiteral("Search surface mode or Web engine is not one of "
                            "the supported values"),
             QStringLiteral("search-experience"));
    return;
  }
  beginMutation(interface_->SetSearchExperience(defaultSurfaceMode,
                                                applicationResultsEnabled,
                                                webResultsEnabled, webEngine),
                QStringLiteral("search-experience"));
}

void ConfigClient::resetSearchExperience() {
  beginMutation(interface_->ResetSearchExperience(),
                QStringLiteral("search-experience"));
}

void ConfigClient::setSearchFilesystem(const bool enabled,
                                       const QVariantList &roots,
                                       const bool includeHidden,
                                       const bool followSymlinks,
                                       const bool includeNestedMounts,
                                       const bool allowRemoteFilesystems) {
  SearchFilesystemRoots typedRoots;
  SearchFilesystemConfig normalized;
  if (!variantListToFilesystemRoots(roots, typedRoots) ||
      !SearchSettings::normalizeFilesystem(
          {
              .enabled = enabled,
              .roots = typedRoots,
              .includeHidden = includeHidden,
              .followSymlinks = followSymlinks,
              .includeNestedMounts = includeNestedMounts,
              .allowRemoteFilesystems = allowRemoteFilesystems,
              .searchTextAndMarkupContents =
                  searchFilesystemSearchTextAndMarkupContents_,
              .searchSourceCodeContents =
                  searchFilesystemSearchSourceCodeContents_,
              .searchDocumentContents = searchFilesystemSearchDocumentContents_,
              .searchDocumentProperties =
                  searchFilesystemSearchDocumentProperties_,
              .searchMediaMetadata = searchFilesystemSearchMediaMetadata_,
              .searchEmbeddedGpsLocation =
                  searchFilesystemSearchEmbeddedGpsLocation_,
              .searchUserExtendedAttributes =
                  searchFilesystemSearchUserExtendedAttributes_,
              .maximumExtractedInputSize =
                  static_cast<SearchFilesystemInputSizeMiB>(
                      searchFilesystemMaximumExtractedInputSizeMiB_),
              .showMatchedExcerpts = searchFilesystemShowMatchedExcerpts_,
          },
          normalized)) {
    setError(invalidSearchFilesystemError,
             QStringLiteral("Enabled file search requires at least one valid "
                            "root; roots or exclusions are invalid"),
             QStringLiteral("search-filesystem"));
    return;
  }
  beginMutation(interface_->SetSearchFilesystem(
                    enabled, normalized.roots, includeHidden, followSymlinks,
                    includeNestedMounts, allowRemoteFilesystems),
                QStringLiteral("search-filesystem"));
}

void ConfigClient::setSearchFilesystemIndexing(
    const bool searchTextAndMarkupContents, const bool searchSourceCodeContents,
    const bool searchDocumentContents, const bool searchDocumentProperties,
    const bool searchMediaMetadata, const bool searchEmbeddedGpsLocation,
    const bool searchUserExtendedAttributes,
    const uint maximumExtractedInputSizeMiB, const bool showMatchedExcerpts) {
  SearchFilesystemRoots typedRoots;
  SearchFilesystemConfig normalized;
  const SearchFilesystemConfig requested{
      .enabled = searchFilesystemEnabled_,
      .roots = {},
      .includeHidden = searchFilesystemIncludeHidden_,
      .followSymlinks = searchFilesystemFollowSymlinks_,
      .includeNestedMounts = searchFilesystemIncludeNestedMounts_,
      .allowRemoteFilesystems = searchFilesystemAllowRemoteFilesystems_,
      .searchTextAndMarkupContents = searchTextAndMarkupContents,
      .searchSourceCodeContents = searchSourceCodeContents,
      .searchDocumentContents = searchDocumentContents,
      .searchDocumentProperties = searchDocumentProperties,
      .searchMediaMetadata = searchMediaMetadata,
      .searchEmbeddedGpsLocation = searchEmbeddedGpsLocation,
      .searchUserExtendedAttributes = searchUserExtendedAttributes,
      .maximumExtractedInputSize = static_cast<SearchFilesystemInputSizeMiB>(
          maximumExtractedInputSizeMiB),
      .showMatchedExcerpts = showMatchedExcerpts,
  };
  if (!variantListToFilesystemRoots(searchFilesystemRoots_, typedRoots)) {
    setError(invalidSearchFilesystemError,
             QStringLiteral("The current filesystem roots are invalid"),
             QStringLiteral("search-filesystem-indexing"));
    return;
  }
  auto complete = requested;
  complete.roots = std::move(typedRoots);
  if (!SearchSettings::normalizeFilesystem(complete, normalized)) {
    setError(invalidSearchFilesystemError,
             QStringLiteral("The extracted-field policy, size, or matched "
                            "excerpt dependency is invalid"),
             QStringLiteral("search-filesystem-indexing"));
    return;
  }
  beginMutation(interface_->SetSearchFilesystemIndexing(
                    searchTextAndMarkupContents, searchSourceCodeContents,
                    searchDocumentContents, searchDocumentProperties,
                    searchMediaMetadata, searchEmbeddedGpsLocation,
                    searchUserExtendedAttributes, maximumExtractedInputSizeMiB,
                    showMatchedExcerpts),
                QStringLiteral("search-filesystem-indexing"));
}

void ConfigClient::resetSearchFilesystem() {
  beginMutation(interface_->ResetSearchFilesystem(),
                QStringLiteral("search-filesystem"));
}

bool ConfigClient::wallpaperMutationAllowed(const QString &expectedRevision,
                                           quint64 &revision) {
  QString name;
  QString message;
  bool converted = false;
  revision = expectedRevision.toULongLong(&converted);
  if (!available_ || !wallpaperSupported_) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Unavailable");
    message = QStringLiteral("Wallpaper settings are unavailable");
  } else if (busy()) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Busy");
    message = QStringLiteral("Wait for the current settings operation to finish");
  } else if (!converted || expectedRevision != QString::number(revision)) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision");
    message = QStringLiteral("The wallpaper draft revision is invalid");
  }
  if (!name.isEmpty()) {
    setError(name, message, QStringLiteral("wallpaper"));
    emit wallpaperMutationFinished(false, revisionToken());
    return false;
  }
  return true;
}

void ConfigClient::setWallpaper(const QVariantMap &settings,
                                 const QString &expectedRevision) {
  quint64 revision = 0;
  if (!wallpaperMutationAllowed(expectedRevision, revision)) {
    return;
  }
  const auto json = QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(settings))
                                         .toJson(QJsonDocument::Compact));
  QString error;
  const auto config = wallpaperConfigFromJson(json, error);
  if (!config) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"),
             error, QStringLiteral("wallpaper"));
    emit wallpaperMutationFinished(false, revisionToken());
    return;
  }
  auto wire = wallpaperConfigToObject(*config);
  if (!wallpaperRotationSupported_) {
    const auto compatible = [](const WallpaperAssignment &assignment) {
      return assignment.mode != QStringLiteral("rotation") &&
             assignment.rotation == WallpaperAssignment::Rotation{};
    };
    bool supported = compatible(config->defaultAssignment);
    for (const auto &assignment : config->outputs)
      supported = supported && compatible(assignment);
    if (!supported) {
      setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"),
               QStringLiteral("Update or reconnect the settings service before saving wallpaper rotation preferences"),
               QStringLiteral("wallpaper"));
      emit wallpaperMutationFinished(false, revisionToken());
      return;
    }
    auto assignment = wire.value(QStringLiteral("default")).toObject();
    assignment.remove(QStringLiteral("rotation"));
    wire.insert(QStringLiteral("default"), assignment);
    auto outputs = wire.value(QStringLiteral("outputs")).toObject();
    for (auto it = outputs.begin(); it != outputs.end(); ++it) {
      auto output = it.value().toObject();
      output.remove(QStringLiteral("rotation"));
      it.value() = output;
    }
    wire.insert(QStringLiteral("outputs"), outputs);
  }
  beginMutation(interface_->SetWallpaper(QString::fromUtf8(
                    QJsonDocument(wire).toJson(QJsonDocument::Compact)), revision),
                QStringLiteral("wallpaper"));
}

void ConfigClient::resetWallpaper(const QString &expectedRevision) {
  quint64 revision = 0;
  if (!wallpaperMutationAllowed(expectedRevision, revision)) {
    return;
  }
  beginMutation(interface_->ResetWallpaper(revision), QStringLiteral("wallpaper"));
}

bool ConfigClient::colorMutationAllowed(const QString &expectedRevision,
                                        quint64 &revision,
                                        const QString &operation) {
  QString name;
  QString message;
  bool converted = false;
  revision = expectedRevision.toULongLong(&converted);
  if (!available_ || !colorsSupported_) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Unavailable");
    message = QStringLiteral("Color settings are unavailable");
  } else if (busy()) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.Busy");
    message = QStringLiteral("Wait for the current settings operation to finish");
  } else if (!converted || expectedRevision != QString::number(revision)) {
    name = QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision");
    message = QStringLiteral("The color settings revision is invalid");
  }
  if (name.isEmpty())
    return true;
  setError(name, message, operation);
  if (operation == QStringLiteral("colors"))
    emit colorsMutationFinished(false, revisionToken());
  else
    emit recentColorMutationFinished(false, revisionToken());
  return false;
}

void ConfigClient::setColors(const QVariantMap &settings,
                             const QString &expectedRevision) {
  quint64 revision = 0;
  if (!colorMutationAllowed(expectedRevision, revision, QStringLiteral("colors")))
    return;
  QString error;
  const auto config = colorConfigFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson(QJsonDocument::Compact)), error);
  if (!config) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"), error,
             QStringLiteral("colors"));
    emit colorsMutationFinished(false, revisionToken());
    return;
  }
  beginMutation(interface_->SetColors(colorConfigToJson(*config), revision),
                QStringLiteral("colors"));
}

void ConfigClient::resetColors(const QString &expectedRevision) {
  quint64 revision = 0;
  if (colorMutationAllowed(expectedRevision, revision, QStringLiteral("colors")))
    beginMutation(interface_->ResetColors(revision), QStringLiteral("colors"));
}

void ConfigClient::recordRecentColor(const QVariantMap &value,
                                     const QString &expectedRevision) {
  quint64 revision = 0;
  if (!colorMutationAllowed(expectedRevision, revision, QStringLiteral("recent-colors")))
    return;
  QString error;
  const auto color = colorValueFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(value)).toJson(QJsonDocument::Compact)), error);
  if (!color) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"), error,
             QStringLiteral("recent-colors"));
    emit recentColorMutationFinished(false, revisionToken());
    return;
  }
  beginMutation(interface_->RecordRecentColor(QString::fromUtf8(
      QJsonDocument(Colors::colorToJson(*color)).toJson(QJsonDocument::Compact)), revision),
      QStringLiteral("recent-colors"));
}

void ConfigClient::rememberColor(const QVariantMap &value) {
  QString error;
  const auto parsed = colorValueFromJson(QString::fromUtf8(
      QJsonDocument(QJsonObject::fromVariantMap(value)).toJson(QJsonDocument::Compact)), error);
  if (!available_ || !colorsSupported_ || !parsed) {
    setError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"),
             parsed ? QStringLiteral("Recent colors cannot be saved while configuration is unavailable") : error,
             QStringLiteral("recent-colors"));
    emit recentColorMutationFinished(false, revisionToken());
    return;
  }
  const auto canonical = Colors::colorToJson(*parsed).toVariantMap();
  rememberedColors_.removeAll(canonical);
  rememberedColors_.append(canonical);
  while (rememberedColors_.size() > ColorSettings::maximumRecentColors)
    rememberedColors_.removeFirst();
  drainRememberedColors();
}

void ConfigClient::drainRememberedColors() {
  if (!available_ || !colorsSupported_ || busy() || recentRefreshPending_)
    return;
  if (activeRememberedColor_.isEmpty()) {
    if (rememberedColors_.isEmpty())
      return;
    activeRememberedColor_ = rememberedColors_.takeFirst().toMap();
    recentConflictRetries_ = 0;
  }
  clearError();
  ++pendingOperations_;
  emit busyChanged();
  const auto ownerGeneration = ownerGeneration_;
  const auto json = QString::fromUtf8(QJsonDocument(
      QJsonObject::fromVariantMap(activeRememberedColor_)).toJson(QJsonDocument::Compact));
  auto *watcher = new QDBusPendingCallWatcher(interface_->RecordRecentColor(json, revision_), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, ownerGeneration] {
    const QDBusPendingReply<qulonglong> reply = *watcher;
    watcher->deleteLater();
    const bool sameOwner = ownerGeneration == ownerGeneration_;
    const bool retryConflict = sameOwner && reply.isError() &&
        reply.error().name() == QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict") &&
        recentConflictRetries_ == 0;
    if (retryConflict) {
      // Appending a recent color is independent of palette inputs. Refresh
      // once before retrying; ordinary Colors saves never take this path.
      ++recentConflictRetries_;
      recentRefreshPending_ = true;
      refresh();
    } else {
      activeRememberedColor_.clear();
      if (!sameOwner)
        setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
                 QStringLiteral("Configuration changed while saving a recent color"),
                 QStringLiteral("recent-colors"));
      else if (reply.isError())
        setError(reply.error().name(), reply.error().message(), QStringLiteral("recent-colors"));
      emit recentColorMutationFinished(sameOwner && !reply.isError(),
          sameOwner && !reply.isError() ? QString::number(reply.value()) : revisionToken());
    }
    --pendingOperations_;
    if (!busy())
      emit busyChanged();
  });
}

void ConfigClient::clearError() {
  if (lastErrorName_.isEmpty() && lastErrorOperation_.isEmpty() &&
      lastErrorMessage_.isEmpty()) {
    return;
  }

  lastErrorName_.clear();
  lastErrorOperation_.clear();
  lastErrorMessage_.clear();
  emit lastErrorChanged();
}

void ConfigClient::propertiesChanged(const QString &changedInterface,
                                     const QVariantMap &changed,
                                     const QStringList &invalidated) {
  if (changedInterface != interfaceName) {
    return;
  }

  // Runtime-only properties have no revision watermark. A snapshot requested
  // before a newer signal must not put the shared mode back to an older value.
  ++refreshGeneration_;

  if (!invalidated.isEmpty()) {
    setAvailable(false);
    refresh();
    return;
  }

  if (!available_ || !applyProperties(changed, false)) {
    setAvailable(false);
    refresh();
    return;
  }

  setAvailable(true);
  if (recentRefreshPending_)
    refresh();
}

void ConfigClient::serviceOwnerChanged(const QString &name,
                                       const QString &oldOwner,
                                       const QString &newOwner) {
  Q_UNUSED(name)
  Q_UNUSED(oldOwner)

  ++ownerGeneration_;
  setAvailable(false);
  if (recentRefreshPending_) {
    recentRefreshPending_ = false;
    activeRememberedColor_.clear();
    setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
             QStringLiteral("Configuration changed while refreshing recent colors"),
             QStringLiteral("recent-colors"));
    emit recentColorMutationFinished(false, revisionToken());
  }

  if (!newOwner.isEmpty() || initialSnapshotPending_) {
    refresh();
  }
}

void ConfigClient::refresh() {
  auto message = QDBusMessage::createMethodCall(
      serviceName, objectPath, propertiesInterface, QStringLiteral("GetAll"));
  message.setArguments({interfaceName});

  const auto generation = ownerGeneration_;
  const auto refreshGeneration = ++refreshGeneration_;
  auto *watcher =
      new QDBusPendingCallWatcher(connection_.asyncCall(message), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, generation, refreshGeneration] {
            const QDBusPendingReply<QVariantMap> reply = *watcher;
            watcher->deleteLater();

            if (generation != ownerGeneration_ || refreshGeneration != refreshGeneration_) {
              return;
            }

            const bool valid = !reply.isError() && applyProperties(reply.value(), true);
            if (initialSnapshotPending_) {
              initialSnapshotPending_ = false;
              emit initialSnapshotPendingChanged();
            }
            if (reply.isError()) {
              setAvailable(false);
              if (recentRefreshPending_) {
                recentRefreshPending_ = false;
                activeRememberedColor_.clear();
                setError(reply.error().name(), reply.error().message(), QStringLiteral("recent-colors"));
                emit recentColorMutationFinished(false, revisionToken());
              }
              return;
            }

            if (!valid) {
              setAvailable(false);
              if (recentRefreshPending_) {
                recentRefreshPending_ = false;
                activeRememberedColor_.clear();
                setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
                         QStringLiteral("Recent colors could not be saved from invalid configuration data"),
                         QStringLiteral("recent-colors"));
                emit recentColorMutationFinished(false, revisionToken());
              }
              return;
            }
            setAvailable(true);
            recentRefreshPending_ = false;
            drainRememberedColors();
          });
}

bool ConfigClient::applyProperties(const QVariantMap &properties,
                                   const bool requireComplete) {
  const QStringList required{
      QStringLiteral("BarHeight"),
      QStringLiteral("ShellBorderEnabled"),
      QStringLiteral("ShellBorderWidth"),
      QStringLiteral("ShellBorderRadius"),
      QStringLiteral("SyncHyprlandWindowBorders"),
      QStringLiteral("ShellInnerSpacing"),
      QStringLiteral("ShellOuterSpacing"),
      QStringLiteral("SyncHyprlandWindowSpacing"),
      QStringLiteral("AppearanceMode"),
      QStringLiteral("AppearanceAutomationSource"),
      QStringLiteral("AppearanceScheduleMode"),
      QStringLiteral("AppearanceDarkStartMinute"),
      QStringLiteral("AppearanceLightStartMinute"),
      QStringLiteral("AppearanceLocationSource"),
      QStringLiteral("AppearanceHasLocation"),
      QStringLiteral("AppearanceLatitude"),
      QStringLiteral("AppearanceLongitude"),
      QStringLiteral("ScheduledAppearanceMode"),
      QStringLiteral("AppearanceNextTransition"),
      QStringLiteral("AppearanceSunrise"),
      QStringLiteral("AppearanceSunset"),
      QStringLiteral("AppearanceAutomationStatus"),
      QStringLiteral("NightLightEnabled"),
      QStringLiteral("NightLightAutomatic"),
      QStringLiteral("NightLightScheduleMode"),
      QStringLiteral("NightLightDarkStartMinute"),
      QStringLiteral("NightLightLightStartMinute"),
      QStringLiteral("NightLightLocationSource"),
      QStringLiteral("NightLightHasLocation"),
      QStringLiteral("NightLightLatitude"),
      QStringLiteral("NightLightLongitude"),
      QStringLiteral("NightLightTemperature"),
      QStringLiteral("NightLightDayTemperature"),
      QStringLiteral("NightLightGradual"),
      QStringLiteral("LauncherFavoriteDesktopIds"),
      QStringLiteral("SearchDefaultSurfaceMode"),
      QStringLiteral("SearchApplicationResultsEnabled"),
      QStringLiteral("SearchWebResultsEnabled"),
      QStringLiteral("SearchWebEngine"),
      QStringLiteral("SearchFilesystemEnabled"),
      QStringLiteral("SearchFilesystemRoots"),
      QStringLiteral("SearchFilesystemIncludeHidden"),
      QStringLiteral("SearchFilesystemFollowSymlinks"),
      QStringLiteral("SearchFilesystemIncludeNestedMounts"),
      QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
      QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
      QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
      QStringLiteral("SearchFilesystemSearchDocumentContents"),
      QStringLiteral("SearchFilesystemSearchDocumentProperties"),
      QStringLiteral("SearchFilesystemSearchMediaMetadata"),
      QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
      QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
      QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
      QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
      QStringLiteral("HyprsunsetAvailable"),
      QStringLiteral("NightLightRuntimeState"),
      QStringLiteral("NightLightCurrentTemperature"),
      QStringLiteral("NightLightNextTransition"),
      QStringLiteral("NightLightSunrise"),
      QStringLiteral("NightLightSunset"),
      QStringLiteral("NightLightStatus"),
      QStringLiteral("Revision"),
      QStringLiteral("RecoveryState"),
  };
  if (requireComplete) {
    for (const auto &name : required) {
      if (!properties.contains(name)) {
        return false;
      }
    }
  }

  const QStringList sharedBorderProperties{
      QStringLiteral("ShellBorderEnabled"),
      QStringLiteral("ShellBorderWidth"),
      QStringLiteral("ShellBorderRadius"),
      QStringLiteral("SyncHyprlandWindowBorders"),
  };
  const QStringList sharedSpacingProperties{
      QStringLiteral("ShellInnerSpacing"),
      QStringLiteral("ShellOuterSpacing"),
      QStringLiteral("SyncHyprlandWindowSpacing"),
  };
  const QStringList appearanceAutomationProperties{
      QStringLiteral("AppearanceAutomationSource"),
      QStringLiteral("AppearanceScheduleMode"),
      QStringLiteral("AppearanceDarkStartMinute"),
      QStringLiteral("AppearanceLightStartMinute"),
      QStringLiteral("AppearanceLocationSource"),
      QStringLiteral("AppearanceHasLocation"),
      QStringLiteral("AppearanceLatitude"),
      QStringLiteral("AppearanceLongitude"),
  };
  const QStringList nightLightProperties{
      QStringLiteral("NightLightEnabled"),
      QStringLiteral("NightLightAutomatic"),
      QStringLiteral("NightLightScheduleMode"),
      QStringLiteral("NightLightDarkStartMinute"),
      QStringLiteral("NightLightLightStartMinute"),
      QStringLiteral("NightLightLocationSource"),
      QStringLiteral("NightLightHasLocation"),
      QStringLiteral("NightLightLatitude"),
      QStringLiteral("NightLightLongitude"),
      QStringLiteral("NightLightTemperature"),
      QStringLiteral("NightLightDayTemperature"),
      QStringLiteral("NightLightGradual"),
  };
  const QStringList searchExperienceProperties{
      QStringLiteral("SearchDefaultSurfaceMode"),
      QStringLiteral("SearchApplicationResultsEnabled"),
      QStringLiteral("SearchWebResultsEnabled"),
      QStringLiteral("SearchWebEngine"),
  };
  const QStringList searchFilesystemProperties{
      QStringLiteral("SearchFilesystemEnabled"),
      QStringLiteral("SearchFilesystemRoots"),
      QStringLiteral("SearchFilesystemIncludeHidden"),
      QStringLiteral("SearchFilesystemFollowSymlinks"),
      QStringLiteral("SearchFilesystemIncludeNestedMounts"),
      QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
      QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
      QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
      QStringLiteral("SearchFilesystemSearchDocumentContents"),
      QStringLiteral("SearchFilesystemSearchDocumentProperties"),
      QStringLiteral("SearchFilesystemSearchMediaMetadata"),
      QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
      QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
      QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
      QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
  };
  auto sharedBorderSupplied = false;
  for (const auto &name : sharedBorderProperties) {
    sharedBorderSupplied = sharedBorderSupplied || properties.contains(name);
  }
  if (sharedBorderSupplied) {
    for (const auto &name : sharedBorderProperties) {
      if (!properties.contains(name)) {
        return false;
      }
    }
  }
  auto sharedSpacingSupplied = false;
  for (const auto &name : sharedSpacingProperties) {
    sharedSpacingSupplied = sharedSpacingSupplied || properties.contains(name);
  }
  if (sharedSpacingSupplied) {
    for (const auto &name : sharedSpacingProperties) {
      if (!properties.contains(name)) {
        return false;
      }
    }
  }
  const auto completeTupleSupplied =
      [&properties](const QStringList &names) -> std::optional<bool> {
    auto supplied = false;
    for (const auto &name : names) {
      supplied = supplied || properties.contains(name);
    }
    if (!supplied) {
      return false;
    }
    for (const auto &name : names) {
      if (!properties.contains(name)) {
        return std::nullopt;
      }
    }
    return true;
  };
  const auto appearanceAutomationSupplied =
      completeTupleSupplied(appearanceAutomationProperties);
  const auto nightLightSupplied = completeTupleSupplied(nightLightProperties);
  // Older Config1 services expose the original Night Light settings only.
  // The new fields travel with that tuple, except for transient runtime state.
  const auto dimmingSupplied = completeTupleSupplied(
      {QStringLiteral("NightLightBrightness"), QStringLiteral("NightLightTwilight")});
  if (!nightLightSupplied || !dimmingSupplied)
    return false;
  const bool nextRoutineSupported =
      requireComplete ? *dimmingSupplied : nightLightRoutineSupported_;
  if (*dimmingSupplied != (*nightLightSupplied && nextRoutineSupported))
    return false;
  for (const auto &key : {QStringLiteral("NightLightCurrentBrightness"),
                          QStringLiteral("NightLightOverride")}) {
    if (requireComplete ? properties.contains(key) != nextRoutineSupported
                        : properties.contains(key) && !nextRoutineSupported)
      return false;
  }
  const auto searchExperienceSupplied =
      completeTupleSupplied(searchExperienceProperties);
  const auto searchFilesystemSupplied =
      completeTupleSupplied(searchFilesystemProperties);
  const auto traySupplied = completeTupleSupplied(
      {QStringLiteral("TrayVisibleLimit"), QStringLiteral("TrayIconSpacing"),
       QStringLiteral("TrayExpansion"), QStringLiteral("TrayTint"),
       QStringLiteral("TrayTintStrength"), QStringLiteral("TrayOrder"),
       QStringLiteral("TrayHidden")});
  const auto timePreferencesSupplied = completeTupleSupplied(
      {QStringLiteral("TimeHourCycle"), QStringLiteral("TimeLocale"),
       QStringLiteral("TimeLeadingZero"), QStringLiteral("TimeShowPeriod")});
  const auto typographySupplied = completeTupleSupplied({QStringLiteral("FontFamily"), QStringLiteral("IconTheme")});
  if (!appearanceAutomationSupplied.has_value() ||
      !searchExperienceSupplied.has_value() ||
      !searchFilesystemSupplied.has_value() ||
      !traySupplied.has_value() ||
      !timePreferencesSupplied.has_value() || !typographySupplied.has_value()) {
    return false;
  }
  if ((properties.contains(QStringLiteral("BarHeight")) ||
       properties.contains(QStringLiteral("DockEnabled")) ||
       properties.contains(QStringLiteral("NotificationHistoryEnabled")) ||
       properties.contains(QStringLiteral("BatteryWarningsEnabled")) ||
       properties.contains(QStringLiteral("PreferredBluetoothAdapter")) ||
       properties.contains(QStringLiteral("HideLockScreenNotifications")) ||
       properties.contains(QStringLiteral("ConnectedFrameEnabled")) ||
       properties.contains(QStringLiteral("DockIconSize")) ||
       properties.contains(QStringLiteral("DockItemSpacing")) ||
       *traySupplied ||
       properties.contains(QStringLiteral("FrameRailThickness")) ||
       properties.contains(QStringLiteral("FrameInnerRadius")) ||
       properties.contains(QStringLiteral("DockPins")) ||
       properties.contains(QStringLiteral("DockPinnedDesktopIds")) ||
       properties.contains(QStringLiteral("DockPinnedDesktopId")) ||
       properties.contains(QStringLiteral("StandaloneBarOutput")) ||
       properties.contains(QStringLiteral("StandaloneBarAutoHide")) ||
       properties.contains(QStringLiteral("StandaloneBarVisibilityMode")) ||
       properties.contains(QStringLiteral("StandaloneDockOutput")) ||
       properties.contains(QStringLiteral("StandaloneDockEdge")) ||
       properties.contains(QStringLiteral("StandaloneBarEdge")) ||
       properties.contains(QStringLiteral("ConnectedFrameBarEdge")) ||
       properties.contains(QStringLiteral("ConnectedFrameDockEdge")) ||
       properties.contains(QStringLiteral("DockVisibilityMode")) ||
       properties.contains(QStringLiteral("ConnectedFrameOutput")) ||
       properties.contains(QStringLiteral("BarAttachmentMode")) ||
       sharedBorderSupplied || sharedSpacingSupplied ||
       properties.contains(QStringLiteral("AppearanceMode")) ||
       properties.contains(QStringLiteral("ApplicationThemesEnabled")) ||
       properties.contains(QStringLiteral("ControlStyle")) ||
       properties.contains(QStringLiteral("MapProvider")) ||
       *appearanceAutomationSupplied || *nightLightSupplied ||
       properties.contains(QStringLiteral("LauncherFavoriteDesktopIds")) ||
       properties.contains(QStringLiteral("WallpaperJson")) ||
       properties.contains(QStringLiteral("ColorsJson")) ||
       properties.contains(QStringLiteral("RecentColorsJson")) ||
       *searchExperienceSupplied || *searchFilesystemSupplied ||
       *timePreferencesSupplied || *typographySupplied ||
       properties.contains(QStringLiteral("TimeShowSeconds")) ||
       properties.contains(QStringLiteral("LockLoginSettingsJson")) ||
       properties.contains(QStringLiteral("IdleLockSettingsJson"))) &&
      !properties.contains(QStringLiteral("Revision"))) {
    return false;
  }

  auto nextBarHeight = barHeight_;
  bool nextDockEnabled = dockEnabled_;
  bool nextDockSupported = dockSupported_;
  const auto dock = properties.constFind(QStringLiteral("DockEnabled"));
  if (dock != properties.cend()) {
    if (dock->metaType().id() != QMetaType::Bool) return false;
    nextDockEnabled = dock->toBool();
    nextDockSupported = true;
  } else if (requireComplete) {
    nextDockEnabled = false;
    nextDockSupported = false;
  }
  bool nextNotificationHistoryEnabled = notificationHistoryEnabled_;
  bool nextNotificationHistorySupported = notificationHistorySupported_;
  const auto notificationHistory = properties.constFind(QStringLiteral("NotificationHistoryEnabled"));
  if (notificationHistory != properties.cend()) {
    if (notificationHistory->metaType().id() != QMetaType::Bool) return false;
    nextNotificationHistoryEnabled = notificationHistory->toBool();
    nextNotificationHistorySupported = true;
  } else if (requireComplete) {
    nextNotificationHistoryEnabled = false;
    nextNotificationHistorySupported = false;
  }
  bool nextBatteryWarningsEnabled = batteryWarningsEnabled_;
  QString nextAdapter = preferredBluetoothAdapter_;
  bool nextAdapterSupported = preferredBluetoothAdapterSupported_;
  const auto adapter = properties.constFind(QStringLiteral("PreferredBluetoothAdapter"));
  if (adapter != properties.cend()) {
    if (adapter->metaType().id() != QMetaType::QString || !isBluetoothAdapterPreference(adapter->toString()))
      return false;
    nextAdapter = adapter->toString();
    nextAdapterSupported = true;
  } else if (requireComplete) {
    nextAdapter.clear();
    nextAdapterSupported = false;
  }
  bool nextBatteryWarningsSupported = batteryWarningsSupported_;
  const auto batteryWarnings = properties.constFind(QStringLiteral("BatteryWarningsEnabled"));
  if (batteryWarnings != properties.cend()) {
    if (batteryWarnings->metaType().id() != QMetaType::Bool) return false;
    nextBatteryWarningsEnabled = batteryWarnings->toBool();
    nextBatteryWarningsSupported = true;
  } else if (requireComplete) {
    nextBatteryWarningsEnabled = true;
    nextBatteryWarningsSupported = false;
  }
  bool nextHideLockScreenNotifications = hideLockScreenNotifications_;
  bool nextLockNotificationPrivacySupported = lockNotificationPrivacySupported_;
  const auto privacy = properties.constFind(QStringLiteral("HideLockScreenNotifications"));
  if (privacy != properties.cend()) {
    if (privacy->metaType().id() != QMetaType::Bool) return false;
    nextHideLockScreenNotifications = privacy->toBool();
    nextLockNotificationPrivacySupported = true;
  } else if (requireComplete) {
    nextHideLockScreenNotifications = true;
    nextLockNotificationPrivacySupported = false;
  }
  bool nextConnectedFrameEnabled = connectedFrameEnabled_;
  bool nextConnectedFrameSupported = connectedFrameSupported_;
  const auto connectedFrame = properties.constFind(QStringLiteral("ConnectedFrameEnabled"));
  if (connectedFrame != properties.cend()) {
    if (connectedFrame->metaType().id() != QMetaType::Bool) return false;
    nextConnectedFrameEnabled = connectedFrame->toBool();
    nextConnectedFrameSupported = true;
  } else if (requireComplete) {
    nextConnectedFrameEnabled = false;
    nextConnectedFrameSupported = false;
  }
  auto nextDockIconSize = dockIconSize_;
  bool nextDockIconSizeSupported = dockIconSizeSupported_;
  const auto size = properties.constFind(QStringLiteral("DockIconSize"));
  if (size != properties.cend()) {
    if (size->metaType().id() != QMetaType::UInt ||
        !ConfigValues::isValidDockIconSize(size->toUInt())) {
      return false;
    }
    nextDockIconSize = size->toUInt();
    nextDockIconSizeSupported = true;
  } else if (requireComplete) {
    nextDockIconSize = ConfigValues::defaultDockIconSize;
    nextDockIconSizeSupported = false;
  }
  auto nextDockItemSpacing = dockItemSpacing_;
  bool nextDockItemSpacingSupported = dockItemSpacingSupported_;
  const auto spacing = properties.constFind(QStringLiteral("DockItemSpacing"));
  if (spacing != properties.cend()) {
    if (spacing->metaType().id() != QMetaType::UInt ||
        !ConfigValues::isValidDockItemSpacing(spacing->toUInt())) {
      return false;
    }
    nextDockItemSpacing = spacing->toUInt();
    nextDockItemSpacingSupported = true;
  } else if (requireComplete) {
    nextDockItemSpacing = ConfigValues::defaultDockItemSpacing;
    nextDockItemSpacingSupported = false;
  }
  auto nextTrayPreferences = trayPreferences_;
  bool nextTraySupported = trayPreferencesSupported_;
  if (*traySupplied) {
    const auto decoded = decodeTrayPreferences(properties);
    if (!decoded)
      return false;
    nextTrayPreferences = *decoded;
    nextTraySupported = true;
  } else if (requireComplete) {
    nextTrayPreferences = defaultTrayPreferences();
    nextTraySupported = false;
  }
  auto nextFrameRailThickness = frameRailThickness_;
  bool nextFrameRailThicknessSupported = frameRailThicknessSupported_;
  const auto thickness = properties.constFind(QStringLiteral("FrameRailThickness"));
  if (thickness != properties.cend()) {
    if (thickness->metaType().id() != QMetaType::UInt ||
        !ConfigValues::isValidFrameRailThickness(thickness->toUInt())) {
      return false;
    }
    nextFrameRailThickness = thickness->toUInt();
    nextFrameRailThicknessSupported = true;
  } else if (requireComplete) {
    nextFrameRailThickness = ConfigValues::defaultFrameRailThickness;
    nextFrameRailThicknessSupported = false;
  }
  auto nextFrameInnerRadius = frameInnerRadius_;
  bool nextFrameInnerRadiusSupported = frameInnerRadiusSupported_;
  const auto radius = properties.constFind(QStringLiteral("FrameInnerRadius"));
  if (radius != properties.cend()) {
    if (radius->metaType().id() != QMetaType::UInt ||
        !ConfigValues::isValidFrameInnerRadius(radius->toUInt())) {
      return false;
    }
    nextFrameInnerRadius = radius->toUInt();
    nextFrameInnerRadiusSupported = true;
  } else if (requireComplete) {
    nextFrameInnerRadius = ConfigValues::defaultFrameInnerRadius;
    nextFrameInnerRadiusSupported = false;
  }
  auto nextDockPins = dockPinnedDesktopIds_;
  const auto allPins = properties.constFind(QStringLiteral("DockPins"));
  const auto pin = properties.constFind(QStringLiteral("DockPinnedDesktopId"));
  const auto pins = properties.constFind(QStringLiteral("DockPinnedDesktopIds"));
  const bool hasPin = pin != properties.cend();
  const bool hasPins = pins != properties.cend();
  const bool nextDockPinSupported = hasPin || (!requireComplete && dockPinSupported_);
  const bool nextDockPinsSupported = hasPins || (!requireComplete && dockPinsSupported_);
  uint nextDockPinLimit = requireComplete ? 0 : advertisedDockPinLimit_;
  const auto limit = properties.constFind(QStringLiteral("MaximumDockPins"));
  if (limit != properties.cend()) {
    if (!requireComplete || !hasPins || limit->metaType().id() != QMetaType::UInt || !limit->toUInt())
      return false;
    nextDockPinLimit = std::min<uint>(limit->toUInt(), DockPin::maximumPins);
  }
  bool nextDockPinDropSupported = !requireComplete && dockPinDropSupported_;
  const auto drop = properties.constFind(QStringLiteral("DockPinDropSupported"));
  if (drop != properties.cend()) {
    if (!requireComplete || !nextDockPinLimit || drop->metaType().id() != QMetaType::Bool)
      return false;
    nextDockPinDropSupported = drop->toBool();
  }
  if (hasPin && (pin->metaType().id() != QMetaType::QString || !DockPin::isValid(pin->toString())))
    return false;
  if (hasPins && pins->metaType() != QMetaType::fromType<QStringList>())
    return false;
  if (allPins != properties.cend()) {
    if (!nextDockPinLimit || allPins->metaType() != QMetaType::fromType<QStringList>())
      return false;
    nextDockPins = allPins->toStringList();
    if (nextDockPins.size() > nextDockPinLimit || !DockPin::isValidList(nextDockPins))
      return false;
  } else if (nextDockPinLimit && requireComplete) {
    return false;
  } else if (hasPins && !nextDockPinLimit) {
    nextDockPins = pins->toStringList();
    if (nextDockPins.size() > 2 || !DockPin::isValidList(nextDockPins)) return false;
  } else if (!nextDockPinsSupported && (requireComplete || hasPin)) {
    // Project the original single-pin Config1 property for read-only consumers.
    nextDockPins.clear();
    if (hasPin && !pin->toString().isEmpty())
      nextDockPins.append(pin->toString());
  }
  // All advertised projections must describe the same committed order.
  if (nextDockPinLimit && nextDockPins.mid(0, 2) != (hasPins ? pins->toStringList() : dockPinnedDesktopIds_.mid(0, 2)))
    return false;
  if (nextDockPinsSupported && (!nextDockPinSupported ||
      nextDockPins.value(0) != (hasPin ? pin->toString() : dockPinnedDesktopId())))
    return false;
  const auto readDisplayOutput = [&](const QString &key, QString &output, bool &supported) {
    const auto property = properties.constFind(key);
    if (property != properties.cend()) {
      if (property->metaType().id() != QMetaType::QString)
        return false;
      const auto connector = property->toString();
      if (!connector.isEmpty() && !WallpaperSettings::isValidConnector(connector))
        return false;
      output = connector;
      supported = true;
    } else if (requireComplete) {
      output.clear();
      supported = false;
    }
    return true;
  };
  bool nextStandaloneBarAutoHide = standaloneBarAutoHide();
  bool nextStandaloneBarAutoHideSupported = standaloneBarAutoHideSupported_;
  const auto autoHide = properties.constFind(QStringLiteral("StandaloneBarAutoHide"));
  if (autoHide != properties.cend()) {
    if (autoHide->metaType().id() != QMetaType::Bool) return false;
    nextStandaloneBarAutoHide = autoHide->toBool();
    nextStandaloneBarAutoHideSupported = true;
  } else if (requireComplete) {
    nextStandaloneBarAutoHide = false;
    nextStandaloneBarAutoHideSupported = false;
  }
  auto nextStandaloneBarOutput = standaloneBarOutput_;
  auto nextStandaloneBarOutputSupported = standaloneBarOutputSupported_;
  auto nextStandaloneDockOutput = standaloneDockOutput_;
  auto nextStandaloneDockOutputSupported = standaloneDockOutputSupported_;
  auto nextConnectedFrameOutput = connectedFrameOutput_;
  auto nextConnectedFrameOutputSupported = connectedFrameOutputSupported_;
  if (!readDisplayOutput(QStringLiteral("StandaloneBarOutput"), nextStandaloneBarOutput, nextStandaloneBarOutputSupported) ||
      !readDisplayOutput(QStringLiteral("StandaloneDockOutput"), nextStandaloneDockOutput, nextStandaloneDockOutputSupported) ||
      !readDisplayOutput(QStringLiteral("ConnectedFrameOutput"), nextConnectedFrameOutput, nextConnectedFrameOutputSupported)) {
    return false;
  }
  auto nextStandaloneDockEdge = standaloneDockEdge_;
  auto nextStandaloneDockEdgeSupported = standaloneDockEdgeSupported_;
  auto nextStandaloneBarEdge = standaloneBarEdge_;
  auto nextStandaloneBarEdgeSupported = standaloneBarEdgeSupported_;
  auto nextConnectedFrameBarEdge = connectedFrameBarEdge_;
  auto nextConnectedFrameBarEdgeSupported = connectedFrameBarEdgeSupported_;
  auto nextConnectedFrameDockEdge = connectedFrameDockEdge_;
  auto nextConnectedFrameDockEdgeSupported = connectedFrameDockEdgeSupported_;
  auto nextStandaloneBarVisibilityMode = standaloneBarVisibilityMode_;
  auto nextStandaloneBarVisibilityModeSupported = standaloneBarVisibilityModeSupported_;
  auto nextDockVisibilityMode = dockVisibilityMode_;
  auto nextDockVisibilityModeSupported = dockVisibilityModeSupported_;
  auto nextBarAttachmentMode = barAttachmentMode_;
  auto nextBarAttachmentModeSupported = barAttachmentModeSupported_;
  const auto readChoice = [&](const QString &key, QString &value, bool &supported,
                              const QString &fallback, auto isValid) {
    const auto property = properties.constFind(key);
    if (property != properties.cend()) {
      if (property->metaType().id() != QMetaType::QString || !isValid(property->toString()))
        return false;
      value = property->toString();
      supported = true;
    } else if (requireComplete) {
      value = fallback;
      supported = false;
    }
    return true;
  };
  if (!readChoice(QStringLiteral("StandaloneDockEdge"), nextStandaloneDockEdge, nextStandaloneDockEdgeSupported,
                  ConfigValues::defaultStandaloneDockEdge, ConfigValues::isValidPanelEdge) ||
      !readChoice(QStringLiteral("StandaloneBarEdge"), nextStandaloneBarEdge, nextStandaloneBarEdgeSupported,
                  ConfigValues::defaultBarEdge, ConfigValues::isValidPanelEdge) ||
      !readChoice(QStringLiteral("ConnectedFrameBarEdge"), nextConnectedFrameBarEdge, nextConnectedFrameBarEdgeSupported,
                  ConfigValues::defaultBarEdge, ConfigValues::isValidPanelEdge) ||
      !readChoice(QStringLiteral("ConnectedFrameDockEdge"), nextConnectedFrameDockEdge, nextConnectedFrameDockEdgeSupported,
                  ConfigValues::defaultStandaloneDockEdge, ConfigValues::isValidPanelEdge) ||
      !readChoice(QStringLiteral("StandaloneBarVisibilityMode"), nextStandaloneBarVisibilityMode, nextStandaloneBarVisibilityModeSupported,
                  ConfigValues::defaultPanelVisibilityMode, ConfigValues::isValidPanelVisibilityMode) ||
      !readChoice(QStringLiteral("DockVisibilityMode"), nextDockVisibilityMode, nextDockVisibilityModeSupported,
                  ConfigValues::defaultPanelVisibilityMode, ConfigValues::isValidPanelVisibilityMode) ||
      !readChoice(QStringLiteral("BarAttachmentMode"), nextBarAttachmentMode, nextBarAttachmentModeSupported,
                  ConfigValues::automaticBarAttachmentMode, ConfigValues::isValidBarAttachmentMode))
    return false;
  if (!nextStandaloneBarVisibilityModeSupported) {
    nextStandaloneBarVisibilityMode = ConfigValues::panelVisibilityFromAutoHide(nextStandaloneBarAutoHide);
  } else if (!nextStandaloneBarAutoHideSupported ||
             nextStandaloneBarAutoHide != (nextStandaloneBarVisibilityMode != ConfigValues::defaultPanelVisibilityMode)) {
    return false;
  }
  const PanelLayout panelLayout{nextStandaloneBarOutput, nextStandaloneDockOutput, nextConnectedFrameOutput,
                           nextStandaloneBarEdge, nextStandaloneDockEdge, nextConnectedFrameBarEdge,
                           nextConnectedFrameDockEdge, nextDockEnabled, nextConnectedFrameEnabled};
  if (!panelLayout.activeConflict().isEmpty())
    return false;
  auto nextFontFamily = fontFamily_;
  auto nextIconTheme = iconTheme_;
  auto nextTypographySupported = sharedTypographySupported_;
  if (*typographySupplied) {
    const auto font = properties.value(QStringLiteral("FontFamily"));
    const auto icons = properties.value(QStringLiteral("IconTheme"));
    if (font.metaType().id() != QMetaType::QString || icons.metaType().id() != QMetaType::QString ||
        !isValidSharedTypographyName(font.toString()) || !isValidSharedTypographyName(icons.toString())) return false;
    nextFontFamily = font.toString();
    nextIconTheme = icons.toString();
    nextTypographySupported = true;
  } else if (requireComplete) {
    nextFontFamily.clear();
    nextIconTheme.clear();
    nextTypographySupported = false;
  }
  auto nextLockLoginSettings = lockLoginSettings_;
  auto nextLockLoginSupported = lockLoginSettingsSupported_;
  const auto layout = properties.constFind(QStringLiteral("LockLoginSettingsJson"));
  if (layout != properties.cend()) {
    if (layout->metaType().id() != QMetaType::QString) return false;
    QString error;
    const auto parsed = lockLoginConfigFromJson(layout->toString(), error);
    if (!parsed) return false;
    nextLockLoginSettings = lockLoginConfigToObject(*parsed).toVariantMap();
    nextLockLoginSupported = true;
  } else if (requireComplete) {
    nextLockLoginSettings = lockLoginConfigToObject(LockLoginConfig()).toVariantMap();
    nextLockLoginSupported = false;
  }
  auto nextTimeShowSeconds = timeShowSeconds_;
  auto nextIdleLockSettings = idleLockSettings_;
  auto nextIdleLockSupported = idleLockSettingsSupported_;
  const auto idle = properties.constFind(QStringLiteral("IdleLockSettingsJson"));
  if (idle != properties.cend()) {
    if (idle->metaType().id() != QMetaType::QString) return false;
    QString error;
    const auto parsed = idleLockConfigFromJson(idle->toString(), error);
    if (!parsed) return false;
    nextIdleLockSettings = idleLockConfigToObject(*parsed).toVariantMap();
    nextIdleLockSupported = true;
  } else if (requireComplete) {
    nextIdleLockSettings = idleLockConfigToObject(IdleLockConfig()).toVariantMap();
    nextIdleLockSupported = false;
  }
  auto nextTimeShowSecondsSupported = timeShowSecondsSupported_;
  const auto seconds = properties.constFind(QStringLiteral("TimeShowSeconds"));
  if (seconds != properties.cend()) {
    if (seconds->metaType().id() != QMetaType::Bool) return false;
    nextTimeShowSeconds = seconds->toBool();
    nextTimeShowSecondsSupported = true;
  } else if (requireComplete) {
    nextTimeShowSeconds = false;
    nextTimeShowSecondsSupported = false;
  }
  auto nextTimeHourCycle = timeHourCycle_;
  auto nextTimeLocale = timeLocale_;
  auto nextTimeLeadingZero = timeLeadingZero_;
  auto nextTimeShowPeriod = timeShowPeriod_;
  auto nextTimePreferencesSupported = timePreferencesSupported_;
  if (*timePreferencesSupplied) {
    const auto cycle = properties.value(QStringLiteral("TimeHourCycle"));
    const auto locale = properties.value(QStringLiteral("TimeLocale"));
    const auto leadingZero = properties.value(QStringLiteral("TimeLeadingZero"));
    const auto showPeriod = properties.value(QStringLiteral("TimeShowPeriod"));
    if (cycle.metaType().id() != QMetaType::QString ||
        locale.metaType().id() != QMetaType::QString ||
        leadingZero.metaType().id() != QMetaType::Bool ||
        showPeriod.metaType().id() != QMetaType::Bool ||
        !TimePreferences::isValidHourCycle(cycle.toString()) ||
        !TimePreferences::isValidLocale(locale.toString()))
      return false;
    nextTimeHourCycle = cycle.toString();
    nextTimeLocale = locale.toString();
    nextTimeLeadingZero = leadingZero.toBool();
    nextTimeShowPeriod = showPeriod.toBool();
    nextTimePreferencesSupported = true;
  } else if (requireComplete) {
    nextTimeHourCycle = QStringLiteral("12h");
    nextTimeLocale.clear();
    nextTimeLeadingZero = false;
    nextTimeShowPeriod = true;
    nextTimePreferencesSupported = false;
  }
  auto nextColorsSettings = colorsSettings_;
  auto nextColorsSupported = colorsSupported_;
  auto nextRecentColors = recentColors_;
  const auto colors = properties.constFind(QStringLiteral("ColorsJson"));
  const auto recentColors = properties.constFind(QStringLiteral("RecentColorsJson"));
  if (requireComplete && (colors != properties.cend()) !=
                             (recentColors != properties.cend()))
    return false;
  if (colors != properties.cend()) {
    if (colors->metaType().id() != QMetaType::QString)
      return false;
    QString error;
    const auto parsed = colorConfigFromJson(colors->toString(), error);
    if (!parsed)
      return false;
    nextColorsSettings = colorConfigToObject(*parsed).toVariantMap();
    nextColorsSupported = true;
  } else if (requireComplete) {
    nextColorsSupported = false;
    nextRecentColors.clear();
  }
  if (recentColors != properties.cend()) {
    if (recentColors->metaType().id() != QMetaType::QString)
      return false;
    QString error;
    const auto parsed = recentColorsFromJson(recentColors->toString(), error);
    if (!parsed)
      return false;
    nextRecentColors = recentColorsToArray(*parsed).toVariantList();
  }
  auto nextWallpaperSettings = wallpaperSettings_;
  auto nextWallpaperSupported = wallpaperSupported_;
  auto nextWallpaperRotationSupported = wallpaperRotationSupported_;
  const auto wallpaper = properties.constFind(QStringLiteral("WallpaperJson"));
  if (wallpaper != properties.cend()) {
    if (wallpaper->metaType().id() != QMetaType::QString) {
      return false;
    }
    QString error;
    const auto parsed = wallpaperConfigFromJson(wallpaper->toString(), error);
    if (!parsed) {
      return false;
    }
    nextWallpaperSettings = wallpaperConfigToObject(*parsed).toVariantMap();
    nextWallpaperSupported = true;
    const auto raw = QJsonDocument::fromJson(wallpaper->toString().toUtf8()).object();
    nextWallpaperRotationSupported = raw.value(QStringLiteral("default")).toObject()
                                         .value(QStringLiteral("rotation")).isObject();
  } else if (requireComplete) {
    nextWallpaperSupported = false;
    nextWallpaperRotationSupported = false;
  }
  auto nextShellBorderEnabled = shellBorderEnabled_;
  auto nextShellBorderWidth = shellBorderWidth_;
  auto nextShellBorderRadius = shellBorderRadius_;
  auto nextSyncHyprlandWindowBorders = syncHyprlandWindowBorders_;
  auto nextShellInnerSpacing = shellInnerSpacing_;
  auto nextShellOuterSpacing = shellOuterSpacing_;
  auto nextSyncHyprlandWindowSpacing = syncHyprlandWindowSpacing_;
  auto nextAppearanceMode = appearanceMode_;
  bool nextApplicationThemesEnabled = applicationThemesEnabled_;
  bool nextApplicationThemesSupported = applicationThemesSupported_;
  const auto themes = properties.constFind(QStringLiteral("ApplicationThemesEnabled"));
  if (themes != properties.cend()) {
    if (themes->metaType().id() != QMetaType::Bool || (!requireComplete && !applicationThemesSupported_))
      return false;
    nextApplicationThemesEnabled = themes->toBool();
    nextApplicationThemesSupported = true;
  } else if (requireComplete) {
    nextApplicationThemesEnabled = false;
    nextApplicationThemesSupported = false;
  }
  auto nextControlStyle = controlStyle_;
  bool nextControlStyleSupported = controlStyleSupported_;
  const auto style = properties.constFind(QStringLiteral("ControlStyle"));
  if (style != properties.cend()) {
    if (style->metaType().id() != QMetaType::QString ||
        !ConfigValues::isValidControlStyle(style->toString()))
      return false;
    nextControlStyle = style->toString();
    nextControlStyleSupported = true;
  } else if (requireComplete) {
    nextControlStyle = ConfigValues::defaultControlStyle;
    nextControlStyleSupported = false;
  }
  auto nextMapProvider = mapProvider_;
  bool nextMapProviderSupported = mapProviderSupported_;
  const auto mapChoice = properties.constFind(QStringLiteral("MapProvider"));
  if (mapChoice != properties.cend()) {
    if (mapChoice->metaType().id() != QMetaType::QString ||
        !ConfigValues::isValidMapProvider(mapChoice->toString()))
      return false;
    nextMapProvider = mapChoice->toString();
    nextMapProviderSupported = true;
  } else if (requireComplete) {
    nextMapProvider = ConfigValues::defaultMapProvider;
    nextMapProviderSupported = false;
  }
  auto nextEffectiveAppearanceMode = effectiveAppearanceMode_;
  const auto effective = properties.constFind(QStringLiteral("EffectiveAppearanceMode"));
  if (effective != properties.cend()) {
    if (effective->metaType().id() != QMetaType::QString ||
        (effective->toString() != QStringLiteral("light") && effective->toString() != QStringLiteral("dark")))
      return false;
    nextEffectiveAppearanceMode = effective->toString();
  } else if (requireComplete) {
    nextEffectiveAppearanceMode.clear();
  }
  auto nextAppearanceAutomationSource = appearanceAutomationSource_;
  auto nextAppearanceScheduleMode = appearanceScheduleMode_;
  auto nextAppearanceDarkStartMinute = appearanceDarkStartMinute_;
  auto nextAppearanceLightStartMinute = appearanceLightStartMinute_;
  auto nextAppearanceLocationSource = appearanceLocationSource_;
  auto nextAppearanceHasLocation = appearanceHasLocation_;
  auto nextAppearanceLatitude = appearanceLatitude_;
  auto nextAppearanceLongitude = appearanceLongitude_;
  auto nextScheduledAppearanceMode = scheduledAppearanceMode_;
  auto nextAppearanceNextTransition = appearanceNextTransition_;
  auto nextAppearanceSunrise = appearanceSunrise_;
  auto nextAppearanceSunset = appearanceSunset_;
  auto nextAppearanceAutomationStatus = appearanceAutomationStatus_;
  auto nextNightLightEnabled = nightLightEnabled_;
  auto nextNightLightAutomatic = nightLightAutomatic_;
  auto nextNightLightScheduleMode = nightLightScheduleMode_;
  auto nextNightLightDarkStartMinute = nightLightDarkStartMinute_;
  auto nextNightLightLightStartMinute = nightLightLightStartMinute_;
  auto nextNightLightLocationSource = nightLightLocationSource_;
  auto nextNightLightHasLocation = nightLightHasLocation_;
  auto nextNightLightLatitude = nightLightLatitude_;
  auto nextNightLightLongitude = nightLightLongitude_;
  auto nextNightLightTemperature = nightLightTemperature_;
  auto nextNightLightDayTemperature = nightLightDayTemperature_;
  auto nextNightLightGradual = nightLightGradual_;
  auto nextNightLightBrightness = nextRoutineSupported
      ? nightLightBrightness_ : ConfigValues::maximumNightLightBrightness;
  auto nextNightLightTwilight = nextRoutineSupported && nightLightTwilight_;
  auto nextLauncherFavoriteDesktopIds = launcherFavoriteDesktopIds_;
  auto nextSearchDefaultSurfaceMode = searchDefaultSurfaceMode_;
  auto nextSearchApplicationResultsEnabled = searchApplicationResultsEnabled_;
  auto nextSearchWebResultsEnabled = searchWebResultsEnabled_;
  auto nextSearchWebEngine = searchWebEngine_;
  auto nextSearchFilesystemEnabled = searchFilesystemEnabled_;
  auto nextSearchFilesystemRoots = searchFilesystemRoots_;
  auto nextSearchFilesystemIncludeHidden = searchFilesystemIncludeHidden_;
  auto nextSearchFilesystemFollowSymlinks = searchFilesystemFollowSymlinks_;
  auto nextSearchFilesystemIncludeNestedMounts =
      searchFilesystemIncludeNestedMounts_;
  auto nextSearchFilesystemAllowRemoteFilesystems =
      searchFilesystemAllowRemoteFilesystems_;
  auto nextSearchFilesystemSearchTextAndMarkupContents =
      searchFilesystemSearchTextAndMarkupContents_;
  auto nextSearchFilesystemSearchSourceCodeContents =
      searchFilesystemSearchSourceCodeContents_;
  auto nextSearchFilesystemSearchDocumentContents =
      searchFilesystemSearchDocumentContents_;
  auto nextSearchFilesystemSearchDocumentProperties =
      searchFilesystemSearchDocumentProperties_;
  auto nextSearchFilesystemSearchMediaMetadata =
      searchFilesystemSearchMediaMetadata_;
  auto nextSearchFilesystemSearchEmbeddedGpsLocation =
      searchFilesystemSearchEmbeddedGpsLocation_;
  auto nextSearchFilesystemSearchUserExtendedAttributes =
      searchFilesystemSearchUserExtendedAttributes_;
  auto nextSearchFilesystemMaximumExtractedInputSizeMiB =
      searchFilesystemMaximumExtractedInputSizeMiB_;
  auto nextSearchFilesystemShowMatchedExcerpts =
      searchFilesystemShowMatchedExcerpts_;
  auto nextHyprsunsetAvailable = hyprsunsetAvailable_;
  auto nextNightLightRuntimeState = nightLightRuntimeState_;
  auto nextNightLightCurrentTemperature = nightLightCurrentTemperature_;
  auto nextNightLightCurrentBrightness =
      nextRoutineSupported ? nightLightCurrentBrightness_ : 0U;
  auto nextNightLightOverride =
      nextRoutineSupported ? nightLightOverride_ : QStringLiteral("auto");
  auto nextNightLightNextTransition = nightLightNextTransition_;
  auto nextNightLightSunrise = nightLightSunrise_;
  auto nextNightLightSunset = nightLightSunset_;
  auto nextNightLightStatus = nightLightStatus_;
  auto nextRevision = revision_;
  auto nextRecoveryState = recoveryState_;

  const auto barHeight = properties.constFind(QStringLiteral("BarHeight"));
  if (barHeight != properties.cend()) {
    if (barHeight->metaType().id() != QMetaType::UInt) {
      return false;
    }
    nextBarHeight = barHeight->toUInt();
    if (nextBarHeight < ConfigValues::minimumBarHeight ||
        nextBarHeight > ConfigValues::maximumBarHeight) {
      return false;
    }
  }

  const auto shellBorderEnabled =
      properties.constFind(QStringLiteral("ShellBorderEnabled"));
  if (shellBorderEnabled != properties.cend()) {
    if (shellBorderEnabled->metaType().id() != QMetaType::Bool) {
      return false;
    }
    nextShellBorderEnabled = shellBorderEnabled->toBool();
  }

  const auto shellBorderWidth =
      properties.constFind(QStringLiteral("ShellBorderWidth"));
  if (shellBorderWidth != properties.cend()) {
    if (shellBorderWidth->metaType().id() != QMetaType::UInt) {
      return false;
    }
    nextShellBorderWidth = shellBorderWidth->toUInt();
    if (nextShellBorderWidth < ConfigValues::minimumShellBorderWidth ||
        nextShellBorderWidth > ConfigValues::maximumShellBorderWidth) {
      return false;
    }
  }

  const auto shellBorderRadius =
      properties.constFind(QStringLiteral("ShellBorderRadius"));
  if (shellBorderRadius != properties.cend()) {
    if (shellBorderRadius->metaType().id() != QMetaType::UInt) {
      return false;
    }
    nextShellBorderRadius = shellBorderRadius->toUInt();
    if (nextShellBorderRadius < ConfigValues::minimumShellBorderRadius ||
        nextShellBorderRadius > ConfigValues::maximumShellBorderRadius) {
      return false;
    }
  }

  const auto syncHyprlandWindowBorders =
      properties.constFind(QStringLiteral("SyncHyprlandWindowBorders"));
  if (syncHyprlandWindowBorders != properties.cend()) {
    if (syncHyprlandWindowBorders->metaType().id() != QMetaType::Bool) {
      return false;
    }
    nextSyncHyprlandWindowBorders = syncHyprlandWindowBorders->toBool();
  }

  const auto shellInnerSpacing =
      properties.constFind(QStringLiteral("ShellInnerSpacing"));
  if (shellInnerSpacing != properties.cend()) {
    if (shellInnerSpacing->metaType().id() != QMetaType::UInt) {
      return false;
    }
    nextShellInnerSpacing = shellInnerSpacing->toUInt();
    if (nextShellInnerSpacing < ConfigValues::minimumShellSpacing ||
        nextShellInnerSpacing > ConfigValues::maximumShellSpacing) {
      return false;
    }
  }

  const auto shellOuterSpacing =
      properties.constFind(QStringLiteral("ShellOuterSpacing"));
  if (shellOuterSpacing != properties.cend()) {
    if (shellOuterSpacing->metaType().id() != QMetaType::UInt) {
      return false;
    }
    nextShellOuterSpacing = shellOuterSpacing->toUInt();
    if (nextShellOuterSpacing < ConfigValues::minimumShellSpacing ||
        nextShellOuterSpacing > ConfigValues::maximumShellSpacing) {
      return false;
    }
  }

  const auto syncHyprlandWindowSpacing =
      properties.constFind(QStringLiteral("SyncHyprlandWindowSpacing"));
  if (syncHyprlandWindowSpacing != properties.cend()) {
    if (syncHyprlandWindowSpacing->metaType().id() != QMetaType::Bool) {
      return false;
    }
    nextSyncHyprlandWindowSpacing = syncHyprlandWindowSpacing->toBool();
  }

  const auto revision = properties.constFind(QStringLiteral("Revision"));

  const auto appearanceMode =
      properties.constFind(QStringLiteral("AppearanceMode"));
  if (appearanceMode != properties.cend()) {
    if (appearanceMode->metaType().id() != QMetaType::QString) {
      return false;
    }
    nextAppearanceMode = appearanceMode->toString();
    if (!ConfigValues::isValidAppearanceMode(nextAppearanceMode)) {
      return false;
    }
  }

  const auto readString = [&properties](const QString &name, QString &target) {
    const auto value = properties.constFind(name);
    if (value == properties.cend()) {
      return true;
    }
    if (value->metaType().id() != QMetaType::QString) {
      return false;
    }
    target = value->toString();
    return target.size() <= 2048;
  };
  const auto readUInt = [&properties](const QString &name, uint &target) {
    const auto value = properties.constFind(name);
    if (value == properties.cend()) {
      return true;
    }
    if (value->metaType().id() != QMetaType::UInt) {
      return false;
    }
    target = value->toUInt();
    return true;
  };
  const auto readBool = [&properties](const QString &name, bool &target) {
    const auto value = properties.constFind(name);
    if (value == properties.cend()) {
      return true;
    }
    if (value->metaType().id() != QMetaType::Bool) {
      return false;
    }
    target = value->toBool();
    return true;
  };
  const auto readDouble = [&properties](const QString &name, double &target) {
    const auto value = properties.constFind(name);
    if (value == properties.cend()) {
      return true;
    }
    if (value->metaType().id() != QMetaType::Double) {
      return false;
    }
    target = value->toDouble();
    return std::isfinite(target);
  };

  if (!readString(QStringLiteral("AppearanceAutomationSource"),
                  nextAppearanceAutomationSource) ||
      !readString(QStringLiteral("AppearanceScheduleMode"),
                  nextAppearanceScheduleMode) ||
      !readUInt(QStringLiteral("AppearanceDarkStartMinute"),
                nextAppearanceDarkStartMinute) ||
      !readUInt(QStringLiteral("AppearanceLightStartMinute"),
                nextAppearanceLightStartMinute) ||
      !readString(QStringLiteral("AppearanceLocationSource"),
                  nextAppearanceLocationSource) ||
      !readBool(QStringLiteral("AppearanceHasLocation"),
                nextAppearanceHasLocation) ||
      !readDouble(QStringLiteral("AppearanceLatitude"),
                  nextAppearanceLatitude) ||
      !readDouble(QStringLiteral("AppearanceLongitude"),
                  nextAppearanceLongitude) ||
      !ConfigValues::isValidAppearanceAutomationSource(
          nextAppearanceAutomationSource) ||
      !ConfigValues::isValidScheduleMode(nextAppearanceScheduleMode) ||
      nextAppearanceDarkStartMinute > ConfigValues::maximumScheduleMinute ||
      nextAppearanceLightStartMinute > ConfigValues::maximumScheduleMinute ||
      nextAppearanceDarkStartMinute == nextAppearanceLightStartMinute ||
      !ConfigValues::isValidLocationSource(nextAppearanceLocationSource) ||
      nextAppearanceLatitude < -90.0 || nextAppearanceLatitude > 90.0 ||
      nextAppearanceLongitude < -180.0 || nextAppearanceLongitude > 180.0) {
    return false;
  }

  if (!readString(QStringLiteral("ScheduledAppearanceMode"),
                  nextScheduledAppearanceMode) ||
      !readString(QStringLiteral("AppearanceNextTransition"),
                  nextAppearanceNextTransition) ||
      !readString(QStringLiteral("AppearanceSunrise"), nextAppearanceSunrise) ||
      !readString(QStringLiteral("AppearanceSunset"), nextAppearanceSunset) ||
      !readString(QStringLiteral("AppearanceAutomationStatus"),
                  nextAppearanceAutomationStatus) ||
      (nextScheduledAppearanceMode != QStringLiteral("system") &&
       nextScheduledAppearanceMode != QStringLiteral("light") &&
       nextScheduledAppearanceMode != QStringLiteral("dark") &&
       nextScheduledAppearanceMode != QStringLiteral("unavailable"))) {
    return false;
  }

  if (!readBool(QStringLiteral("NightLightEnabled"), nextNightLightEnabled) ||
      !readBool(QStringLiteral("NightLightAutomatic"),
                nextNightLightAutomatic) ||
      !readString(QStringLiteral("NightLightScheduleMode"),
                  nextNightLightScheduleMode) ||
      !readUInt(QStringLiteral("NightLightDarkStartMinute"),
                nextNightLightDarkStartMinute) ||
      !readUInt(QStringLiteral("NightLightLightStartMinute"),
                nextNightLightLightStartMinute) ||
      !readString(QStringLiteral("NightLightLocationSource"),
                  nextNightLightLocationSource) ||
      !readBool(QStringLiteral("NightLightHasLocation"),
                nextNightLightHasLocation) ||
      !readDouble(QStringLiteral("NightLightLatitude"),
                  nextNightLightLatitude) ||
      !readDouble(QStringLiteral("NightLightLongitude"),
                  nextNightLightLongitude) ||
      !readUInt(QStringLiteral("NightLightTemperature"),
                nextNightLightTemperature) ||
      !readUInt(QStringLiteral("NightLightDayTemperature"),
                nextNightLightDayTemperature) ||
      !readBool(QStringLiteral("NightLightGradual"), nextNightLightGradual) ||
      !readUInt(QStringLiteral("NightLightBrightness"), nextNightLightBrightness) ||
      !ConfigValues::isValidNightLightBrightness(nextNightLightBrightness) ||
      !readBool(QStringLiteral("NightLightTwilight"), nextNightLightTwilight) ||
      !ConfigValues::isValidScheduleMode(nextNightLightScheduleMode) ||
      nextNightLightDarkStartMinute > ConfigValues::maximumScheduleMinute ||
      nextNightLightLightStartMinute > ConfigValues::maximumScheduleMinute ||
      nextNightLightDarkStartMinute == nextNightLightLightStartMinute ||
      !ConfigValues::isValidLocationSource(nextNightLightLocationSource) ||
      nextNightLightLatitude < -90.0 || nextNightLightLatitude > 90.0 ||
      nextNightLightLongitude < -180.0 || nextNightLightLongitude > 180.0 ||
      nextNightLightTemperature < ConfigValues::minimumNightLightTemperature ||
      nextNightLightTemperature > ConfigValues::maximumNightTemperature ||
      nextNightLightDayTemperature < nextNightLightTemperature ||
      nextNightLightDayTemperature >
          ConfigValues::maximumNightLightTemperature) {
    return false;
  }

  if (!readBool(QStringLiteral("HyprsunsetAvailable"),
                nextHyprsunsetAvailable) ||
      !readString(QStringLiteral("NightLightRuntimeState"),
                  nextNightLightRuntimeState) ||
      !readUInt(QStringLiteral("NightLightCurrentTemperature"),
                nextNightLightCurrentTemperature) ||
      !readUInt(QStringLiteral("NightLightCurrentBrightness"),
                nextNightLightCurrentBrightness) ||
      (nextNightLightCurrentBrightness != 0 &&
       !ConfigValues::isValidNightLightBrightness(nextNightLightCurrentBrightness)) ||
      !readString(QStringLiteral("NightLightOverride"), nextNightLightOverride) ||
      (nextNightLightOverride != QStringLiteral("auto") &&
       nextNightLightOverride != QStringLiteral("warm") &&
       nextNightLightOverride != QStringLiteral("pause")) ||
      !readString(QStringLiteral("NightLightNextTransition"),
                  nextNightLightNextTransition) ||
      !readString(QStringLiteral("NightLightSunrise"), nextNightLightSunrise) ||
      !readString(QStringLiteral("NightLightSunset"), nextNightLightSunset) ||
      !readString(QStringLiteral("NightLightStatus"), nextNightLightStatus) ||
      nextNightLightCurrentTemperature >
          ConfigValues::maximumNightLightTemperature) {
    return false;
  }

  const auto launcherFavoriteDesktopIds =
      properties.constFind(QStringLiteral("LauncherFavoriteDesktopIds"));
  if (launcherFavoriteDesktopIds != properties.cend()) {
    if (launcherFavoriteDesktopIds->metaType() !=
        QMetaType::fromType<QStringList>()) {
      return false;
    }
    nextLauncherFavoriteDesktopIds = launcherFavoriteDesktopIds->toStringList();
    if (!LauncherFavorites::isValid(nextLauncherFavoriteDesktopIds)) {
      return false;
    }
  }

  if (!readString(QStringLiteral("SearchDefaultSurfaceMode"),
                  nextSearchDefaultSurfaceMode) ||
      !readBool(QStringLiteral("SearchApplicationResultsEnabled"),
                nextSearchApplicationResultsEnabled) ||
      !readBool(QStringLiteral("SearchWebResultsEnabled"),
                nextSearchWebResultsEnabled) ||
      !readString(QStringLiteral("SearchWebEngine"), nextSearchWebEngine) ||
      !SearchSettings::isValidExperience({
          .defaultSurfaceMode = nextSearchDefaultSurfaceMode,
          .applicationResultsEnabled = nextSearchApplicationResultsEnabled,
          .webResultsEnabled = nextSearchWebResultsEnabled,
          .webEngine = nextSearchWebEngine,
      })) {
    return false;
  }

  const auto searchFilesystemRoots =
      properties.constFind(QStringLiteral("SearchFilesystemRoots"));
  if (searchFilesystemRoots != properties.cend()) {
    SearchFilesystemRoots typedRoots;
    if (searchFilesystemRoots->metaType() ==
        QMetaType::fromType<SearchFilesystemRoots>()) {
      typedRoots = searchFilesystemRoots->value<SearchFilesystemRoots>();
    } else if (searchFilesystemRoots->metaType() ==
               QMetaType::fromType<QDBusArgument>()) {
      const auto argument = searchFilesystemRoots->value<QDBusArgument>();
      if (argument.currentSignature() != QStringLiteral("a(sas)")) {
        return false;
      }
      typedRoots = qdbus_cast<SearchFilesystemRoots>(argument);
    } else {
      return false;
    }
    SearchFilesystemRoots normalizedRoots;
    if (!SearchSettings::normalizeFilesystemRoots(typedRoots,
                                                  normalizedRoots) ||
        normalizedRoots != typedRoots) {
      return false;
    }
    nextSearchFilesystemRoots = filesystemRootsToVariantList(normalizedRoots);
  }
  if (!readBool(QStringLiteral("SearchFilesystemEnabled"),
                nextSearchFilesystemEnabled) ||
      !readBool(QStringLiteral("SearchFilesystemIncludeHidden"),
                nextSearchFilesystemIncludeHidden) ||
      !readBool(QStringLiteral("SearchFilesystemFollowSymlinks"),
                nextSearchFilesystemFollowSymlinks) ||
      !readBool(QStringLiteral("SearchFilesystemIncludeNestedMounts"),
                nextSearchFilesystemIncludeNestedMounts) ||
      !readBool(QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
                nextSearchFilesystemAllowRemoteFilesystems) ||
      !readBool(QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
                nextSearchFilesystemSearchTextAndMarkupContents) ||
      !readBool(QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
                nextSearchFilesystemSearchSourceCodeContents) ||
      !readBool(QStringLiteral("SearchFilesystemSearchDocumentContents"),
                nextSearchFilesystemSearchDocumentContents) ||
      !readBool(QStringLiteral("SearchFilesystemSearchDocumentProperties"),
                nextSearchFilesystemSearchDocumentProperties) ||
      !readBool(QStringLiteral("SearchFilesystemSearchMediaMetadata"),
                nextSearchFilesystemSearchMediaMetadata) ||
      !readBool(QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
                nextSearchFilesystemSearchEmbeddedGpsLocation) ||
      !readBool(QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
                nextSearchFilesystemSearchUserExtendedAttributes) ||
      !readUInt(QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
                nextSearchFilesystemMaximumExtractedInputSizeMiB) ||
      !readBool(QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
                nextSearchFilesystemShowMatchedExcerpts)) {
    return false;
  }
  SearchFilesystemRoots completeFilesystemRoots;
  SearchFilesystemConfig normalizedFilesystem;
  if (!variantListToFilesystemRoots(nextSearchFilesystemRoots,
                                    completeFilesystemRoots) ||
      !SearchSettings::normalizeFilesystem(
          {
              .enabled = nextSearchFilesystemEnabled,
              .roots = completeFilesystemRoots,
              .includeHidden = nextSearchFilesystemIncludeHidden,
              .followSymlinks = nextSearchFilesystemFollowSymlinks,
              .includeNestedMounts = nextSearchFilesystemIncludeNestedMounts,
              .allowRemoteFilesystems =
                  nextSearchFilesystemAllowRemoteFilesystems,
              .searchTextAndMarkupContents =
                  nextSearchFilesystemSearchTextAndMarkupContents,
              .searchSourceCodeContents =
                  nextSearchFilesystemSearchSourceCodeContents,
              .searchDocumentContents =
                  nextSearchFilesystemSearchDocumentContents,
              .searchDocumentProperties =
                  nextSearchFilesystemSearchDocumentProperties,
              .searchMediaMetadata = nextSearchFilesystemSearchMediaMetadata,
              .searchEmbeddedGpsLocation =
                  nextSearchFilesystemSearchEmbeddedGpsLocation,
              .searchUserExtendedAttributes =
                  nextSearchFilesystemSearchUserExtendedAttributes,
              .maximumExtractedInputSize =
                  static_cast<SearchFilesystemInputSizeMiB>(
                      nextSearchFilesystemMaximumExtractedInputSizeMiB),
              .showMatchedExcerpts = nextSearchFilesystemShowMatchedExcerpts,
          },
          normalizedFilesystem) ||
      normalizedFilesystem.roots != completeFilesystemRoots) {
    return false;
  }

  if (revision != properties.cend()) {
    if (revision->metaType().id() != QMetaType::ULongLong) {
      return false;
    }
    nextRevision = revision->toULongLong();
  }

  const auto recoveryState =
      properties.constFind(QStringLiteral("RecoveryState"));
  if (recoveryState != properties.cend()) {
    if (recoveryState->metaType().id() != QMetaType::QString) {
      return false;
    }
    nextRecoveryState = recoveryState->toString();
  }

  const auto barHeightChanged = nextBarHeight != barHeight_;
  const bool dockChanged = nextDockEnabled != dockEnabled_;
  const bool dockSupportDidChange = nextDockSupported != dockSupported_;
  const bool notificationHistoryChanged = nextNotificationHistoryEnabled != notificationHistoryEnabled_;
  const bool notificationHistorySupportDidChange = nextNotificationHistorySupported != notificationHistorySupported_;
  const bool batteryWarningsChanged = nextBatteryWarningsEnabled != batteryWarningsEnabled_;
  const bool adapterChanged = nextAdapter != preferredBluetoothAdapter_;
  const bool adapterSupportChanged = nextAdapterSupported != preferredBluetoothAdapterSupported_;
  const bool batteryWarningsSupportDidChange = nextBatteryWarningsSupported != batteryWarningsSupported_;
  const bool lockPrivacyChanged = nextHideLockScreenNotifications != hideLockScreenNotifications_;
  const bool lockPrivacySupportChanged = nextLockNotificationPrivacySupported != lockNotificationPrivacySupported_;
  const bool connectedFrameChanged = nextConnectedFrameEnabled != connectedFrameEnabled_;
  const bool connectedFrameSupportDidChange = nextConnectedFrameSupported != connectedFrameSupported_;
  const bool iconSizeChanged = nextDockIconSize != dockIconSize_;
  const bool iconSizeSupportChanged = nextDockIconSizeSupported != dockIconSizeSupported_;
  const bool itemSpacingChanged = nextDockItemSpacing != dockItemSpacing_;
  const bool itemSpacingSupportChanged = nextDockItemSpacingSupported != dockItemSpacingSupported_;
  const bool trayChanged = nextTrayPreferences != trayPreferences_;
  const bool traySupportChanged = nextTraySupported != trayPreferencesSupported_;
  const bool thicknessChanged = nextFrameRailThickness != frameRailThickness_;
  const bool thicknessSupportChanged = nextFrameRailThicknessSupported != frameRailThicknessSupported_;
  const bool radiusChanged = nextFrameInnerRadius != frameInnerRadius_;
  const bool radiusSupportChanged = nextFrameInnerRadiusSupported != frameInnerRadiusSupported_;
  const bool dockPinsChanged = nextDockPins != dockPinnedDesktopIds_;
  const bool dockPinChanged = nextDockPins.value(0) != dockPinnedDesktopId();
  const bool dockPinsSupportUpdated = nextDockPinsSupported != dockPinsSupported_;
  const bool dockDropSupportChanged = nextDockPinDropSupported != dockPinDropSupported_;
  const bool dockLimitChanged = nextDockPinLimit != advertisedDockPinLimit_;
  const bool dockPinSupportUpdated = nextDockPinSupported != dockPinSupported_;
  const bool barOutputChanged = nextStandaloneBarOutput != standaloneBarOutput_;
  const bool barOutputSupportChanged = nextStandaloneBarOutputSupported != standaloneBarOutputSupported_;
  const bool dockOutputChanged = nextStandaloneDockOutput != standaloneDockOutput_;
  const bool dockOutputSupportChanged = nextStandaloneDockOutputSupported != standaloneDockOutputSupported_;
  const bool dockEdgeChanged = nextStandaloneDockEdge != standaloneDockEdge_;
  const bool dockEdgeSupportChanged = nextStandaloneDockEdgeSupported != standaloneDockEdgeSupported_;
  const bool standaloneBarModeChanged = nextStandaloneBarVisibilityMode != standaloneBarVisibilityMode_;
  const bool standaloneBarEdgeChanged = nextStandaloneBarEdge != standaloneBarEdge_;
  const bool connectedFrameBarEdgeChanged = nextConnectedFrameBarEdge != connectedFrameBarEdge_;
  const bool connectedFrameDockEdgeChanged = nextConnectedFrameDockEdge != connectedFrameDockEdge_;
  const bool dockVisibilityModeChanged = nextDockVisibilityMode != dockVisibilityMode_;
  const bool panelSupportChanged =
      nextStandaloneBarAutoHideSupported != standaloneBarAutoHideSupported_ ||
      nextStandaloneBarVisibilityModeSupported != standaloneBarVisibilityModeSupported_ ||
      nextStandaloneBarEdgeSupported != standaloneBarEdgeSupported_ ||
      nextConnectedFrameBarEdgeSupported != connectedFrameBarEdgeSupported_ ||
      nextConnectedFrameDockEdgeSupported != connectedFrameDockEdgeSupported_ ||
      nextDockVisibilityModeSupported != dockVisibilityModeSupported_;
  const bool frameOutputChanged = nextConnectedFrameOutput != connectedFrameOutput_;
  const bool frameOutputSupportChanged = nextConnectedFrameOutputSupported != connectedFrameOutputSupported_;
  const bool attachmentChanged = nextBarAttachmentMode != barAttachmentMode_;
  const bool attachmentSupportChanged = nextBarAttachmentModeSupported != barAttachmentModeSupported_;
  const auto typographyValueChanged = nextFontFamily != fontFamily_ || nextIconTheme != iconTheme_;
  const auto typographyChanged = typographyValueChanged || nextTypographySupported != sharedTypographySupported_;
  const auto lockLoginValueChanged = nextLockLoginSettings != lockLoginSettings_;
  const auto lockLoginChanged = lockLoginValueChanged || nextLockLoginSupported != lockLoginSettingsSupported_;
  const auto idleLockValueChanged = nextIdleLockSettings != idleLockSettings_;
  const auto idleLockChanged = idleLockValueChanged || nextIdleLockSupported != idleLockSettingsSupported_;
  const auto timeSecondsValueChanged = nextTimeShowSeconds != timeShowSeconds_;
  const auto timeValueChanged = nextTimeHourCycle != timeHourCycle_ ||
                                nextTimeLocale != timeLocale_ ||
                                nextTimeLeadingZero != timeLeadingZero_ ||
                                nextTimeShowPeriod != timeShowPeriod_;
  const auto timePreferencesChanged = !projectionEstablished_ || timeValueChanged ||
      nextTimePreferencesSupported != timePreferencesSupported_ || timeSecondsValueChanged ||
      nextTimeShowSecondsSupported != timeShowSecondsSupported_;
  const auto wallpaperValueChanged = nextWallpaperSettings != wallpaperSettings_;
  const auto colorsValueChanged = nextColorsSettings != colorsSettings_;
  const auto colorsChanged = colorsValueChanged || nextColorsSupported != colorsSupported_;
  const auto recentColorsChanged = nextRecentColors != recentColors_;
  const auto wallpaperChanged = wallpaperValueChanged ||
                               nextWallpaperSupported != wallpaperSupported_ ||
                               nextWallpaperRotationSupported != wallpaperRotationSupported_;
  const auto sharedBorderChanged =
      nextShellBorderEnabled != shellBorderEnabled_ ||
      nextShellBorderWidth != shellBorderWidth_ ||
      nextShellBorderRadius != shellBorderRadius_ ||
      nextSyncHyprlandWindowBorders != syncHyprlandWindowBorders_;
  const auto sharedSpacingChanged =
      nextShellInnerSpacing != shellInnerSpacing_ ||
      nextShellOuterSpacing != shellOuterSpacing_ ||
      nextSyncHyprlandWindowSpacing != syncHyprlandWindowSpacing_;
  const auto appearanceModeChanged = nextAppearanceMode != appearanceMode_;
  const bool themesChanged = nextApplicationThemesEnabled != applicationThemesEnabled_;
  const bool themesSupportChanged = nextApplicationThemesSupported != applicationThemesSupported_;
  const bool styleChanged = nextControlStyle != controlStyle_;
  const bool mapChoiceChanged = nextMapProvider != mapProvider_;
  const bool styleSupportChanged = nextControlStyleSupported != controlStyleSupported_;
  const bool mapSupportChanged = nextMapProviderSupported != mapProviderSupported_;
  const auto appearanceAutomationChanged =
      nextAppearanceAutomationSource != appearanceAutomationSource_ ||
      nextAppearanceScheduleMode != appearanceScheduleMode_ ||
      nextAppearanceDarkStartMinute != appearanceDarkStartMinute_ ||
      nextAppearanceLightStartMinute != appearanceLightStartMinute_ ||
      nextAppearanceLocationSource != appearanceLocationSource_ ||
      nextAppearanceHasLocation != appearanceHasLocation_ ||
      nextAppearanceLatitude != appearanceLatitude_ ||
      nextAppearanceLongitude != appearanceLongitude_;
  const auto effectiveModeChanged = nextEffectiveAppearanceMode != effectiveAppearanceMode_;
  const auto appearanceRuntimeChanged =
      nextScheduledAppearanceMode != scheduledAppearanceMode_ ||
      nextAppearanceNextTransition != appearanceNextTransition_ ||
      nextAppearanceSunrise != appearanceSunrise_ ||
      nextAppearanceSunset != appearanceSunset_ ||
      nextAppearanceAutomationStatus != appearanceAutomationStatus_;
  const bool routineSupportChanged =
      nextRoutineSupported != nightLightRoutineSupported_;
  const auto nightLightChanged =
      (!routineSupportChanged &&
       (nextNightLightBrightness != nightLightBrightness_ ||
        nextNightLightTwilight != nightLightTwilight_)) ||
      nextNightLightEnabled != nightLightEnabled_ ||
      nextNightLightAutomatic != nightLightAutomatic_ ||
      nextNightLightScheduleMode != nightLightScheduleMode_ ||
      nextNightLightDarkStartMinute != nightLightDarkStartMinute_ ||
      nextNightLightLightStartMinute != nightLightLightStartMinute_ ||
      nextNightLightLocationSource != nightLightLocationSource_ ||
      nextNightLightHasLocation != nightLightHasLocation_ ||
      nextNightLightLatitude != nightLightLatitude_ ||
      nextNightLightLongitude != nightLightLongitude_ ||
      nextNightLightTemperature != nightLightTemperature_ ||
      nextNightLightDayTemperature != nightLightDayTemperature_ ||
      nextNightLightGradual != nightLightGradual_;
  const auto launcherFavoritesChanged =
      nextLauncherFavoriteDesktopIds != launcherFavoriteDesktopIds_;
  const auto searchExperienceChanged =
      nextSearchDefaultSurfaceMode != searchDefaultSurfaceMode_ ||
      nextSearchApplicationResultsEnabled != searchApplicationResultsEnabled_ ||
      nextSearchWebResultsEnabled != searchWebResultsEnabled_ ||
      nextSearchWebEngine != searchWebEngine_;
  const auto searchFilesystemChanged =
      nextSearchFilesystemEnabled != searchFilesystemEnabled_ ||
      nextSearchFilesystemRoots != searchFilesystemRoots_ ||
      nextSearchFilesystemIncludeHidden != searchFilesystemIncludeHidden_ ||
      nextSearchFilesystemFollowSymlinks != searchFilesystemFollowSymlinks_ ||
      nextSearchFilesystemIncludeNestedMounts !=
          searchFilesystemIncludeNestedMounts_ ||
      nextSearchFilesystemAllowRemoteFilesystems !=
          searchFilesystemAllowRemoteFilesystems_ ||
      nextSearchFilesystemSearchTextAndMarkupContents !=
          searchFilesystemSearchTextAndMarkupContents_ ||
      nextSearchFilesystemSearchSourceCodeContents !=
          searchFilesystemSearchSourceCodeContents_ ||
      nextSearchFilesystemSearchDocumentContents !=
          searchFilesystemSearchDocumentContents_ ||
      nextSearchFilesystemSearchDocumentProperties !=
          searchFilesystemSearchDocumentProperties_ ||
      nextSearchFilesystemSearchMediaMetadata !=
          searchFilesystemSearchMediaMetadata_ ||
      nextSearchFilesystemSearchEmbeddedGpsLocation !=
          searchFilesystemSearchEmbeddedGpsLocation_ ||
      nextSearchFilesystemSearchUserExtendedAttributes !=
          searchFilesystemSearchUserExtendedAttributes_ ||
      nextSearchFilesystemMaximumExtractedInputSizeMiB !=
          searchFilesystemMaximumExtractedInputSizeMiB_ ||
      nextSearchFilesystemShowMatchedExcerpts !=
          searchFilesystemShowMatchedExcerpts_;
  const auto nightLightRuntimeChanged =
      nextHyprsunsetAvailable != hyprsunsetAvailable_ ||
      nextNightLightRuntimeState != nightLightRuntimeState_ ||
      nextNightLightCurrentTemperature != nightLightCurrentTemperature_ ||
      nextNightLightCurrentBrightness != nightLightCurrentBrightness_ ||
      nextNightLightOverride != nightLightOverride_ ||
      nextNightLightNextTransition != nightLightNextTransition_ ||
      nextNightLightSunrise != nightLightSunrise_ ||
      nextNightLightSunset != nightLightSunset_ ||
      nextNightLightStatus != nightLightStatus_;
  const auto revisionChanged = nextRevision != revision_;
  const auto recoveryStateChanged = nextRecoveryState != recoveryState_;

  if (projectionEstablished_ && revision != properties.cend() &&
      (nextRevision < revision_ ||
       (nextRevision == revision_ &&
        (barHeightChanged || sharedBorderChanged || sharedSpacingChanged ||
         (dockSupported_ && nextDockSupported && dockChanged) ||
         (notificationHistorySupported_ && nextNotificationHistorySupported && notificationHistoryChanged) ||
         (batteryWarningsSupported_ && nextBatteryWarningsSupported && batteryWarningsChanged) ||
         (preferredBluetoothAdapterSupported_ && nextAdapterSupported && adapterChanged) ||
         (lockNotificationPrivacySupported_ && nextLockNotificationPrivacySupported && lockPrivacyChanged) ||
         (connectedFrameSupported_ && nextConnectedFrameSupported && connectedFrameChanged) ||
         (dockIconSizeSupported_ && nextDockIconSizeSupported && iconSizeChanged) ||
         (dockItemSpacingSupported_ && nextDockItemSpacingSupported && itemSpacingChanged) ||
         (trayPreferencesSupported_ && nextTraySupported && trayChanged) ||
         (frameRailThicknessSupported_ && nextFrameRailThicknessSupported && thicknessChanged) ||
         (frameInnerRadiusSupported_ && nextFrameInnerRadiusSupported && radiusChanged) ||
         (dockPinSupported_ && nextDockPinSupported && dockPinChanged) ||
         (dockPinsSupported_ && nextDockPinsSupported && dockPinsChanged) ||
         (standaloneBarOutputSupported_ && nextStandaloneBarOutputSupported && barOutputChanged) ||
         (standaloneDockOutputSupported_ && nextStandaloneDockOutputSupported && dockOutputChanged) ||
         (standaloneDockEdgeSupported_ && nextStandaloneDockEdgeSupported && dockEdgeChanged) ||
         (standaloneBarAutoHideSupported_ && nextStandaloneBarAutoHideSupported && standaloneBarModeChanged) ||
         (standaloneBarEdgeSupported_ && nextStandaloneBarEdgeSupported && standaloneBarEdgeChanged) ||
         (connectedFrameBarEdgeSupported_ && nextConnectedFrameBarEdgeSupported && connectedFrameBarEdgeChanged) ||
         (connectedFrameDockEdgeSupported_ && nextConnectedFrameDockEdgeSupported && connectedFrameDockEdgeChanged) ||
         (dockVisibilityModeSupported_ && nextDockVisibilityModeSupported && dockVisibilityModeChanged) ||
         (connectedFrameOutputSupported_ && nextConnectedFrameOutputSupported && frameOutputChanged) ||
         (barAttachmentModeSupported_ && nextBarAttachmentModeSupported && attachmentChanged) ||
         appearanceModeChanged || appearanceAutomationChanged ||
         (applicationThemesSupported_ && nextApplicationThemesSupported && themesChanged) ||
         (controlStyleSupported_ && nextControlStyleSupported && styleChanged) ||
         (mapProviderSupported_ && nextMapProviderSupported && mapChoiceChanged) ||
         nightLightChanged || launcherFavoritesChanged ||
         searchExperienceChanged || searchFilesystemChanged ||
         (timePreferencesSupported_ && nextTimePreferencesSupported && timeValueChanged) ||
         (timeShowSecondsSupported_ && nextTimeShowSecondsSupported && timeSecondsValueChanged) ||
         (sharedTypographySupported_ && nextTypographySupported && typographyValueChanged) ||
         (lockLoginSettingsSupported_ && nextLockLoginSupported && lockLoginValueChanged) ||
         (idleLockSettingsSupported_ && nextIdleLockSupported && idleLockValueChanged) ||
         (wallpaperSupported_ && wallpaperValueChanged) ||
         (colorsSupported_ && (colorsValueChanged || recentColorsChanged)))))) {
    return false;
  }

  barHeight_ = nextBarHeight;
  dockEnabled_ = nextDockEnabled;
  dockSupported_ = nextDockSupported;
  notificationHistoryEnabled_ = nextNotificationHistoryEnabled;
  notificationHistorySupported_ = nextNotificationHistorySupported;
  batteryWarningsEnabled_ = nextBatteryWarningsEnabled;
  preferredBluetoothAdapter_ = nextAdapter;
  preferredBluetoothAdapterSupported_ = nextAdapterSupported;
  batteryWarningsSupported_ = nextBatteryWarningsSupported;
  hideLockScreenNotifications_ = nextHideLockScreenNotifications;
  lockNotificationPrivacySupported_ = nextLockNotificationPrivacySupported;
  connectedFrameEnabled_ = nextConnectedFrameEnabled;
  connectedFrameSupported_ = nextConnectedFrameSupported;
  dockIconSize_ = nextDockIconSize;
  dockIconSizeSupported_ = nextDockIconSizeSupported;
  dockItemSpacing_ = nextDockItemSpacing;
  dockItemSpacingSupported_ = nextDockItemSpacingSupported;
  trayPreferences_ = nextTrayPreferences;
  trayPreferencesSupported_ = nextTraySupported;
  frameRailThickness_ = nextFrameRailThickness;
  frameRailThicknessSupported_ = nextFrameRailThicknessSupported;
  frameInnerRadius_ = nextFrameInnerRadius;
  frameInnerRadiusSupported_ = nextFrameInnerRadiusSupported;
  dockPinnedDesktopIds_ = nextDockPins;
  dockPinsSupported_ = nextDockPinsSupported;
  dockPinDropSupported_ = nextDockPinDropSupported;
  advertisedDockPinLimit_ = nextDockPinLimit;
  dockPinSupported_ = nextDockPinSupported;
  standaloneBarOutput_ = nextStandaloneBarOutput;
  standaloneBarOutputSupported_ = nextStandaloneBarOutputSupported;
  standaloneDockOutput_ = nextStandaloneDockOutput;
  standaloneDockOutputSupported_ = nextStandaloneDockOutputSupported;
  standaloneDockEdge_ = nextStandaloneDockEdge;
  standaloneDockEdgeSupported_ = nextStandaloneDockEdgeSupported;
  standaloneBarVisibilityMode_ = nextStandaloneBarVisibilityMode;
  standaloneBarVisibilityModeSupported_ = nextStandaloneBarVisibilityModeSupported;
  standaloneBarAutoHideSupported_ = nextStandaloneBarAutoHideSupported;
  standaloneBarEdge_ = nextStandaloneBarEdge;
  standaloneBarEdgeSupported_ = nextStandaloneBarEdgeSupported;
  connectedFrameBarEdge_ = nextConnectedFrameBarEdge;
  connectedFrameBarEdgeSupported_ = nextConnectedFrameBarEdgeSupported;
  connectedFrameDockEdge_ = nextConnectedFrameDockEdge;
  connectedFrameDockEdgeSupported_ = nextConnectedFrameDockEdgeSupported;
  dockVisibilityMode_ = nextDockVisibilityMode;
  dockVisibilityModeSupported_ = nextDockVisibilityModeSupported;
  connectedFrameOutput_ = nextConnectedFrameOutput;
  connectedFrameOutputSupported_ = nextConnectedFrameOutputSupported;
  barAttachmentMode_ = nextBarAttachmentMode;
  barAttachmentModeSupported_ = nextBarAttachmentModeSupported;
  fontFamily_ = nextFontFamily;
  iconTheme_ = nextIconTheme;
  sharedTypographySupported_ = nextTypographySupported;
  lockLoginSettings_ = nextLockLoginSettings;
  lockLoginSettingsSupported_ = nextLockLoginSupported;
  idleLockSettings_ = nextIdleLockSettings;
  idleLockSettingsSupported_ = nextIdleLockSupported;
  timeShowSeconds_ = nextTimeShowSeconds;
  timeShowSecondsSupported_ = nextTimeShowSecondsSupported;
  timeHourCycle_ = nextTimeHourCycle;
  timeLocale_ = nextTimeLocale;
  timeLeadingZero_ = nextTimeLeadingZero;
  timeShowPeriod_ = nextTimeShowPeriod;
  timePreferencesSupported_ = nextTimePreferencesSupported;
  colorsSettings_ = nextColorsSettings;
  colorsSupported_ = nextColorsSupported;
  recentColors_ = nextRecentColors;
  wallpaperSettings_ = nextWallpaperSettings;
  wallpaperSupported_ = nextWallpaperSupported;
  wallpaperRotationSupported_ = nextWallpaperRotationSupported;
  shellBorderEnabled_ = nextShellBorderEnabled;
  shellBorderWidth_ = nextShellBorderWidth;
  shellBorderRadius_ = nextShellBorderRadius;
  syncHyprlandWindowBorders_ = nextSyncHyprlandWindowBorders;
  shellInnerSpacing_ = nextShellInnerSpacing;
  shellOuterSpacing_ = nextShellOuterSpacing;
  syncHyprlandWindowSpacing_ = nextSyncHyprlandWindowSpacing;
  appearanceMode_ = nextAppearanceMode;
  applicationThemesEnabled_ = nextApplicationThemesEnabled;
  applicationThemesSupported_ = nextApplicationThemesSupported;
  controlStyle_ = nextControlStyle;
  mapProvider_ = nextMapProvider;
  controlStyleSupported_ = nextControlStyleSupported;
  mapProviderSupported_ = nextMapProviderSupported;
  effectiveAppearanceMode_ = nextEffectiveAppearanceMode;
  appearanceAutomationSource_ = nextAppearanceAutomationSource;
  appearanceScheduleMode_ = nextAppearanceScheduleMode;
  appearanceDarkStartMinute_ = nextAppearanceDarkStartMinute;
  appearanceLightStartMinute_ = nextAppearanceLightStartMinute;
  appearanceLocationSource_ = nextAppearanceLocationSource;
  appearanceHasLocation_ = nextAppearanceHasLocation;
  appearanceLatitude_ = nextAppearanceLatitude;
  appearanceLongitude_ = nextAppearanceLongitude;
  scheduledAppearanceMode_ = nextScheduledAppearanceMode;
  appearanceNextTransition_ = nextAppearanceNextTransition;
  appearanceSunrise_ = nextAppearanceSunrise;
  appearanceSunset_ = nextAppearanceSunset;
  appearanceAutomationStatus_ = nextAppearanceAutomationStatus;
  nightLightEnabled_ = nextNightLightEnabled;
  nightLightAutomatic_ = nextNightLightAutomatic;
  nightLightScheduleMode_ = nextNightLightScheduleMode;
  nightLightDarkStartMinute_ = nextNightLightDarkStartMinute;
  nightLightLightStartMinute_ = nextNightLightLightStartMinute;
  nightLightLocationSource_ = nextNightLightLocationSource;
  nightLightHasLocation_ = nextNightLightHasLocation;
  nightLightLatitude_ = nextNightLightLatitude;
  nightLightLongitude_ = nextNightLightLongitude;
  nightLightTemperature_ = nextNightLightTemperature;
  nightLightDayTemperature_ = nextNightLightDayTemperature;
  nightLightGradual_ = nextNightLightGradual;
  nightLightRoutineSupported_ = nextRoutineSupported;
  nightLightBrightness_ = nextNightLightBrightness;
  nightLightTwilight_ = nextNightLightTwilight;
  launcherFavoriteDesktopIds_ = nextLauncherFavoriteDesktopIds;
  searchDefaultSurfaceMode_ = nextSearchDefaultSurfaceMode;
  searchApplicationResultsEnabled_ = nextSearchApplicationResultsEnabled;
  searchWebResultsEnabled_ = nextSearchWebResultsEnabled;
  searchWebEngine_ = nextSearchWebEngine;
  searchFilesystemEnabled_ = nextSearchFilesystemEnabled;
  searchFilesystemRoots_ = nextSearchFilesystemRoots;
  searchFilesystemIncludeHidden_ = nextSearchFilesystemIncludeHidden;
  searchFilesystemFollowSymlinks_ = nextSearchFilesystemFollowSymlinks;
  searchFilesystemIncludeNestedMounts_ =
      nextSearchFilesystemIncludeNestedMounts;
  searchFilesystemAllowRemoteFilesystems_ =
      nextSearchFilesystemAllowRemoteFilesystems;
  searchFilesystemSearchTextAndMarkupContents_ =
      nextSearchFilesystemSearchTextAndMarkupContents;
  searchFilesystemSearchSourceCodeContents_ =
      nextSearchFilesystemSearchSourceCodeContents;
  searchFilesystemSearchDocumentContents_ =
      nextSearchFilesystemSearchDocumentContents;
  searchFilesystemSearchDocumentProperties_ =
      nextSearchFilesystemSearchDocumentProperties;
  searchFilesystemSearchMediaMetadata_ =
      nextSearchFilesystemSearchMediaMetadata;
  searchFilesystemSearchEmbeddedGpsLocation_ =
      nextSearchFilesystemSearchEmbeddedGpsLocation;
  searchFilesystemSearchUserExtendedAttributes_ =
      nextSearchFilesystemSearchUserExtendedAttributes;
  searchFilesystemMaximumExtractedInputSizeMiB_ =
      nextSearchFilesystemMaximumExtractedInputSizeMiB;
  searchFilesystemShowMatchedExcerpts_ =
      nextSearchFilesystemShowMatchedExcerpts;
  hyprsunsetAvailable_ = nextHyprsunsetAvailable;
  nightLightRuntimeState_ = nextNightLightRuntimeState;
  nightLightCurrentTemperature_ = nextNightLightCurrentTemperature;
  nightLightCurrentBrightness_ = nextNightLightCurrentBrightness;
  nightLightOverride_ = nextNightLightOverride;
  nightLightNextTransition_ = nextNightLightNextTransition;
  nightLightSunrise_ = nextNightLightSunrise;
  nightLightSunset_ = nextNightLightSunset;
  nightLightStatus_ = nextNightLightStatus;
  revision_ = nextRevision;
  recoveryState_ = nextRecoveryState;
  projectionEstablished_ = true;

  if (dockChanged) emit dockEnabledChanged();
  if (dockSupportDidChange && available_) emit dockSupportChanged();
  if (notificationHistoryChanged) emit notificationHistoryEnabledChanged();
  if (notificationHistorySupportDidChange && available_) emit notificationHistorySupportChanged();
  if (batteryWarningsChanged) emit batteryWarningsEnabledChanged();
  if (adapterChanged) emit preferredBluetoothAdapterChanged();
  if (adapterSupportChanged && available_) emit preferredBluetoothAdapterSupportChanged();
  if (batteryWarningsSupportDidChange && available_) emit batteryWarningsSupportChanged();
  if ((lockPrivacyChanged || lockPrivacySupportChanged) && available_) emit lockNotificationPrivacyChanged();
  if (connectedFrameChanged) emit connectedFrameEnabledChanged();
  if (connectedFrameSupportDidChange && available_) emit connectedFrameSupportChanged();
  if (iconSizeChanged) emit dockIconSizeChanged();
  if (iconSizeSupportChanged && available_) emit dockIconSizeSupportedChanged();
  if (itemSpacingChanged) emit dockItemSpacingChanged();
  if (itemSpacingSupportChanged && available_) emit dockItemSpacingSupportedChanged();
  if (trayChanged) emit trayPreferencesChanged();
  if (traySupportChanged && available_) emit trayPreferencesSupportedChanged();
  if (thicknessChanged) emit frameRailThicknessChanged();
  if (thicknessSupportChanged && available_) emit frameRailThicknessSupportChanged();
  if (radiusChanged) emit frameInnerRadiusChanged();
  if (radiusSupportChanged && available_) emit frameInnerRadiusSupportChanged();
  if (dockPinsChanged) emit dockPinnedDesktopIdsChanged();
  if (dockPinsSupportUpdated && available_) emit dockPinsSupportChanged();
  if (dockPinChanged) emit dockPinnedDesktopIdChanged();
  if (dockPinSupportUpdated && available_) emit dockPinSupportChanged();
  if (available_ && (dockDropSupportChanged || dockLimitChanged || dockPinSupportUpdated || dockPinsSupportUpdated))
    emit dockPinCapabilitiesChanged();
  if (barOutputChanged) emit standaloneBarOutputChanged();
  if (barOutputSupportChanged && available_) emit standaloneBarOutputSupportChanged();
  if (dockOutputChanged) emit standaloneDockOutputChanged();
  if (dockOutputSupportChanged && available_) emit standaloneDockOutputSupportChanged();
  if (dockEdgeChanged) emit standaloneDockEdgeChanged();
  if (dockEdgeSupportChanged && available_) emit standaloneDockEdgeSupportChanged();
  if (standaloneBarModeChanged || standaloneBarEdgeChanged || connectedFrameBarEdgeChanged || connectedFrameDockEdgeChanged ||
      dockVisibilityModeChanged || (panelSupportChanged && available_))
    emit panelPreferencesChanged();
  if (frameOutputChanged) emit connectedFrameOutputChanged();
  if (frameOutputSupportChanged && available_) emit connectedFrameOutputSupportChanged();
  if (attachmentChanged) emit barAttachmentModeChanged();
  if (attachmentSupportChanged && available_) emit barAttachmentModeSupportChanged();
  if (barHeightChanged) {
    emit this->barHeightChanged();
  }
  if (wallpaperChanged) {
    emit wallpaperSettingsChanged();
  }
  if (colorsChanged)
    emit colorsSettingsChanged();
  if (recentColorsChanged)
    emit this->recentColorsChanged();
  if (sharedBorderChanged) {
    emit this->sharedBorderChanged();
  }
  if (sharedSpacingChanged) {
    emit this->sharedSpacingChanged();
  }
  if (appearanceModeChanged) {
    emit this->appearanceModeChanged();
  }
  if (themesChanged) emit applicationThemesEnabledChanged();
  if (themesSupportChanged && available_) emit applicationThemesSupportedChanged();
  if (styleChanged) emit controlStyleChanged();
  if (mapChoiceChanged) emit mapProviderChanged();
  if (styleSupportChanged && available_) emit controlStyleSupportedChanged();
  if (mapSupportChanged && available_) emit mapProviderSupportedChanged();
  if (appearanceAutomationChanged) {
    emit this->appearanceAutomationChanged();
  }
  if (appearanceRuntimeChanged) {
    emit this->appearanceRuntimeChanged();
  }
  if (effectiveModeChanged) emit effectiveAppearanceModeChanged();
  if (timePreferencesChanged) emit this->timePreferencesChanged();
  if (typographyChanged) emit sharedTypographyChanged();
  if (lockLoginChanged) emit lockLoginSettingsChanged();
  if (idleLockChanged) emit idleLockSettingsChanged();
  if (routineSupportChanged)
    emit nightLightRoutineSupportedChanged();
  if (nightLightChanged || routineSupportChanged) {
    emit this->nightLightChanged();
  }
  if (launcherFavoritesChanged) {
    emit this->launcherFavoritesChanged();
  }
  if (searchExperienceChanged) {
    emit this->searchExperienceChanged();
  }
  if (searchFilesystemChanged) {
    emit this->searchFilesystemChanged();
  }
  if (nightLightRuntimeChanged) {
    emit this->nightLightRuntimeChanged();
  }
  if (revisionChanged) {
    emit this->revisionChanged();
  }
  if (recoveryStateChanged) {
    emit this->recoveryStateChanged();
  }

  return true;
}

void ConfigClient::beginMutation(const QDBusPendingCall &call,
                                 const QString &operation) {
  clearError();

  const auto wasBusy = busy();
  ++pendingOperations_;
  if (!wasBusy) {
    emit busyChanged();
  }

  auto *watcher = new QDBusPendingCallWatcher(call, this);
  const auto ownerGeneration = ownerGeneration_;
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, operation, ownerGeneration] {
            const QDBusPendingReply<qulonglong> reply = *watcher;
            watcher->deleteLater();

            const auto wallpaperMutation = operation == QStringLiteral("wallpaper");
            const auto colorsMutation = operation == QStringLiteral("colors");
            const auto recentMutation = operation == QStringLiteral("recent-colors");
            const auto timeMutation = operation == QStringLiteral("time-preferences");
            const auto typographyMutation = operation == QStringLiteral("shared-typography");
            const auto lockLoginMutation = operation == QStringLiteral("lock-login");
            const auto idleLockMutation = operation == QStringLiteral("idle-lock");
            const auto dockPinMutation = operation == QStringLiteral("dock-pin");
            const auto outputMutation = operation == QStringLiteral("standalone-bar-output");
            const auto barVisibilityMutation = operation == QStringLiteral("standalone-bar-visibility-mode") ||
                                               operation == QStringLiteral("standalone-bar-auto-hide");
            const auto attachmentMutation = operation == QStringLiteral("bar-attachment-mode");
            const auto dockMutation = operation == QStringLiteral("dock-enabled");
            const auto connectedFrameMutation = operation == QStringLiteral("connected-frame-enabled");
            const auto thicknessMutation = operation == QStringLiteral("frame-rail-thickness");
            const auto radiusMutation = operation == QStringLiteral("frame-inner-radius");
            const auto mapMutation = operation == QStringLiteral("map-provider");
            const auto themesMutation = operation == QStringLiteral("application-themes");
            const auto ownerChanged = (themesMutation || mapMutation || operation == QStringLiteral("control-style") ||
                                       operation == QStringLiteral("night-light") ||
                                       operation == trayOperation ||
                                       radiusMutation || thicknessMutation || connectedFrameMutation ||
                                       dockMutation || dockPinMutation || attachmentMutation || outputMutation || barVisibilityMutation ||
                                       wallpaperMutation ||
                                       colorsMutation || recentMutation || timeMutation ||
                                       typographyMutation || lockLoginMutation || idleLockMutation) &&
                                      ownerGeneration != ownerGeneration_;
            if (ownerChanged) {
              setError(QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"),
                       QStringLiteral("Configuration service changed during saving; "
                                      "check the saved settings before retrying"),
                       operation);
              refresh();
            } else if (reply.isError()) {
              const auto error = reply.error();
              setError(error.name(), error.message(), operation);
              if (error.type() == QDBusError::ServiceUnknown) {
                setAvailable(false);
              }
              if (themesMutation || mapMutation || timeMutation || operation == trayOperation)
                refresh();
            } else if (!available_) {
              refresh();
            }

            --pendingOperations_;
            if (!busy()) {
              emit busyChanged();
            }
            if (themesMutation)
              emit applicationThemesSaveFinished(!ownerChanged && !reply.isError());
            if (mapMutation)
              emit mapProviderSaveFinished(!ownerChanged && !reply.isError());
            if (wallpaperMutation) {
              emit wallpaperMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError()
                      ? QString::number(reply.value()) : revisionToken());
            }
            if (colorsMutation)
              emit colorsMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError()
                      ? QString::number(reply.value()) : revisionToken());
            if (recentMutation)
              emit recentColorMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError()
                      ? QString::number(reply.value()) : revisionToken());
            if (typographyMutation)
              emit sharedTypographyMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError() ? QString::number(reply.value()) : revisionToken());
            if (lockLoginMutation)
              emit lockLoginMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError() ? QString::number(reply.value()) : revisionToken());
            if (idleLockMutation)
              emit idleLockMutationFinished(!ownerChanged && !reply.isError(),
                  !ownerChanged && !reply.isError() ? QString::number(reply.value()) : revisionToken());
          });
}

void ConfigClient::setAvailable(bool available) {
  if (!available && wallpaperRotationSupported_) {
    wallpaperRotationSupported_ = false;
    emit wallpaperSettingsChanged();
  }
  if (!available && !effectiveAppearanceMode_.isEmpty()) {
    effectiveAppearanceMode_.clear();
    emit effectiveAppearanceModeChanged();
  }
  if (available == available_) {
    return;
  }

  available_ = available;
  emit availableChanged();
  if (timePreferencesSupported_ || timeShowSecondsSupported_)
    emit timePreferencesChanged();
  if (sharedTypographySupported_) emit sharedTypographyChanged();
  if (applicationThemesSupported_) emit applicationThemesSupportedChanged();
  if (controlStyleSupported_) emit controlStyleSupportedChanged();
  if (mapProviderSupported_) emit mapProviderSupportedChanged();
  if (lockLoginSettingsSupported_) emit lockLoginSettingsChanged();
  if (idleLockSettingsSupported_) emit idleLockSettingsChanged();
  if (dockSupported_) emit dockSupportChanged();
  if (notificationHistorySupported_) emit notificationHistorySupportChanged();
  if (batteryWarningsSupported_) emit batteryWarningsSupportChanged();
  if (nightLightRoutineSupported_) emit nightLightRoutineSupportedChanged();
  if (preferredBluetoothAdapterSupported_) emit preferredBluetoothAdapterSupportChanged();
  if (lockNotificationPrivacySupported_) emit lockNotificationPrivacyChanged();
  if (connectedFrameSupported_) emit connectedFrameSupportChanged();
  if (dockIconSizeSupported_) emit dockIconSizeSupportedChanged();
  if (dockItemSpacingSupported_) emit dockItemSpacingSupportedChanged();
  if (trayPreferencesSupported_) emit trayPreferencesSupportedChanged();
  if (frameRailThicknessSupported_) emit frameRailThicknessSupportChanged();
  if (frameInnerRadiusSupported_) emit frameInnerRadiusSupportChanged();
  if (dockPinSupported_) emit dockPinSupportChanged();
  if (dockPinsSupported_) emit dockPinsSupportChanged();
  if (dockPinSupported_ || dockPinsSupported_) emit dockPinCapabilitiesChanged();
  if (standaloneBarOutputSupported_) emit standaloneBarOutputSupportChanged();
  if (standaloneDockOutputSupported_) emit standaloneDockOutputSupportChanged();
  if (standaloneDockEdgeSupported_) emit standaloneDockEdgeSupportChanged();
  if (standaloneBarAutoHideSupported_ || standaloneBarEdgeSupported_ || connectedFrameBarEdgeSupported_ || connectedFrameDockEdgeSupported_ || dockVisibilityModeSupported_)
    emit panelPreferencesChanged();
  if (connectedFrameOutputSupported_) emit connectedFrameOutputSupportChanged();
  if (barAttachmentModeSupported_) emit barAttachmentModeSupportChanged();

  if (available_) {
    clearError();
  }
}

void ConfigClient::setError(const QString &name, const QString &message,
                            const QString &operation) {
  if (name != lastErrorName_ || operation != lastErrorOperation_ ||
      message != lastErrorMessage_) {
    lastErrorName_ = name;
    lastErrorOperation_ = operation;
    lastErrorMessage_ = message;
    emit lastErrorChanged();
  }

  emit operationFailed(name, message);
}

} // namespace HyprShelld
