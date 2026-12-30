#include "config_service.h"
#include "config/bluetooth_adapter.h"
#include "config/time_preferences.h"
#include "lock_login/presentation.h"

#include "appearance_schedule.h"
#include "automatic_time_zone.h"
#include "config/appearance_mode.h"
#include "config/config_values.h"
#include "config/dock_pin.h"
#include "config/launcher_favorites.h"
#include "config/search_settings.h"
#include "geoclue_client.h"
#include "hour_cycle_publisher.h"
#include "hyprtoolkit_sync.h"
#include "hyprsunset_controller.h"
#include "desktop_appearance_observer.h"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDateTime>
#include <QDebug>
#include <QMetaObject>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace HyprShelld {
namespace {

const QString configInterface = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString invalidBarHeightError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidBarHeight");
const QString invalidSharedBorderError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedBorder");
const QString invalidSharedSpacingError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedSpacing");
const QString invalidAppearanceModeError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidAppearanceMode");
const QString invalidAppearanceAutomationError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidAppearanceAutomation");
const QString invalidNightLightError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidNightLightSettings");
const QString invalidLauncherFavoritesError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidLauncherFavorites");
const QString invalidSearchExperienceError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchExperience");
const QString invalidSearchFilesystemError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem");
const QString invalidWallpaperError =
    QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper");
const QString revisionConflictError =
    QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict");
const QString persistenceError =
    QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed");

QString recoveryStateName(ConfigRecoveryState state) {
  switch (state) {
  case ConfigRecoveryState::Normal:
    return QStringLiteral("normal");
  case ConfigRecoveryState::Recovered:
    return QStringLiteral("recovered");
  case ConfigRecoveryState::Defaulted:
    return QStringLiteral("defaulted");
  }

  Q_UNREACHABLE_RETURN(QString());
}

QString dateTimeText(const QDateTime &dateTime) {
  return dateTime.isValid() ? dateTime.toString(Qt::ISODateWithMs) : QString();
}

QString hyprsunsetStateName(const HyprsunsetController::State state) {
  using State = HyprsunsetController::State;
  switch (state) {
  case State::Disabled:
    return QStringLiteral("disabled");
  case State::Probing:
    return QStringLiteral("probing");
  case State::ExternalDaemon:
    return QStringLiteral("external-daemon");
  case State::Starting:
    return QStringLiteral("starting");
  case State::Applying:
    return QStringLiteral("applying");
  case State::Ready:
    return QStringLiteral("ready");
  case State::RetryWaiting:
    return QStringLiteral("retry-waiting");
  case State::Stopping:
    return QStringLiteral("stopping");
  case State::Failed:
    return QStringLiteral("failed");
  }
  Q_UNREACHABLE_RETURN(QStringLiteral("failed"));
}

} // namespace

ConfigService::ConfigService(ConfigStore store, const ConfigLoadResult &loaded,
                             QDBusConnection connection, QObject *parent)
    : QObject(parent), store_(std::move(store)), state_(loaded.state),
      recoveryState_(recoveryStateName(loaded.recoveryState)),
      connection_(std::move(connection)),
      legacyWorkspaceSettings_(loaded.legacyWorkspaceSettings),
      legacyWorkspaceRetirementPending_(
          loaded.legacyWorkspaceRetirementPending) {
  qDBusRegisterMetaType<SearchFilesystemRoot>();
  qDBusRegisterMetaType<SearchFilesystemRoots>();
  hourPublisher_ = new HourCyclePublisher(this);
  connect(hourPublisher_, &HourCyclePublisher::changed, this, &ConfigService::TimeFormatSharingStatusChanged);
  legacyWorkspaceRetirementTimer_.setSingleShot(true);
  legacyWorkspaceRetirementTimer_.setInterval(1000);
  connect(&legacyWorkspaceRetirementTimer_, &QTimer::timeout, this,
          &ConfigService::attemptLegacyWorkspaceRetirement);
  connect(&automationTimer_, &WallClockTimer::timeout, this,
          &ConfigService::reconcileRuntime);
  reconcileRuntime();
}

bool ConfigService::dockEnabled() const { return state_.dockEnabled; }
bool ConfigService::notificationHistoryEnabled() const { return state_.notificationHistoryEnabled; }
bool ConfigService::batteryWarningsEnabled() const { return state_.batteryWarningsEnabled; }
QString ConfigService::preferredBluetoothAdapter() const { return state_.preferredBluetoothAdapter; }
bool ConfigService::hideLockScreenNotifications() const { return state_.hideLockScreenNotifications; }
bool ConfigService::connectedFrameEnabled() const { return state_.connectedFrameEnabled; }
uint ConfigService::dockIconSize() const { return state_.dockIconSize; }
uint ConfigService::dockItemSpacing() const { return state_.dockItemSpacing; }
uint ConfigService::trayVisibleLimit() const { return state_.tray.visibleLimit; }
uint ConfigService::trayIconSpacing() const { return state_.tray.iconSpacing; }
QString ConfigService::trayExpansion() const { return state_.tray.expansion; }
QString ConfigService::trayTint() const { return state_.tray.tint; }
uint ConfigService::trayTintStrength() const { return state_.tray.tintStrength; }
QStringList ConfigService::trayOrder() const { return state_.tray.order; }
QStringList ConfigService::trayHidden() const { return state_.tray.hidden; }
uint ConfigService::frameRailThickness() const { return state_.frameRailThickness; }
uint ConfigService::frameInnerRadius() const { return state_.frameInnerRadius; }

uint ConfigService::barHeight() const { return state_.barHeight; }
uint ConfigService::maximumDockPins() const { return DockPin::maximumPins; }
QStringList ConfigService::dockPins() const { return state_.dockPinnedDesktopIds; }
QStringList ConfigService::dockPinnedDesktopIds() const { return state_.dockPinnedDesktopIds.mid(0, 2); }
QString ConfigService::dockPinnedDesktopId() const { return state_.dockPinnedDesktopIds.value(0); }
QString ConfigService::standaloneBarOutput() const { return state_.standaloneBarOutput; }
bool ConfigService::standaloneBarAutoHide() const { return state_.standaloneBarVisibilityMode != ConfigValues::defaultPanelVisibilityMode; }
QString ConfigService::standaloneBarVisibilityMode() const { return state_.standaloneBarVisibilityMode; }
QString ConfigService::standaloneDockOutput() const { return state_.standaloneDockOutput; }
QString ConfigService::standaloneDockEdge() const { return state_.standaloneDockEdge; }
QString ConfigService::standaloneBarEdge() const { return state_.standaloneBarEdge; }
QString ConfigService::connectedFrameBarEdge() const { return state_.connectedFrameBarEdge; }
QString ConfigService::connectedFrameDockEdge() const { return state_.connectedFrameDockEdge; }
QString ConfigService::dockVisibilityMode() const { return state_.dockVisibilityMode; }
QString ConfigService::connectedFrameOutput() const { return state_.connectedFrameOutput; }
QString ConfigService::barAttachmentMode() const { return state_.barAttachmentMode; }

bool ConfigService::shellBorderEnabled() const {
  return state_.shellBorderEnabled;
}

uint ConfigService::shellBorderWidth() const { return state_.shellBorderWidth; }

uint ConfigService::shellBorderRadius() const {
  return state_.shellBorderRadius;
}

bool ConfigService::syncHyprlandWindowBorders() const {
  return state_.syncHyprlandWindowBorders;
}

uint ConfigService::shellInnerSpacing() const {
  return state_.shellInnerSpacing;
}

uint ConfigService::shellOuterSpacing() const {
  return state_.shellOuterSpacing;
}

bool ConfigService::syncHyprlandWindowSpacing() const {
  return state_.syncHyprlandWindowSpacing;
}

QString ConfigService::appearanceMode() const { return state_.appearanceMode; }
bool ConfigService::applicationThemesEnabled() const { return state_.applicationThemesEnabled; }
QString ConfigService::controlStyle() const { return state_.controlStyle; }
QString ConfigService::mapProvider() const { return state_.mapProvider; }

QString ConfigService::timeHourCycle() const { return state_.timeHourCycle; }
QString ConfigService::timeLocale() const { return state_.timeLocale; }
bool ConfigService::timeLeadingZero() const { return state_.timeLeadingZero; }
bool ConfigService::timeShowPeriod() const { return state_.timeShowPeriod; }
bool ConfigService::timeShowSeconds() const { return state_.timeShowSeconds; }
QString ConfigService::fontFamily() const { return state_.fontFamily; }
QString ConfigService::iconTheme() const { return state_.iconTheme; }
QString ConfigService::lockLoginSettingsJson() const { return lockLoginConfigToJson(state_.lockLogin); }
QString ConfigService::idleLockSettingsJson() const { return idleLockConfigToJson(state_.idleLock); }

QString ConfigService::appearanceAutomationSource() const {
  return state_.appearanceAutomation.source;
}

QString ConfigService::appearanceScheduleMode() const {
  return state_.appearanceAutomation.schedule.mode;
}

uint ConfigService::appearanceDarkStartMinute() const {
  return state_.appearanceAutomation.schedule.darkStartMinute;
}

uint ConfigService::appearanceLightStartMinute() const {
  return state_.appearanceAutomation.schedule.lightStartMinute;
}

QString ConfigService::appearanceLocationSource() const {
  return state_.appearanceAutomation.schedule.locationSource;
}

bool ConfigService::appearanceHasLocation() const {
  return state_.appearanceAutomation.schedule.hasLocation;
}

double ConfigService::appearanceLatitude() const {
  return state_.appearanceAutomation.schedule.latitude;
}

double ConfigService::appearanceLongitude() const {
  return state_.appearanceAutomation.schedule.longitude;
}

QString ConfigService::scheduledAppearanceMode() const {
  return scheduledAppearanceMode_;
}

QString ConfigService::effectiveAppearanceMode() const {
  return effectiveAppearanceMode_;
}

void ConfigService::attachDesktopAppearance(DesktopAppearanceObserver *observer) {
  if (desktopAppearance_) disconnect(desktopAppearance_, nullptr, this, nullptr);
  desktopAppearance_ = observer;
  if (observer) {
    connect(observer, &DesktopAppearanceObserver::modeChanged,
            this, &ConfigService::reconcileRuntime);
    connect(observer, &QObject::destroyed, this, [this] {
      desktopAppearance_.clear();
      reconcileRuntime();
    });
    observer->start();
  }
  reconcileRuntime();
}

QString ConfigService::appearanceNextTransition() const {
  return appearanceNextTransition_;
}

QString ConfigService::appearanceSunrise() const { return appearanceSunrise_; }

QString ConfigService::appearanceSunset() const { return appearanceSunset_; }

QString ConfigService::appearanceAutomationStatus() const {
  return appearanceAutomationStatus_;
}

bool ConfigService::nightLightEnabled() const {
  return state_.nightLight.enabled;
}

bool ConfigService::nightLightAutomatic() const {
  return state_.nightLight.automatic;
}

QString ConfigService::nightLightScheduleMode() const {
  return state_.nightLight.schedule.mode;
}

uint ConfigService::nightLightDarkStartMinute() const {
  return state_.nightLight.schedule.darkStartMinute;
}

uint ConfigService::nightLightLightStartMinute() const {
  return state_.nightLight.schedule.lightStartMinute;
}

QString ConfigService::nightLightLocationSource() const {
  return state_.nightLight.schedule.locationSource;
}

bool ConfigService::nightLightHasLocation() const {
  return state_.nightLight.schedule.hasLocation;
}

double ConfigService::nightLightLatitude() const {
  return state_.nightLight.schedule.latitude;
}

double ConfigService::nightLightLongitude() const {
  return state_.nightLight.schedule.longitude;
}

uint ConfigService::nightLightTemperature() const {
  return state_.nightLight.nightTemperature;
}

uint ConfigService::nightLightDayTemperature() const {
  return state_.nightLight.dayTemperature;
}

bool ConfigService::nightLightGradual() const {
  return state_.nightLight.gradual;
}

QStringList ConfigService::launcherFavoriteDesktopIds() const {
  return state_.launcherFavoriteDesktopIds;
}

QString ConfigService::searchDefaultSurfaceMode() const {
  return state_.searchExperience.defaultSurfaceMode;
}

bool ConfigService::searchApplicationResultsEnabled() const {
  return state_.searchExperience.applicationResultsEnabled;
}

bool ConfigService::searchWebResultsEnabled() const {
  return state_.searchExperience.webResultsEnabled;
}

QString ConfigService::searchWebEngine() const {
  return state_.searchExperience.webEngine;
}

bool ConfigService::searchFilesystemEnabled() const {
  return state_.searchFilesystem.enabled;
}

SearchFilesystemRoots ConfigService::searchFilesystemRoots() const {
  return state_.searchFilesystem.roots;
}

bool ConfigService::searchFilesystemIncludeHidden() const {
  return state_.searchFilesystem.includeHidden;
}

bool ConfigService::searchFilesystemFollowSymlinks() const {
  return state_.searchFilesystem.followSymlinks;
}

bool ConfigService::searchFilesystemIncludeNestedMounts() const {
  return state_.searchFilesystem.includeNestedMounts;
}

bool ConfigService::searchFilesystemAllowRemoteFilesystems() const {
  return state_.searchFilesystem.allowRemoteFilesystems;
}

bool ConfigService::searchFilesystemSearchTextAndMarkupContents() const {
  return state_.searchFilesystem.searchTextAndMarkupContents;
}

bool ConfigService::searchFilesystemSearchSourceCodeContents() const {
  return state_.searchFilesystem.searchSourceCodeContents;
}

bool ConfigService::searchFilesystemSearchDocumentContents() const {
  return state_.searchFilesystem.searchDocumentContents;
}

bool ConfigService::searchFilesystemSearchDocumentProperties() const {
  return state_.searchFilesystem.searchDocumentProperties;
}

bool ConfigService::searchFilesystemSearchMediaMetadata() const {
  return state_.searchFilesystem.searchMediaMetadata;
}

bool ConfigService::searchFilesystemSearchEmbeddedGpsLocation() const {
  return state_.searchFilesystem.searchEmbeddedGpsLocation;
}

bool ConfigService::searchFilesystemSearchUserExtendedAttributes() const {
  return state_.searchFilesystem.searchUserExtendedAttributes;
}

uint ConfigService::searchFilesystemMaximumExtractedInputSizeMiB() const {
  return static_cast<uint>(state_.searchFilesystem.maximumExtractedInputSize);
}

bool ConfigService::searchFilesystemShowMatchedExcerpts() const {
  return state_.searchFilesystem.showMatchedExcerpts;
}

bool ConfigService::hyprsunsetAvailable() const { return hyprsunsetAvailable_; }

QString ConfigService::nightLightRuntimeState() const {
  return nightLightRuntimeState_;
}

uint ConfigService::nightLightCurrentTemperature() const {
  return nightLightCurrentTemperature_;
}

QString ConfigService::nightLightNextTransition() const {
  return nightLightNextTransition_;
}

QString ConfigService::nightLightSunrise() const { return nightLightSunrise_; }

QString ConfigService::nightLightSunset() const { return nightLightSunset_; }

QString ConfigService::nightLightStatus() const { return nightLightStatus_; }

qulonglong ConfigService::revision() const { return state_.revision; }

void ConfigService::startHyprtoolkitSync(const QString &path) {
  hyprtoolkit_ = new HyprtoolkitSync(*this, connection_, path);
  connect(hyprtoolkit_, &HyprtoolkitSync::changed, this, &ConfigService::HyprtoolkitStatusChanged);
}

QVariantMap ConfigService::GetHyprtoolkitStatus() {
  return hyprtoolkit_ ? hyprtoolkit_->status() : QVariantMap{};
}

QString ConfigService::SetHyprtoolkitSync(bool enabled, const QString &token) {
  return hyprtoolkit_ ? hyprtoolkit_->setEnabled(enabled, token)
                      : QStringLiteral("Hyprtoolkit synchronization is unavailable.");
}

QString ConfigService::recoveryState() const { return recoveryState_; }

void ConfigService::authorizeLegacyWorkspaceRetirement() {
  legacyWorkspaceRetirementAuthorized_ = true;
  attemptLegacyWorkspaceRetirement();
}

void ConfigService::attachAppearanceRuntime(GeoClueClient *geoClue,
                                            HyprsunsetController *hyprsunset,
                                            AutomaticTimeZone *timeZone) {
  if (geoClue_ || hyprsunset_) {
    return;
  }
  geoClue_ = geoClue;
  automaticTimeZone_ = timeZone;
  if (automaticTimeZone_) {
    connect(automaticTimeZone_, &AutomaticTimeZone::changed,
            this, &ConfigService::TimeZoneStatusChanged);
    automaticTimeZone_->setEnabled(state_.automaticTimeZone);
  }
  hyprsunset_ = hyprsunset;
  if (geoClue_) {
    connect(geoClue_, &GeoClueClient::changed, this,
            &ConfigService::reconcileRuntime);
  }
  if (hyprsunset_) {
    connect(hyprsunset_, &HyprsunsetController::stateChanged, this,
            &ConfigService::reconcileRuntime);
    connect(hyprsunset_, &HyprsunsetController::errorChanged, this,
            &ConfigService::reconcileRuntime);
    connect(hyprsunset_, &HyprsunsetController::currentTemperatureChanged, this,
            &ConfigService::reconcileRuntime);
    connect(hyprsunset_, &HyprsunsetController::currentGammaChanged, this,
            &ConfigService::reconcileRuntime);
  }

  const auto runtimeAvailable = hyprsunset_ && hyprsunset_->available();
  const auto availabilityChanged = hyprsunsetAvailable_ != runtimeAvailable;
  hyprsunsetAvailable_ = runtimeAvailable;
  if (availabilityChanged) {
    auto signal = QDBusMessage::createSignal(
        configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal.setArguments({
        configInterface,
        QVariantMap{
            {QStringLiteral("HyprsunsetAvailable"), hyprsunsetAvailable_}},
        QStringList(),
    });
    connection_.send(signal);
  }
  reconcileRuntime();
}

qulonglong ConfigService::SetDockEnabled(bool enabled) {
  auto next = state_;
  next.dockEnabled = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetDockEnabled() {
  return SetDockEnabled(false);
}

qulonglong ConfigService::SetNotificationHistoryEnabled(bool enabled) {
  auto next = state_;
  next.notificationHistoryEnabled = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetNotificationHistoryEnabled() {
  return SetNotificationHistoryEnabled(false);
}

qulonglong ConfigService::SetBatteryWarningsEnabled(bool enabled) {
  auto next = state_;
  next.batteryWarningsEnabled = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetBatteryWarningsEnabled() {
  return SetBatteryWarningsEnabled(true);
}

qulonglong ConfigService::SetPreferredBluetoothAdapter(const QString &address) {
  if (!isBluetoothAdapterPreference(address)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidBluetoothAdapter"),
                QStringLiteral("Choose a valid Bluetooth adapter or Automatic"));
    return state_.revision;
  }
  auto next = state_;
  next.preferredBluetoothAdapter = address;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetHideLockScreenNotifications(bool enabled) {
  auto next = state_;
  next.hideLockScreenNotifications = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetHideLockScreenNotifications() {
  return SetHideLockScreenNotifications(true);
}

qulonglong ConfigService::SetConnectedFrameEnabled(bool enabled) {
  auto next = state_;
  next.connectedFrameEnabled = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetConnectedFrameEnabled() {
  return SetConnectedFrameEnabled(false);
}

qulonglong ConfigService::SetDockIconSize(uint size) {
  if (!ConfigValues::isValidDockIconSize(size)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockIconSize"),
                QStringLiteral("Dock icon size must be between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumDockIconSize)
                    .arg(ConfigValues::maximumDockIconSize));
    return state_.revision;
  }
  auto next = state_;
  next.dockIconSize = size;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetDockIconSize() {
  return SetDockIconSize(ConfigValues::defaultDockIconSize);
}

qulonglong ConfigService::SetTrayAppearance(uint limit, uint spacing, const QString &expansion,
                                            const QString &tint, uint strength) {
  if (!ConfigValues::isValidTrayAppearance(limit, spacing, expansion, tint, strength)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayAppearance"),
                QStringLiteral("Invalid system tray appearance"));
    return state_.revision;
  }
  auto next = state_;
  next.tray.visibleLimit = limit;
  next.tray.iconSpacing = spacing;
  next.tray.expansion = expansion;
  next.tray.tint = tint;
  next.tray.tintStrength = strength;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetTrayOrganization(const QStringList &order, const QStringList &hidden,
                                              const QStringList &expectedOrder,
                                              const QStringList &expectedHidden) {
  if (!ConfigValues::isValidTrayIds(order) || !ConfigValues::isValidTrayIds(hidden) ||
      !ConfigValues::isValidTrayIds(expectedOrder) || !ConfigValues::isValidTrayIds(expectedHidden)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayOrganization"),
                QStringLiteral("Invalid or duplicate system tray application IDs"));
    return state_.revision;
  }
  if (expectedOrder != state_.tray.order || expectedHidden != state_.tray.hidden) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.TrayOrganizationChanged"),
                QStringLiteral("The system tray changed. Review the saved icons before retrying."));
    return state_.revision;
  }
  auto next = state_;
  next.tray.order = order;
  next.tray.hidden = hidden;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetTrayPreferences() {
  auto next = state_;
  next.tray = {};
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetDockItemSpacing(uint spacing) {
  if (!ConfigValues::isValidDockItemSpacing(spacing)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockItemSpacing"),
                QStringLiteral("Dock item spacing must be between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumDockItemSpacing)
                    .arg(ConfigValues::maximumDockItemSpacing));
    return state_.revision;
  }
  auto next = state_;
  next.dockItemSpacing = spacing;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetDockItemSpacing() {
  return SetDockItemSpacing(ConfigValues::defaultDockItemSpacing);
}

qulonglong ConfigService::SetFrameRailThickness(uint thickness) {
  if (!ConfigValues::isValidFrameRailThickness(thickness)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidFrameRailThickness"),
                QStringLiteral("Frame rail thickness must be between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumFrameRailThickness)
                    .arg(ConfigValues::maximumFrameRailThickness));
    return state_.revision;
  }
  auto next = state_;
  next.frameRailThickness = thickness;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetFrameRailThickness() {
  return SetFrameRailThickness(ConfigValues::defaultFrameRailThickness);
}

qulonglong ConfigService::SetFrameInnerRadius(uint radius) {
  if (!ConfigValues::isValidFrameInnerRadius(radius)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidFrameInnerRadius"),
                QStringLiteral("Frame inner corner radius must be between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumFrameInnerRadius)
                    .arg(ConfigValues::maximumFrameInnerRadius));
    return state_.revision;
  }
  auto next = state_;
  next.frameInnerRadius = radius;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetFrameInnerRadius() {
  return SetFrameInnerRadius(ConfigValues::defaultFrameInnerRadius);
}

bool ConfigService::validateDockPin(const QString &desktopId) const {
  if (!desktopId.isEmpty() && DockPin::isValid(desktopId))
    return true;
  reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockPinnedDesktopId"),
              QStringLiteral("Choose a desktop application other than the built-in Settings launcher"));
  return false;
}

qulonglong ConfigService::AddDockPin(const QString &desktopId) {
  if (!validateDockPin(desktopId) || state_.dockPinnedDesktopIds.contains(desktopId))
    return state_.revision;
  if (state_.dockPinnedDesktopIds.size() >= DockPin::maximumPins) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.DockPinLimitReached"),
                QStringLiteral("The dock already has %1 pinned applications").arg(maximumDockPins()));
    return state_.revision;
  }
  auto next = state_;
  next.dockPinnedDesktopIds.append(desktopId);
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::RemoveDockPin(const QString &desktopId) {
  if (!validateDockPin(desktopId))
    return state_.revision;
  auto next = state_;
  next.dockPinnedDesktopIds.removeOne(desktopId);
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ReplaceDockPin(const QString &oldId, const QString &newId) {
  if (!validateDockPin(oldId) || !validateDockPin(newId))
    return state_.revision;
  const auto index = state_.dockPinnedDesktopIds.indexOf(oldId);
  if (index < 0) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.DockPinNotFound"),
                QStringLiteral("The application being replaced is no longer pinned"));
    return state_.revision;
  }
  if (oldId != newId && state_.dockPinnedDesktopIds.contains(newId)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.DockPinAlreadyPinned"),
                QStringLiteral("That application is already pinned"));
    return state_.revision;
  }
  auto next = state_;
  next.dockPinnedDesktopIds[index] = newId;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::MoveDockPinBefore(const QString &desktopId, const QString &beforeId) {
  if (!validateDockPin(desktopId) || !validateDockPin(beforeId))
    return state_.revision;
  const auto from = state_.dockPinnedDesktopIds.indexOf(desktopId);
  const auto to = state_.dockPinnedDesktopIds.indexOf(beforeId);
  if (from < 0 || to < 0 || (from != to + 1 && to != from + 1)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"),
                QStringLiteral("Choose two adjacent pinned applications in the current order"));
    return state_.revision;
  }
  if (from < to)
    return state_.revision;
  auto next = state_;
  next.dockPinnedDesktopIds.swapItemsAt(from, to);
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::MoveDockPinTo(const QString &desktopId, const QString &targetId,
                                        const QStringList &expectedPins) {
  if (!validateDockPin(desktopId) || !validateDockPin(targetId))
    return state_.revision;
  const auto &pins = state_.dockPinnedDesktopIds;
  const auto from = pins.indexOf(desktopId);
  const auto to = pins.indexOf(targetId);
  if (pins != expectedPins || from < 0 || to < 0) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"),
                QStringLiteral("The saved dock pins changed. Try moving the app again."));
    return state_.revision;
  }
  if (from == to)
    return state_.revision;
  auto next = state_;
  next.dockPinnedDesktopIds.move(from, to);
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetDockPinnedDesktopId(const QString &desktopId) {
  // Older clients see only the first pin. Preserve all other positions.
  const auto first = dockPinnedDesktopId();
  if (first == desktopId)
    return state_.revision;
  if (desktopId.isEmpty())
    return RemoveDockPin(first);
  if (first.isEmpty())
    return AddDockPin(desktopId);
  return ReplaceDockPin(first, desktopId);
}

qulonglong ConfigService::SetStandaloneBarOutput(const QString &output) {
  if (!output.isEmpty() && !WallpaperSettings::isValidConnector(output)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneBarOutput"),
                QStringLiteral("Standalone bar output must be empty or a display connector name"));
    return state_.revision;
  }
  auto next = state_;
  next.standaloneBarOutput = output;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetStandaloneDockOutput(const QString &output) {
  if (!output.isEmpty() && !WallpaperSettings::isValidConnector(output)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneDockOutput"),
                QStringLiteral("Standalone dock output must be empty or a display connector name"));
    return state_.revision;
  }
  auto next = state_;
  next.standaloneDockOutput = output;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetStandaloneDockEdge(const QString &edge) {
  return setPanelEdge(edge, false, false);
}

qulonglong ConfigService::SetStandaloneBarEdge(const QString &edge) {
  return setPanelEdge(edge, true, false);
}

qulonglong ConfigService::SetConnectedFrameBarEdge(const QString &edge) {
  return setPanelEdge(edge, true, true);
}

qulonglong ConfigService::SetConnectedFrameDockEdge(const QString &edge) {
  return setPanelEdge(edge, false, true);
}

qulonglong ConfigService::setPanelEdge(const QString &edge, bool bar, bool framed) {
  if (!ConfigValues::isValidPanelEdge(edge)) {
    reportError(!bar && !framed ? QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneDockEdge")
                                : QStringLiteral("org.hyprshelld.Config1.Error.InvalidPanelEdge"),
                QStringLiteral("The edge must be top, bottom, left or right"));
    return state_.revision;
  }
  auto next = state_;
  auto &selected = framed ? (bar ? next.connectedFrameBarEdge : next.connectedFrameDockEdge)
                          : (bar ? next.standaloneBarEdge : next.standaloneDockEdge);
  if (selected == edge)
    return state_.revision;
  const auto conflict = next.panelLayout().conflict(bar, framed, edge);
  if (!conflict.isEmpty()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.EdgeOccupied"), conflict);
    return state_.revision;
  }
  selected = edge;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetStandaloneBarAutoHide(bool enabled) {
  return SetStandaloneBarVisibilityMode(ConfigValues::panelVisibilityFromAutoHide(enabled));
}

qulonglong ConfigService::SetStandaloneBarVisibilityMode(const QString &mode) {
  if (!ConfigValues::isValidPanelVisibilityMode(mode)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneBarVisibilityMode"),
                QStringLiteral("Standalone bar visibility must be always, auto-hide or dodge"));
    return state_.revision;
  }
  auto next = state_;
  next.standaloneBarVisibilityMode = mode;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetDockVisibilityMode(const QString &mode) {
  if (!ConfigValues::isValidPanelVisibilityMode(mode)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockVisibilityMode"),
                QStringLiteral("Dock visibility must be always, auto-hide or dodge"));
    return state_.revision;
  }
  auto next = state_;
  next.dockVisibilityMode = mode;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetConnectedFrameOutput(const QString &output) {
  if (!output.isEmpty() && !WallpaperSettings::isValidConnector(output)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidConnectedFrameOutput"),
                QStringLiteral("Connected frame output must be empty or a display connector name"));
    return state_.revision;
  }
  auto next = state_;
  next.connectedFrameOutput = output;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetBarAttachmentMode(const QString &mode) {
  if (!ConfigValues::isValidBarAttachmentMode(mode)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidBarAttachmentMode"),
                QStringLiteral("Bar attachment mode must be automatic or always-attached"));
    return state_.revision;
  }
  auto next = state_;
  next.barAttachmentMode = mode;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetBarAttachmentMode() {
  return SetBarAttachmentMode(ConfigValues::automaticBarAttachmentMode);
}

qulonglong ConfigService::SetBarHeight(uint height) {
  return setBarHeight(height);
}

qulonglong ConfigService::ResetBarHeight() {
  return setBarHeight(ConfigValues::defaultBarHeight);
}

qulonglong
ConfigService::SetSharedBorder(const bool enabled, const uint width,
                               const uint radius,
                               const bool syncHyprlandWindowBorders) {
  return setSharedBorder(enabled, width, radius, syncHyprlandWindowBorders);
}

qulonglong ConfigService::ResetSharedBorder() {
  return setSharedBorder(ConfigValues::defaultShellBorderEnabled,
                         ConfigValues::defaultShellBorderWidth,
                         ConfigValues::defaultShellBorderRadius,
                         ConfigValues::defaultSyncHyprlandWindowBorders);
}

qulonglong
ConfigService::SetSharedSpacing(const uint inner, const uint outer,
                                const bool syncHyprlandWindowSpacing) {
  return setSharedSpacing(inner, outer, syncHyprlandWindowSpacing);
}

qulonglong ConfigService::ResetSharedSpacing() {
  return setSharedSpacing(ConfigValues::defaultShellInnerSpacing,
                          ConfigValues::defaultShellOuterSpacing,
                          ConfigValues::defaultSyncHyprlandWindowSpacing);
}

qulonglong ConfigService::SetAppearanceMode(const QString &mode) {
  return setAppearanceMode(mode);
}

qulonglong ConfigService::ResetAppearanceMode() {
  return setAppearanceMode(ConfigValues::defaultAppearanceMode);
}

qulonglong ConfigService::SetApplicationThemesEnabled(const bool enabled,
                                                     const qulonglong expectedRevision) {
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError, QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  auto next = state_;
  next.applicationThemesEnabled = enabled;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::SetMapProvider(const QString &provider, const qulonglong expectedRevision) {
  if (!ConfigValues::isValidMapProvider(provider)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidMapProvider"),
                QStringLiteral("Map provider must be ask, apple, or google"));
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError, QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  auto next = state_;
  next.mapProvider = provider;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetMapProvider(const qulonglong expectedRevision) {
  return SetMapProvider(ConfigValues::defaultMapProvider, expectedRevision);
}

qulonglong ConfigService::SetControlStyle(const QString &style) {
  if (!ConfigValues::isValidControlStyle(style)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidControlStyle"),
                QStringLiteral("Control style must be simple, fluid, structured, or precise"));
    return state_.revision;
  }
  auto next = state_;
  next.controlStyle = style;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetControlStyle() {
  return SetControlStyle(ConfigValues::defaultControlStyle);
}

qulonglong ConfigService::SetTimePreferences(const QString &hourCycle,
                                            const QString &localeName,
                                            const bool leadingZero,
                                            const bool showPeriod) {
  return setTimePreferences(hourCycle, localeName, leadingZero, showPeriod, state_.timeShowSeconds);
}

qulonglong ConfigService::setTimePreferences(const QString &hourCycle, const QString &localeName,
                                             const bool leadingZero, const bool showPeriod,
                                             const bool showSeconds) {
  if (!TimePreferences::isValidHourCycle(hourCycle) ||
      !TimePreferences::isValidLocale(localeName)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTimePreferences"),
                QStringLiteral("Choose 12-hour or 24-hour time and a supported regional time format"));
    return state_.revision;
  }
  if (hourCycle == state_.timeHourCycle && localeName == state_.timeLocale &&
      leadingZero == state_.timeLeadingZero && showPeriod == state_.timeShowPeriod &&
      showSeconds == state_.timeShowSeconds)
    return state_.revision;
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError, QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }
  auto next = state_;
  next.timeHourCycle = hourCycle;
  next.timeLocale = localeName;
  next.timeLeadingZero = leadingZero;
  next.timeShowPeriod = showPeriod;
  next.timeShowSeconds = showSeconds;
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }
  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  if (state_.timeFormatSharing && state_.timeHourCycle != previous.timeHourCycle)
    hourPublisher_->publish(state_.timeHourCycle);
  return state_.revision;
}

QVariantMap ConfigService::GetTimeFormatSharingStatus() {
  return {{"enabled", state_.timeFormatSharing},
          {"status", hourPublisher_->status(state_.timeFormatSharing, state_.timeHourCycle)}};
}

qulonglong ConfigService::SetTimeFormatSharing(bool enabled) {
  if (enabled == state_.timeFormatSharing) return state_.revision;
  if (enabled && !hourPublisher_->writable()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.TimeFormatSharingUnavailable"),
                QStringLiteral("The desktop clock format is unavailable or read-only"));
    return state_.revision;
  }
  auto next = state_;
  next.timeFormatSharing = enabled;
  persistSharedPreferences(std::move(next));
  if (state_.timeFormatSharing == enabled) {
    if (enabled) hourPublisher_->publish(state_.timeHourCycle);
    else hourPublisher_->stop();
  }
  return state_.revision;
}

qulonglong ConfigService::RetryTimeFormatSharing() {
  if (!state_.timeFormatSharing || !hourPublisher_->writable()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.TimeFormatSharingUnavailable"),
                QStringLiteral("Clock format sharing must be enabled and writable"));
    return state_.revision;
  }
  hourPublisher_->publish(state_.timeHourCycle);
  return state_.revision;
}

QVariantMap ConfigService::GetTimeZoneStatus() {
  if (automaticTimeZone_)
    return automaticTimeZone_->snapshot();
  return {{"enabled", state_.automaticTimeZone},
          {"status", state_.automaticTimeZone ? "unavailable" : "off"},
          {"zone", QString{}}, {"hasLocation", false}};
}

qulonglong ConfigService::SetAutomaticTimeZone(bool enabled) {
  if (enabled == state_.automaticTimeZone)
    return state_.revision;
  if (automaticTimeZone_ && automaticTimeZone_->applying()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.TimeZoneBusy"),
                QStringLiteral("A system time zone change is still in progress"));
    return state_.revision;
  }
  auto next = state_;
  next.automaticTimeZone = enabled;
  persistSharedPreferences(std::move(next));
  // A failed preference write must never start location tracking.
  if (state_.automaticTimeZone == enabled) {
    if (automaticTimeZone_)
      automaticTimeZone_->setEnabled(enabled);
    else
      emit TimeZoneStatusChanged();
    reconcileRuntime();
  }
  return state_.revision;
}

qulonglong ConfigService::RetryAutomaticTimeZone() {
  if (!state_.automaticTimeZone || !automaticTimeZone_) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.LocationUnavailable"),
                QStringLiteral("Automatic time zones are not enabled"));
    return state_.revision;
  }
  automaticTimeZone_->retry();
  return state_.revision;
}

qulonglong ConfigService::ResetTimePreferences() {
  return setTimePreferences(TimePreferences::systemHourCycle(), QString(), false, true, false);
}

qulonglong ConfigService::SetTimeShowSeconds(const bool showSeconds) {
  return setTimePreferences(state_.timeHourCycle, state_.timeLocale, state_.timeLeadingZero,
                            state_.timeShowPeriod, showSeconds);
}

qulonglong ConfigService::persistSharedPreferences(ConfigState next) {
  if (next == state_) return state_.revision;
  const auto conflict = next.panelLayout().activeConflict();
  if (!conflict.isEmpty()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.EdgeOccupied"), conflict);
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError, QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }
  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong ConfigService::SetSharedTypography(const QString &fontFamily, const QString &iconTheme,
                                              const qulonglong expectedRevision) {
  if (!isValidSharedTypographyName(fontFamily) || !isValidSharedTypographyName(iconTheme)) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidTypography"),
                QStringLiteral("Choose a valid font family and icon theme"));
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError, QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  auto next = state_;
  next.fontFamily = fontFamily;
  next.iconTheme = iconTheme;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetSharedTypography(const qulonglong expectedRevision) {
  return SetSharedTypography(QString(), QString(), expectedRevision);
}

qulonglong ConfigService::SetLockLoginSettings(const QString &json, const qulonglong expectedRevision) {
  QString error;
  const auto config = lockLoginConfigFromJson(json, error);
  if (!config) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidLockLogin"), error);
    return state_.revision;
  }
  error = LockLogin::layoutError(*config, state_.shellBorderEnabled ? state_.shellBorderWidth : 0);
  if (!error.isEmpty()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidLockLogin"), error);
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError, QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  auto next = state_;
  next.lockLogin = *config;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetLockLoginSettings(const qulonglong expectedRevision) {
  return SetLockLoginSettings(lockLoginConfigToJson(LockLoginConfig()), expectedRevision);
}

qulonglong ConfigService::SetIdleLockSettings(const QString &json, const qulonglong expectedRevision) {
  QString error;
  const auto config = idleLockConfigFromJson(json, error);
  if (!config) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidIdleLock"), error);
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError, QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  auto next = state_;
  next.idleLock = *config;
  return persistSharedPreferences(std::move(next));
}

qulonglong ConfigService::ResetIdleLockSettings(const qulonglong expectedRevision) {
  return SetIdleLockSettings(idleLockConfigToJson(IdleLockConfig()), expectedRevision);
}

qulonglong ConfigService::SetAppearanceAutomation(
    const QString &source, const QString &scheduleMode,
    const uint darkStartMinute, const uint lightStartMinute,
    const QString &locationSource, const bool hasLocation,
    const double latitude, const double longitude) {
  return setAppearanceAutomation(AppearanceAutomationConfig{
      .source = source,
      .schedule =
          {
              .mode = scheduleMode,
              .darkStartMinute = darkStartMinute,
              .lightStartMinute = lightStartMinute,
              .locationSource = locationSource,
              .hasLocation = hasLocation,
              .latitude = latitude,
              .longitude = longitude,
          },
  });
}

qulonglong ConfigService::ResetAppearanceAutomation() {
  return setAppearanceAutomation(AppearanceAutomationConfig());
}

qulonglong ConfigService::SetNightLightSettings(
    const bool enabled, const bool automatic, const QString &scheduleMode,
    const uint darkStartMinute, const uint lightStartMinute,
    const QString &locationSource, const bool hasLocation,
    const double latitude, const double longitude, const uint nightTemperature,
    const uint dayTemperature, const bool gradual) {
  return setNightLightSettings(NightLightConfig{
      .enabled = enabled,
      .automatic = automatic,
      .schedule =
          {
              .mode = scheduleMode,
              .darkStartMinute = darkStartMinute,
              .lightStartMinute = lightStartMinute,
              .locationSource = locationSource,
              .hasLocation = hasLocation,
              .latitude = latitude,
              .longitude = longitude,
          },
      .nightTemperature = nightTemperature,
      .dayTemperature = dayTemperature,
      .gradual = gradual,
      .nightBrightness = state_.nightLight.nightBrightness,
      .twilight = state_.nightLight.twilight,
  });
}

qulonglong ConfigService::ApplySunsetRoutine() {
  // Keep the user's clock times and location choice. In particular, applying
  // the preset must never opt a fixed-time schedule into location discovery.
  auto settings = state_.nightLight;
  settings.enabled = true;
  settings.automatic = true;
  settings.twilight = true;
  settings.nightBrightness = 80;
  settings.nightTemperature = ConfigValues::defaultNightLightTemperature;
  settings.dayTemperature = ConfigValues::defaultNightLightDayTemperature;
  return setNightLightSettings(settings, true);
}

qulonglong ConfigService::SetNightLightEnabled(const bool enabled) {
  auto settings = state_.nightLight;
  settings.enabled = enabled;
  return setNightLightSettings(settings);
}

qulonglong ConfigService::SetNightLightTemperature(const uint temperature) {
  auto settings = state_.nightLight;
  settings.nightTemperature = temperature;
  settings.dayTemperature = std::max(settings.dayTemperature, temperature);
  return setNightLightSettings(settings);
}

qulonglong ConfigService::SetNightLightDimming(const uint brightness) {
  auto settings = state_.nightLight;
  settings.nightBrightness = brightness;
  return setNightLightSettings(settings);
}

qulonglong ConfigService::SetNightLightTwilight(const bool twilight) {
  auto settings = state_.nightLight;
  settings.twilight = twilight;
  return setNightLightSettings(settings);
}

qulonglong ConfigService::SetNightLightOverride(const QString &mode) {
  if (mode != u"auto" && mode != u"warm" && mode != u"pause") {
    reportError(invalidNightLightError, QStringLiteral("Unknown Night Light override"));
    return state_.revision;
  }
  // Refresh first in case this request crossed a schedule boundary.
  reconcileRuntime();
  const auto until = QDateTime::fromString(nightLightNextTransition_, Qt::ISODateWithMs);
  if (mode != u"auto" && (!state_.nightLight.enabled || !state_.nightLight.automatic ||
                         !until.isValid() || until <= WallClockTimer::now())) {
    reportError(invalidNightLightError,
                QStringLiteral("An enabled schedule with a next change is required"));
    return state_.revision;
  }
  requestedOverride_ = mode;
  overrideUntil_ = until;
  overrideStartedDark_ = scheduledNight_;
  reconcileRuntime();
  return state_.revision;
}

qulonglong ConfigService::ResetNightLightSettings() {
  return setNightLightSettings(NightLightConfig());
}

qulonglong ConfigService::SetLauncherFavoriteDesktopIds(
    const QStringList &favoriteDesktopIds) {
  return setLauncherFavoriteDesktopIds(favoriteDesktopIds);
}

qulonglong ConfigService::ResetLauncherFavoriteDesktopIds() {
  return setLauncherFavoriteDesktopIds({});
}

qulonglong ConfigService::SetSearchExperience(
    const QString &defaultSurfaceMode, const bool applicationResultsEnabled,
    const bool webResultsEnabled, const QString &webEngine) {
  return setSearchExperience({
      .defaultSurfaceMode = defaultSurfaceMode,
      .applicationResultsEnabled = applicationResultsEnabled,
      .webResultsEnabled = webResultsEnabled,
      .webEngine = webEngine,
  });
}

qulonglong ConfigService::ResetSearchExperience() {
  return setSearchExperience(SearchExperienceConfig());
}

qulonglong ConfigService::SetSearchFilesystem(
    const bool enabled, const SearchFilesystemRoots &roots,
    const bool includeHidden, const bool followSymlinks,
    const bool includeNestedMounts, const bool allowRemoteFilesystems) {
  auto filesystem = state_.searchFilesystem;
  filesystem.enabled = enabled;
  filesystem.roots = roots;
  filesystem.includeHidden = includeHidden;
  filesystem.followSymlinks = followSymlinks;
  filesystem.includeNestedMounts = includeNestedMounts;
  filesystem.allowRemoteFilesystems = allowRemoteFilesystems;
  return setSearchFilesystem(filesystem);
}

qulonglong ConfigService::SetSearchFilesystemIndexing(
    const bool searchTextAndMarkupContents, const bool searchSourceCodeContents,
    const bool searchDocumentContents, const bool searchDocumentProperties,
    const bool searchMediaMetadata, const bool searchEmbeddedGpsLocation,
    const bool searchUserExtendedAttributes,
    const uint maximumExtractedInputSizeMiB, const bool showMatchedExcerpts) {
  auto filesystem = state_.searchFilesystem;
  filesystem.searchTextAndMarkupContents = searchTextAndMarkupContents;
  filesystem.searchSourceCodeContents = searchSourceCodeContents;
  filesystem.searchDocumentContents = searchDocumentContents;
  filesystem.searchDocumentProperties = searchDocumentProperties;
  filesystem.searchMediaMetadata = searchMediaMetadata;
  filesystem.searchEmbeddedGpsLocation = searchEmbeddedGpsLocation;
  filesystem.searchUserExtendedAttributes = searchUserExtendedAttributes;
  filesystem.maximumExtractedInputSize =
      static_cast<SearchFilesystemInputSizeMiB>(maximumExtractedInputSizeMiB);
  filesystem.showMatchedExcerpts = showMatchedExcerpts;
  return setSearchFilesystem(filesystem);
}

qulonglong ConfigService::ResetSearchFilesystem() {
  return setSearchFilesystem(SearchFilesystemConfig());
}

QString ConfigService::wallpaperJson() const {
  return wallpaperConfigToJson(state_.wallpaper);
}

qulonglong ConfigService::SetWallpaper(const QString &json,
                                      const qulonglong expectedRevision) {
  QString error;
  const auto wallpaper = wallpaperConfigFromJson(json, error);
  if (!wallpaper) {
    reportError(invalidWallpaperError, error);
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError,
                QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  if (*wallpaper == state_.wallpaper) {
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }
  auto next = state_;
  next.wallpaper = *wallpaper;
  next.revision = state_.revision + 1;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }
  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong ConfigService::ResetWallpaper(const qulonglong expectedRevision) {
  return SetWallpaper(wallpaperConfigToJson(WallpaperConfig()), expectedRevision);
}

QString ConfigService::colorsJson() const {
  return colorConfigToJson(state_.colors);
}

QString ConfigService::recentColorsJson() const {
  return recentColorsToJson(state_.recentColors);
}

qulonglong ConfigService::SetColors(const QString &json,
                                   const qulonglong expectedRevision) {
  QString error;
  const auto colors = colorConfigFromJson(json, error);
  if (!colors) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"), error);
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError,
                QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  if (*colors == state_.colors)
    return state_.revision;
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError, QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }
  auto next = state_;
  next.colors = *colors;
  next.revision = state_.revision + 1;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }
  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong ConfigService::ResetColors(const qulonglong expectedRevision) {
  return SetColors(colorConfigToJson(ColorConfig()), expectedRevision);
}

qulonglong ConfigService::RecordRecentColor(const QString &valueJson,
                                           const qulonglong expectedRevision) {
  QString error;
  const auto color = colorValueFromJson(valueJson, error);
  if (!color) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"), error);
    return state_.revision;
  }
  if (expectedRevision != state_.revision) {
    reportError(revisionConflictError,
                QStringLiteral("Settings changed. Load the saved settings before retrying"));
    return state_.revision;
  }
  const auto recents = withRecentColor(state_.recentColors, *color);
  if (recents == state_.recentColors)
    return state_.revision;
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError, QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }
  auto next = state_;
  next.recentColors = recents;
  next.revision = state_.revision + 1;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }
  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong ConfigService::setBarHeight(uint height) {
  if (height < ConfigValues::minimumBarHeight ||
      height > ConfigValues::maximumBarHeight) {
    reportError(
        invalidBarHeightError,
        QStringLiteral("Bar height must be between %1 and %2 logical pixels")
            .arg(ConfigValues::minimumBarHeight)
            .arg(ConfigValues::maximumBarHeight));
    return state_.revision;
  }

  if (height == state_.barHeight) {
    return state_.revision;
  }

  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.barHeight = height;
  next.revision = state_.revision + 1;

  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  return state_.revision;
}

qulonglong
ConfigService::setSharedBorder(const bool enabled, const uint width,
                               const uint radius,
                               const bool syncHyprlandWindowBorders) {
  if (width < ConfigValues::minimumShellBorderWidth ||
      width > ConfigValues::maximumShellBorderWidth ||
      radius < ConfigValues::minimumShellBorderRadius ||
      radius > ConfigValues::maximumShellBorderRadius) {
    reportError(invalidSharedBorderError,
                QStringLiteral("Shared border width and radius must each be "
                               "between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumShellBorderWidth)
                    .arg(ConfigValues::maximumShellBorderWidth));
    return state_.revision;
  }

  if (enabled == state_.shellBorderEnabled &&
      width == state_.shellBorderWidth && radius == state_.shellBorderRadius &&
      syncHyprlandWindowBorders == state_.syncHyprlandWindowBorders) {
    return state_.revision;
  }

  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.shellBorderEnabled = enabled;
  next.shellBorderWidth = width;
  next.shellBorderRadius = radius;
  next.syncHyprlandWindowBorders = syncHyprlandWindowBorders;
  next.revision = state_.revision + 1;

  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  return state_.revision;
}

qulonglong
ConfigService::setSharedSpacing(const uint inner, const uint outer,
                                const bool syncHyprlandWindowSpacing) {
  if (inner < ConfigValues::minimumShellSpacing ||
      inner > ConfigValues::maximumShellSpacing ||
      outer < ConfigValues::minimumShellSpacing ||
      outer > ConfigValues::maximumShellSpacing) {
    reportError(invalidSharedSpacingError,
                QStringLiteral("Shared inner and outer spacing must each be "
                               "between %1 and %2 logical pixels")
                    .arg(ConfigValues::minimumShellSpacing)
                    .arg(ConfigValues::maximumShellSpacing));
    return state_.revision;
  }

  if (inner == state_.shellInnerSpacing && outer == state_.shellOuterSpacing &&
      syncHyprlandWindowSpacing == state_.syncHyprlandWindowSpacing) {
    return state_.revision;
  }

  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.shellInnerSpacing = inner;
  next.shellOuterSpacing = outer;
  next.syncHyprlandWindowSpacing = syncHyprlandWindowSpacing;
  next.revision = state_.revision + 1;

  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  return state_.revision;
}

qulonglong ConfigService::setAppearanceMode(const QString &mode) {
  if (!ConfigValues::isValidAppearanceMode(mode)) {
    reportError(
        invalidAppearanceModeError,
        QStringLiteral(
            "Appearance mode must be one of automatic, light, or dark"));
    return state_.revision;
  }

  if (mode == state_.appearanceMode) {
    return state_.revision;
  }

  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.appearanceMode = mode;
  next.revision = state_.revision + 1;

  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  reconcileRuntime();
  return state_.revision;
}

bool ConfigService::validateSchedule(const ScheduleConfig &schedule,
                                     QString &message) const {
  if (!ConfigValues::isValidScheduleMode(schedule.mode)) {
    message = QStringLiteral("Schedule mode must be time or location");
    return false;
  }
  if (schedule.darkStartMinute > ConfigValues::maximumScheduleMinute ||
      schedule.lightStartMinute > ConfigValues::maximumScheduleMinute) {
    message = QStringLiteral("Schedule times must be within a 24-hour day");
    return false;
  }
  if (schedule.darkStartMinute == schedule.lightStartMinute) {
    message = QStringLiteral("Dark and light start times must be different");
    return false;
  }
  if (!ConfigValues::isValidLocationSource(schedule.locationSource)) {
    message = QStringLiteral("Location source must be manual or geoclue");
    return false;
  }
  if (!std::isfinite(schedule.latitude) || schedule.latitude < -90.0 ||
      schedule.latitude > 90.0 || !std::isfinite(schedule.longitude) ||
      schedule.longitude < -180.0 || schedule.longitude > 180.0) {
    message = QStringLiteral(
        "Latitude must be -90 through 90 and longitude -180 through 180");
    return false;
  }
  return true;
}

qulonglong ConfigService::setAppearanceAutomation(
    const AppearanceAutomationConfig &automation) {
  QString message;
  if (!ConfigValues::isValidAppearanceAutomationSource(automation.source) ||
      !validateSchedule(automation.schedule, message)) {
    if (message.isEmpty()) {
      message = QStringLiteral(
          "Automatic source must be desktop, schedule, or night-light");
    }
    reportError(invalidAppearanceAutomationError, message);
    return state_.revision;
  }
  if (automation == state_.appearanceAutomation) {
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.appearanceAutomation = automation;
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  reconcileRuntime();
  return state_.revision;
}

qulonglong
ConfigService::setNightLightSettings(const NightLightConfig &nightLight,
                                     const bool linkAppearance) {
  if (!ConfigValues::isValidNightLightBrightness(nightLight.nightBrightness)) {
    reportError(invalidNightLightError,
                QStringLiteral("Night brightness must be between 50 and 100 percent"));
    return state_.revision;
  }
  QString message;
  if (!validateSchedule(nightLight.schedule, message) ||
      nightLight.nightTemperature <
          ConfigValues::minimumNightLightTemperature ||
      nightLight.nightTemperature > ConfigValues::maximumNightTemperature ||
      nightLight.dayTemperature < nightLight.nightTemperature ||
      nightLight.dayTemperature > ConfigValues::maximumNightLightTemperature) {
    if (message.isEmpty()) {
      message = QStringLiteral("Night temperature must be 2500–6000 K and no "
                               "cooler than the day temperature");
    }
    reportError(invalidNightLightError, message);
    return state_.revision;
  }
  auto next = state_;
  next.nightLight = nightLight;
  if (linkAppearance) {
    next.appearanceMode = ConfigValues::automaticAppearanceMode;
    next.appearanceAutomation.source = ConfigValues::nightLightAppearanceAutomationSource;
  }
  if (nightLight == state_.nightLight && next.appearanceMode == state_.appearanceMode &&
      next.appearanceAutomation == state_.appearanceAutomation) {
    if (linkAppearance && requestedOverride_ != u"auto") {
      requestedOverride_ = QStringLiteral("auto");
      reconcileRuntime();
    }
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  if (linkAppearance || nightLight.schedule != state_.nightLight.schedule ||
      !nightLight.enabled || !nightLight.automatic)
    requestedOverride_ = QStringLiteral("auto");
  const auto previous = state_;
  state_ = next;
  publishChange(previous);
  reconcileRuntime();
  return state_.revision;
}

qulonglong ConfigService::setLauncherFavoriteDesktopIds(
    const QStringList &favoriteDesktopIds) {
  if (!LauncherFavorites::isValid(favoriteDesktopIds)) {
    reportError(
        invalidLauncherFavoritesError,
        QStringLiteral("Launcher favorites must contain at most %1 unique "
                       "non-empty desktop IDs, each no longer than %2 UTF-16 "
                       "code units and containing no control characters")
            .arg(LauncherFavorites::maximumDesktopIds)
            .arg(LauncherFavorites::maximumDesktopIdCodeUnits));
    return state_.revision;
  }

  if (favoriteDesktopIds == state_.launcherFavoriteDesktopIds) {
    return state_.revision;
  }

  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.launcherFavoriteDesktopIds = favoriteDesktopIds;
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong
ConfigService::setSearchExperience(const SearchExperienceConfig &experience) {
  if (!SearchSettings::isValidExperience(experience)) {
    reportError(invalidSearchExperienceError,
                QStringLiteral("Search surface mode or Web engine is not "
                               "one of the supported values"));
    return state_.revision;
  }
  if (experience == state_.searchExperience) {
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.searchExperience = experience;
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

qulonglong
ConfigService::setSearchFilesystem(const SearchFilesystemConfig &filesystem) {
  SearchFilesystemConfig normalized;
  if (!SearchSettings::normalizeFilesystem(filesystem, normalized)) {
    reportError(invalidSearchFilesystemError,
                QStringLiteral("Enabled file search requires at least one "
                               "unique absolute root with bounded literal "
                               "root-relative exclusion prefixes"));
    return state_.revision;
  }
  if (normalized == state_.searchFilesystem) {
    return state_.revision;
  }
  if (state_.revision == std::numeric_limits<quint64>::max()) {
    reportError(persistenceError,
                QStringLiteral("Configuration revision is exhausted"));
    return state_.revision;
  }

  auto next = state_;
  next.searchFilesystem = std::move(normalized);
  next.revision = state_.revision + 1;
  QString error;
  if (!store_.persist(state_, next, legacyWorkspaceSettings_, error)) {
    reportError(persistenceError, error);
    return state_.revision;
  }

  const auto previous = state_;
  state_ = std::move(next);
  publishChange(previous);
  return state_.revision;
}

bool ConfigService::geoClueNeeded() const {
  const auto scheduleNeedsGeoClue = [](const ScheduleConfig &schedule) {
    return schedule.mode == ConfigValues::locationScheduleMode &&
           schedule.locationSource == ConfigValues::geoclueLocationSource;
  };
  return (state_.appearanceMode == ConfigValues::automaticAppearanceMode &&
          state_.appearanceAutomation.source ==
              ConfigValues::scheduleAppearanceAutomationSource &&
          scheduleNeedsGeoClue(state_.appearanceAutomation.schedule)) ||
         (state_.nightLight.automatic &&
          scheduleNeedsGeoClue(state_.nightLight.schedule));
}

qulonglong ConfigService::RetryLocation() {
  if (!geoClue_ || !geoClueNeeded()) {
    reportError(QStringLiteral("org.hyprshelld.Config1.Error.LocationUnavailable"),
                QStringLiteral("No automatic schedule is using the system "
                               "location service"));
    return state_.revision;
  }
  geoClue_->retry();
  return state_.revision;
}

void ConfigService::reconcileRuntime() {
  if (runtimeReconcileInProgress_) {
    runtimeReconcilePending_ = true;
    return;
  }
  runtimeReconcileInProgress_ = true;
  runtimeReconcilePending_ = false;

  const auto previousEffectiveAppearanceMode = effectiveAppearanceMode_;
  const auto previousScheduledAppearanceMode = scheduledAppearanceMode_;
  const auto previousAppearanceNextTransition = appearanceNextTransition_;
  const auto previousAppearanceSunrise = appearanceSunrise_;
  const auto previousAppearanceSunset = appearanceSunset_;
  const auto previousAppearanceStatus = appearanceAutomationStatus_;
  const auto previousNightLightRuntimeState = nightLightRuntimeState_;
  const auto previousNightLightCurrentTemperature =
      nightLightCurrentTemperature_;
  const auto previousBrightness = nightLightCurrentBrightness_;
  const auto previousOverride = nightLightOverride_;
  const auto previousNightLightNextTransition = nightLightNextTransition_;
  const auto previousNightLightSunrise = nightLightSunrise_;
  const auto previousNightLightSunset = nightLightSunset_;
  const auto previousNightLightStatus = nightLightStatus_;

  const auto now = WallClockTimer::now();
  const auto automaticAppearanceActive =
      state_.appearanceMode == ConfigValues::automaticAppearanceMode;
  const auto appearanceOwnScheduleActive =
      automaticAppearanceActive &&
      state_.appearanceAutomation.source ==
          ConfigValues::scheduleAppearanceAutomationSource;
  // Match the Legacy HGS dry-schedule behavior: an automatic Night Light
  // schedule continues publishing day/night and transition state while the
  // display filter itself is off. Theme automation can then follow it
  // immediately without first enabling the filter.
  const auto nightLightScheduleActive = state_.nightLight.automatic;

  const auto locationNeeded = geoClueNeeded() || state_.automaticTimeZone;
  if (geoClue_) {
    if (locationNeeded) {
      geoClue_->start();
    } else if (geoClue_->active() ||
               geoClue_->status() != QStringLiteral("idle")) {
      geoClue_->stop();
    }
  }

  struct ScheduleProjection final {
    AppearanceSchedule::Evaluation evaluation;
    QString status = QStringLiteral("unavailable");
  };
  const auto evaluateSchedule =
      [this, &now](const ScheduleConfig &schedule) -> ScheduleProjection {
    if (schedule.mode == ConfigValues::timeScheduleMode) {
      const auto evaluation = AppearanceSchedule::evaluateTime(
          now, schedule.darkStartMinute, schedule.lightStartMinute);
      return {
          .evaluation = evaluation,
          .status = AppearanceSchedule::statusName(evaluation.status),
      };
    }

    auto hasLocation = false;
    auto latitude = 0.0;
    auto longitude = 0.0;
    if (schedule.locationSource == ConfigValues::manualLocationSource) {
      hasLocation = schedule.hasLocation;
      latitude = schedule.latitude;
      longitude = schedule.longitude;
    } else if (geoClue_ && geoClue_->available()) {
      hasLocation = true;
      latitude = geoClue_->latitude();
      longitude = geoClue_->longitude();
    }
    if (!hasLocation) {
      if (schedule.locationSource == ConfigValues::geoclueLocationSource) {
        const auto status = geoClue_ ? geoClue_->status()
                                    : QStringLiteral("unavailable");
        if (status == QStringLiteral("locating")) {
          return {.status = QStringLiteral("location-locating")};
        }
        if (status == QStringLiteral("permission-denied")) {
          return {.status = QStringLiteral("location-permission-denied")};
        }
        if (status == QStringLiteral("failed")) {
          return {.status = QStringLiteral("location-failed")};
        }
        return {.status = QStringLiteral("location-unavailable")};
      }
      return {.status = QStringLiteral("waiting-location")};
    }

    const auto evaluation =
        AppearanceSchedule::evaluateLocation(now, latitude, longitude);
    return {
        .evaluation = evaluation,
        .status = AppearanceSchedule::statusName(evaluation.status),
    };
  };

  ScheduleProjection appearanceSchedule;
  if (state_.appearanceAutomation.source ==
      ConfigValues::scheduleAppearanceAutomationSource) {
    appearanceSchedule = evaluateSchedule(state_.appearanceAutomation.schedule);
  }
  ScheduleProjection nightLightSchedule;
  if (state_.nightLight.automatic) {
    nightLightSchedule = evaluateSchedule(state_.nightLight.schedule);
  }

  scheduledAppearanceMode_ = QStringLiteral("unavailable");
  appearanceNextTransition_.clear();
  appearanceSunrise_.clear();
  appearanceSunset_.clear();
  appearanceAutomationStatus_ = QStringLiteral("unavailable");

  const auto applyAppearanceProjection =
      [this](const ScheduleProjection &projection) {
        if (!projection.evaluation.valid) {
          appearanceAutomationStatus_ = projection.status;
          return;
        }
        scheduledAppearanceMode_ = projection.evaluation.isDark
                                       ? ConfigValues::darkAppearanceMode
                                       : ConfigValues::lightAppearanceMode;
        appearanceNextTransition_ =
            dateTimeText(projection.evaluation.nextTransition);
        appearanceSunrise_ = dateTimeText(projection.evaluation.sunrise);
        appearanceSunset_ = dateTimeText(projection.evaluation.sunset);
        appearanceAutomationStatus_ = projection.status;
      };

  if (state_.appearanceAutomation.source ==
      ConfigValues::desktopAppearanceAutomationSource) {
    scheduledAppearanceMode_ = QStringLiteral("system");
    appearanceAutomationStatus_ = QStringLiteral("desktop");
  } else if (state_.appearanceAutomation.source ==
             ConfigValues::scheduleAppearanceAutomationSource) {
    applyAppearanceProjection(appearanceSchedule);
  } else if (state_.nightLight.automatic) {
    applyAppearanceProjection(nightLightSchedule);
  }

  nightLightNextTransition_ =
      nightLightSchedule.evaluation.valid
          ? dateTimeText(nightLightSchedule.evaluation.nextTransition)
          : QString();
  nightLightSunrise_ = nightLightSchedule.evaluation.valid
                           ? dateTimeText(nightLightSchedule.evaluation.sunrise)
                           : QString();
  nightLightSunset_ = nightLightSchedule.evaluation.valid
                          ? dateTimeText(nightLightSchedule.evaluation.sunset)
                          : QString();

  const auto &settings = state_.nightLight;
  auto &schedule = nightLightSchedule.evaluation;
  scheduledNight_ = schedule.isDark;
  // Overrides affect only the transform, never the theme clock or saved
  // settings. A missed deadline during suspend or a phase change expires one.
  if (!settings.enabled || !settings.automatic || !schedule.valid ||
      now >= overrideUntil_ || scheduledNight_ != overrideStartedDark_)
    requestedOverride_ = QStringLiteral("auto");
  nightLightOverride_ = requestedOverride_;

  const bool filterCanRun = settings.enabled && (!settings.automatic || schedule.valid);
  auto targetTemperature = settings.nightTemperature;
  auto targetBrightness = 100U;
  if (nightLightOverride_ == u"pause") {
    targetTemperature = ConfigValues::defaultNightLightDayTemperature;
  } else if (nightLightOverride_ == u"warm") {
    targetBrightness = settings.nightBrightness;
  } else if (settings.automatic) {
    if (settings.twilight)
      schedule.daylightBlend = schedule.twilightDaylight(now);
    const bool blend = settings.twilight ||
        (settings.gradual && settings.schedule.mode == ConfigValues::locationScheduleMode);
    targetTemperature = AppearanceSchedule::targetTemperature(
        schedule, settings.nightTemperature, settings.dayTemperature, blend);
    targetBrightness = schedule.brightness(now, settings.nightBrightness);
  }

  if (hyprsunsetAvailable_) {
    if (filterCanRun)
      hyprsunset_->setTransform(static_cast<int>(targetTemperature),
                                static_cast<int>(targetBrightness));
    hyprsunset_->setEnabled(filterCanRun);
    nightLightRuntimeState_ = hyprsunsetStateName(hyprsunset_->state());
    nightLightCurrentTemperature_ =
        static_cast<uint>(std::max(0, hyprsunset_->currentTemperature()));
    nightLightCurrentBrightness_ = static_cast<uint>(hyprsunset_->currentGamma());
  } else {
    if (hyprsunset_) {
      hyprsunset_->setEnabled(false);
    }
    nightLightRuntimeState_ = state_.nightLight.enabled
                                  ? QStringLiteral("unavailable")
                                  : QStringLiteral("disabled");
    nightLightCurrentTemperature_ = 0;
    nightLightCurrentBrightness_ = 0;
  }

  if (state_.nightLight.automatic &&
      !nightLightSchedule.evaluation.valid &&
      nightLightSchedule.status.startsWith(QStringLiteral("location-"))) {
    // An automatic dry schedule is still used while the display filter is
    // off. Preserve its recoverable location failure for both consumers.
    nightLightStatus_ = nightLightSchedule.status;
  } else if (!state_.nightLight.enabled) {
    nightLightStatus_ = QStringLiteral("disabled");
  } else if (!hyprsunsetAvailable_) {
    nightLightStatus_ = QStringLiteral("unavailable");
  } else if (state_.nightLight.automatic &&
             !nightLightSchedule.evaluation.valid) {
    nightLightStatus_ = nightLightSchedule.status;
  } else {
    using State = HyprsunsetController::State;
    switch (hyprsunset_->state()) {
    case State::ExternalDaemon:
      nightLightStatus_ = QStringLiteral("external-daemon");
      break;
    case State::Failed:
      nightLightStatus_ = hyprsunset_->error().isEmpty()
                              ? QStringLiteral("failed")
                              : hyprsunset_->error();
      break;
    case State::Ready:
      nightLightStatus_ =
          !state_.nightLight.automatic || nightLightSchedule.evaluation.isDark
              ? QStringLiteral("night")
              : QStringLiteral("day");
      break;
    case State::Disabled:
    case State::Probing:
    case State::Starting:
    case State::Applying:
    case State::RetryWaiting:
    case State::Stopping:
      nightLightStatus_ = QStringLiteral("applying");
      break;
    }
  }

  const auto scheduleWatchdogNeeded =
      appearanceOwnScheduleActive || nightLightScheduleActive || locationNeeded;
  if (scheduleWatchdogNeeded) {
    auto interval = qint64(60000);
    const auto considerRefresh = [&now, &interval](const QDateTime &refresh) {
      if (!refresh.isValid()) {
        return;
      }
      interval =
          std::min(interval, std::max<qint64>(1000, now.msecsTo(refresh)));
    };
    if (appearanceOwnScheduleActive) {
      considerRefresh(appearanceSchedule.evaluation.nextRefresh);
    }
    if (nightLightScheduleActive) {
      considerRefresh(nightLightSchedule.evaluation.nextRefresh);
    }
    automationTimer_.startAt(now.toMSecsSinceEpoch() + interval);
  } else {
    automationTimer_.stop();
  }

  effectiveAppearanceMode_ = resolveAppearanceMode(
      state_.appearanceMode, state_.appearanceAutomation.source,
      scheduledAppearanceMode_, desktopAppearance_ ? desktopAppearance_->mode() : QString{});
  publishRuntimeChange(
      previousEffectiveAppearanceMode, previousScheduledAppearanceMode, previousAppearanceNextTransition,
      previousAppearanceSunrise, previousAppearanceSunset,
      previousAppearanceStatus, previousNightLightRuntimeState,
      previousNightLightCurrentTemperature, previousBrightness, previousOverride,
      previousNightLightNextTransition,
      previousNightLightSunrise, previousNightLightSunset,
      previousNightLightStatus);

  runtimeReconcileInProgress_ = false;
  if (runtimeReconcilePending_) {
    QMetaObject::invokeMethod(this, &ConfigService::reconcileRuntime,
                              Qt::QueuedConnection);
  }
}

void ConfigService::publishRuntimeChange(
    const QString &previousEffectiveAppearanceMode,
    const QString &previousScheduledAppearanceMode,
    const QString &previousAppearanceNextTransition,
    const QString &previousAppearanceSunrise,
    const QString &previousAppearanceSunset,
    const QString &previousAppearanceStatus,
    const QString &previousNightLightRuntimeState,
    const uint previousNightLightCurrentTemperature,
    const uint previousBrightness, const QString &previousOverride,
    const QString &previousNightLightNextTransition,
    const QString &previousNightLightSunrise,
    const QString &previousNightLightSunset,
    const QString &previousNightLightStatus) const {
  QVariantMap changed;
  const auto addString = [&changed](const QString &name, const QString &before,
                                    const QString &after) {
    if (before != after) {
      changed.insert(name, after);
    }
  };
  addString(QStringLiteral("EffectiveAppearanceMode"),
            previousEffectiveAppearanceMode, effectiveAppearanceMode_);
  addString(QStringLiteral("ScheduledAppearanceMode"),
            previousScheduledAppearanceMode, scheduledAppearanceMode_);
  addString(QStringLiteral("AppearanceNextTransition"),
            previousAppearanceNextTransition, appearanceNextTransition_);
  addString(QStringLiteral("AppearanceSunrise"), previousAppearanceSunrise,
            appearanceSunrise_);
  addString(QStringLiteral("AppearanceSunset"), previousAppearanceSunset,
            appearanceSunset_);
  addString(QStringLiteral("AppearanceAutomationStatus"),
            previousAppearanceStatus, appearanceAutomationStatus_);
  addString(QStringLiteral("NightLightRuntimeState"),
            previousNightLightRuntimeState, nightLightRuntimeState_);
  if (previousNightLightCurrentTemperature != nightLightCurrentTemperature_) {
    changed.insert(QStringLiteral("NightLightCurrentTemperature"),
                   nightLightCurrentTemperature_);
  }
  if (previousBrightness != nightLightCurrentBrightness_)
    changed.insert(QStringLiteral("NightLightCurrentBrightness"), nightLightCurrentBrightness_);
  addString(QStringLiteral("NightLightOverride"), previousOverride, nightLightOverride_);
  addString(QStringLiteral("NightLightNextTransition"),
            previousNightLightNextTransition, nightLightNextTransition_);
  addString(QStringLiteral("NightLightSunrise"), previousNightLightSunrise,
            nightLightSunrise_);
  addString(QStringLiteral("NightLightSunset"), previousNightLightSunset,
            nightLightSunset_);
  addString(QStringLiteral("NightLightStatus"), previousNightLightStatus,
            nightLightStatus_);
  if (changed.isEmpty()) {
    return;
  }

  auto signal = QDBusMessage::createSignal(
      configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
      QStringLiteral("PropertiesChanged"));
  signal.setArguments({configInterface, changed, QStringList()});
  if (!connection_.send(signal)) {
    qWarning() << "Failed to publish appearance runtime change";
  }
  if (previousEffectiveAppearanceMode != effectiveAppearanceMode_)
    emit publicationInputsChanged();
}

void ConfigService::attemptLegacyWorkspaceRetirement() {
  if (!legacyWorkspaceRetirementAuthorized_ ||
      !legacyWorkspaceRetirementPending_) {
    return;
  }

  QString error;
  if (store_.retireLegacyWorkspaceSettings(state_, error)) {
    legacyWorkspaceRetirementPending_ = false;
    legacyWorkspaceSettings_.reset();
    legacyWorkspaceRetirementTimer_.stop();
    return;
  }

  qWarning().noquote()
      << QStringLiteral("Failed to retire migrated workspace settings: %1")
             .arg(error);
  if (!legacyWorkspaceRetirementTimer_.isActive()) {
    legacyWorkspaceRetirementTimer_.start();
  }
}

void ConfigService::reportError(const QString &name,
                                const QString &message) const {
  if (calledFromDBus()) {
    sendErrorReply(name, message);
  }
}

void ConfigService::publishChange(const ConfigState &previous) const {
  QVariantMap changed;
  if (state_.fontFamily != previous.fontFamily || state_.iconTheme != previous.iconTheme) {
    changed.insert(QStringLiteral("FontFamily"), state_.fontFamily);
    changed.insert(QStringLiteral("IconTheme"), state_.iconTheme);
  }
  if (state_.lockLogin != previous.lockLogin)
    changed.insert(QStringLiteral("LockLoginSettingsJson"), lockLoginSettingsJson());
  if (state_.idleLock != previous.idleLock)
    changed.insert(QStringLiteral("IdleLockSettingsJson"), idleLockSettingsJson());
  if (state_.timeShowSeconds != previous.timeShowSeconds)
    changed.insert(QStringLiteral("TimeShowSeconds"), state_.timeShowSeconds);
  if (state_.colors != previous.colors)
    changed.insert(QStringLiteral("ColorsJson"), colorsJson());
  if (state_.recentColors != previous.recentColors)
    changed.insert(QStringLiteral("RecentColorsJson"), recentColorsJson());
  if (state_.wallpaper != previous.wallpaper) {
    changed.insert(QStringLiteral("WallpaperJson"), wallpaperJson());
  }
  if (state_.dockEnabled != previous.dockEnabled) {
    changed.insert(QStringLiteral("DockEnabled"), state_.dockEnabled);
  }
  if (state_.notificationHistoryEnabled != previous.notificationHistoryEnabled) {
    changed.insert(QStringLiteral("NotificationHistoryEnabled"), state_.notificationHistoryEnabled);
  }
  if (state_.batteryWarningsEnabled != previous.batteryWarningsEnabled) {
    changed.insert(QStringLiteral("BatteryWarningsEnabled"), state_.batteryWarningsEnabled);
    emit batteryWarningsEnabledChanged(state_.batteryWarningsEnabled);
  }
  if (state_.preferredBluetoothAdapter != previous.preferredBluetoothAdapter)
    changed.insert(QStringLiteral("PreferredBluetoothAdapter"), state_.preferredBluetoothAdapter);
  if (state_.hideLockScreenNotifications != previous.hideLockScreenNotifications) {
    changed.insert(QStringLiteral("HideLockScreenNotifications"), state_.hideLockScreenNotifications);
  }
  if (state_.connectedFrameEnabled != previous.connectedFrameEnabled) {
    changed.insert(QStringLiteral("ConnectedFrameEnabled"), state_.connectedFrameEnabled);
  }
  if (state_.dockIconSize != previous.dockIconSize) {
    changed.insert(QStringLiteral("DockIconSize"), state_.dockIconSize);
  }
  if (state_.tray != previous.tray) {
    changed.insert(QStringLiteral("TrayVisibleLimit"), trayVisibleLimit());
    changed.insert(QStringLiteral("TrayIconSpacing"), trayIconSpacing());
    changed.insert(QStringLiteral("TrayExpansion"), trayExpansion());
    changed.insert(QStringLiteral("TrayTint"), trayTint());
    changed.insert(QStringLiteral("TrayTintStrength"), trayTintStrength());
    changed.insert(QStringLiteral("TrayOrder"), trayOrder());
    changed.insert(QStringLiteral("TrayHidden"), trayHidden());
  }
  if (state_.dockItemSpacing != previous.dockItemSpacing) {
    changed.insert(QStringLiteral("DockItemSpacing"), state_.dockItemSpacing);
  }
  if (state_.frameRailThickness != previous.frameRailThickness) {
    changed.insert(QStringLiteral("FrameRailThickness"), state_.frameRailThickness);
  }
  if (state_.frameInnerRadius != previous.frameInnerRadius) {
    changed.insert(QStringLiteral("FrameInnerRadius"), state_.frameInnerRadius);
  }
  if (state_.dockPinnedDesktopIds != previous.dockPinnedDesktopIds) {
    changed.insert(QStringLiteral("DockPins"), state_.dockPinnedDesktopIds);
    if (dockPinnedDesktopIds() != previous.dockPinnedDesktopIds.mid(0, 2))
      changed.insert(QStringLiteral("DockPinnedDesktopIds"), dockPinnedDesktopIds());
    if (dockPinnedDesktopId() != previous.dockPinnedDesktopIds.value(0))
      changed.insert(QStringLiteral("DockPinnedDesktopId"), dockPinnedDesktopId());
  }
  if (state_.standaloneBarOutput != previous.standaloneBarOutput) {
    changed.insert(QStringLiteral("StandaloneBarOutput"), state_.standaloneBarOutput);
  }
  if (state_.standaloneBarVisibilityMode != previous.standaloneBarVisibilityMode) {
    changed.insert(QStringLiteral("StandaloneBarVisibilityMode"), state_.standaloneBarVisibilityMode);
    if (standaloneBarAutoHide() != (previous.standaloneBarVisibilityMode != ConfigValues::defaultPanelVisibilityMode))
      changed.insert(QStringLiteral("StandaloneBarAutoHide"), standaloneBarAutoHide());
  }
  if (state_.standaloneDockOutput != previous.standaloneDockOutput) {
    changed.insert(QStringLiteral("StandaloneDockOutput"), state_.standaloneDockOutput);
  }
  if (state_.standaloneDockEdge != previous.standaloneDockEdge) {
    changed.insert(QStringLiteral("StandaloneDockEdge"), state_.standaloneDockEdge);
  }
  if (state_.standaloneBarEdge != previous.standaloneBarEdge)
    changed.insert(QStringLiteral("StandaloneBarEdge"), state_.standaloneBarEdge);
  if (state_.connectedFrameBarEdge != previous.connectedFrameBarEdge)
    changed.insert(QStringLiteral("ConnectedFrameBarEdge"), state_.connectedFrameBarEdge);
  if (state_.connectedFrameDockEdge != previous.connectedFrameDockEdge)
    changed.insert(QStringLiteral("ConnectedFrameDockEdge"), state_.connectedFrameDockEdge);
  if (state_.dockVisibilityMode != previous.dockVisibilityMode)
    changed.insert(QStringLiteral("DockVisibilityMode"), state_.dockVisibilityMode);
  if (state_.connectedFrameOutput != previous.connectedFrameOutput) {
    changed.insert(QStringLiteral("ConnectedFrameOutput"), state_.connectedFrameOutput);
  }
  if (state_.barAttachmentMode != previous.barAttachmentMode) {
    changed.insert(QStringLiteral("BarAttachmentMode"), state_.barAttachmentMode);
  }
  if (state_.barHeight != previous.barHeight) {
    changed.insert(QStringLiteral("BarHeight"), state_.barHeight);
  }
  if (state_.shellBorderEnabled != previous.shellBorderEnabled ||
      state_.shellBorderWidth != previous.shellBorderWidth ||
      state_.shellBorderRadius != previous.shellBorderRadius ||
      state_.syncHyprlandWindowBorders != previous.syncHyprlandWindowBorders) {
    changed.insert(QStringLiteral("ShellBorderEnabled"),
                   state_.shellBorderEnabled);
    changed.insert(QStringLiteral("ShellBorderWidth"), state_.shellBorderWidth);
    changed.insert(QStringLiteral("ShellBorderRadius"),
                   state_.shellBorderRadius);
    changed.insert(QStringLiteral("SyncHyprlandWindowBorders"),
                   state_.syncHyprlandWindowBorders);
  }
  if (state_.shellInnerSpacing != previous.shellInnerSpacing ||
      state_.shellOuterSpacing != previous.shellOuterSpacing ||
      state_.syncHyprlandWindowSpacing != previous.syncHyprlandWindowSpacing) {
    changed.insert(QStringLiteral("ShellInnerSpacing"),
                   state_.shellInnerSpacing);
    changed.insert(QStringLiteral("ShellOuterSpacing"),
                   state_.shellOuterSpacing);
    changed.insert(QStringLiteral("SyncHyprlandWindowSpacing"),
                   state_.syncHyprlandWindowSpacing);
  }
  if (state_.appearanceMode != previous.appearanceMode) {
    changed.insert(QStringLiteral("AppearanceMode"), state_.appearanceMode);
  }
  if (state_.applicationThemesEnabled != previous.applicationThemesEnabled)
    changed.insert(QStringLiteral("ApplicationThemesEnabled"), state_.applicationThemesEnabled);
  if (state_.mapProvider != previous.mapProvider)
    changed.insert(QStringLiteral("MapProvider"), state_.mapProvider);
  if (state_.controlStyle != previous.controlStyle)
    changed.insert(QStringLiteral("ControlStyle"), state_.controlStyle);
  if (state_.timeHourCycle != previous.timeHourCycle ||
      state_.timeLocale != previous.timeLocale ||
      state_.timeLeadingZero != previous.timeLeadingZero ||
      state_.timeShowPeriod != previous.timeShowPeriod) {
    changed.insert(QStringLiteral("TimeHourCycle"), state_.timeHourCycle);
    changed.insert(QStringLiteral("TimeLocale"), state_.timeLocale);
    changed.insert(QStringLiteral("TimeLeadingZero"), state_.timeLeadingZero);
    changed.insert(QStringLiteral("TimeShowPeriod"), state_.timeShowPeriod);
  }
  if (state_.appearanceAutomation != previous.appearanceAutomation) {
    const auto &automation = state_.appearanceAutomation;
    changed.insert(QStringLiteral("AppearanceAutomationSource"),
                   automation.source);
    changed.insert(QStringLiteral("AppearanceScheduleMode"),
                   automation.schedule.mode);
    changed.insert(QStringLiteral("AppearanceDarkStartMinute"),
                   automation.schedule.darkStartMinute);
    changed.insert(QStringLiteral("AppearanceLightStartMinute"),
                   automation.schedule.lightStartMinute);
    changed.insert(QStringLiteral("AppearanceLocationSource"),
                   automation.schedule.locationSource);
    changed.insert(QStringLiteral("AppearanceHasLocation"),
                   automation.schedule.hasLocation);
    changed.insert(QStringLiteral("AppearanceLatitude"),
                   automation.schedule.latitude);
    changed.insert(QStringLiteral("AppearanceLongitude"),
                   automation.schedule.longitude);
  }
  if (state_.nightLight != previous.nightLight) {
    const auto &nightLight = state_.nightLight;
    changed.insert(QStringLiteral("NightLightEnabled"), nightLight.enabled);
    changed.insert(QStringLiteral("NightLightAutomatic"), nightLight.automatic);
    changed.insert(QStringLiteral("NightLightScheduleMode"),
                   nightLight.schedule.mode);
    changed.insert(QStringLiteral("NightLightDarkStartMinute"),
                   nightLight.schedule.darkStartMinute);
    changed.insert(QStringLiteral("NightLightLightStartMinute"),
                   nightLight.schedule.lightStartMinute);
    changed.insert(QStringLiteral("NightLightLocationSource"),
                   nightLight.schedule.locationSource);
    changed.insert(QStringLiteral("NightLightHasLocation"),
                   nightLight.schedule.hasLocation);
    changed.insert(QStringLiteral("NightLightLatitude"),
                   nightLight.schedule.latitude);
    changed.insert(QStringLiteral("NightLightLongitude"),
                   nightLight.schedule.longitude);
    changed.insert(QStringLiteral("NightLightTemperature"),
                   nightLight.nightTemperature);
    changed.insert(QStringLiteral("NightLightDayTemperature"),
                   nightLight.dayTemperature);
    changed.insert(QStringLiteral("NightLightGradual"), nightLight.gradual);
    changed.insert(QStringLiteral("NightLightBrightness"), nightLight.nightBrightness);
    changed.insert(QStringLiteral("NightLightTwilight"), nightLight.twilight);
  }
  if (state_.launcherFavoriteDesktopIds !=
      previous.launcherFavoriteDesktopIds) {
    changed.insert(QStringLiteral("LauncherFavoriteDesktopIds"),
                   state_.launcherFavoriteDesktopIds);
  }
  if (state_.searchExperience != previous.searchExperience) {
    changed.insert(QStringLiteral("SearchDefaultSurfaceMode"),
                   state_.searchExperience.defaultSurfaceMode);
    changed.insert(QStringLiteral("SearchApplicationResultsEnabled"),
                   state_.searchExperience.applicationResultsEnabled);
    changed.insert(QStringLiteral("SearchWebResultsEnabled"),
                   state_.searchExperience.webResultsEnabled);
    changed.insert(QStringLiteral("SearchWebEngine"),
                   state_.searchExperience.webEngine);
  }
  if (state_.searchFilesystem != previous.searchFilesystem) {
    changed.insert(QStringLiteral("SearchFilesystemEnabled"),
                   state_.searchFilesystem.enabled);
    changed.insert(QStringLiteral("SearchFilesystemRoots"),
                   QVariant::fromValue(state_.searchFilesystem.roots));
    changed.insert(QStringLiteral("SearchFilesystemIncludeHidden"),
                   state_.searchFilesystem.includeHidden);
    changed.insert(QStringLiteral("SearchFilesystemFollowSymlinks"),
                   state_.searchFilesystem.followSymlinks);
    changed.insert(QStringLiteral("SearchFilesystemIncludeNestedMounts"),
                   state_.searchFilesystem.includeNestedMounts);
    changed.insert(QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
                   state_.searchFilesystem.allowRemoteFilesystems);
    changed.insert(
        QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
        state_.searchFilesystem.searchTextAndMarkupContents);
    changed.insert(QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
                   state_.searchFilesystem.searchSourceCodeContents);
    changed.insert(QStringLiteral("SearchFilesystemSearchDocumentContents"),
                   state_.searchFilesystem.searchDocumentContents);
    changed.insert(QStringLiteral("SearchFilesystemSearchDocumentProperties"),
                   state_.searchFilesystem.searchDocumentProperties);
    changed.insert(QStringLiteral("SearchFilesystemSearchMediaMetadata"),
                   state_.searchFilesystem.searchMediaMetadata);
    changed.insert(QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
                   state_.searchFilesystem.searchEmbeddedGpsLocation);
    changed.insert(
        QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
        state_.searchFilesystem.searchUserExtendedAttributes);
    changed.insert(
        QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
        static_cast<uint>(state_.searchFilesystem.maximumExtractedInputSize));
    changed.insert(QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
                   state_.searchFilesystem.showMatchedExcerpts);
  }
  changed.insert(QStringLiteral("Revision"),
                 QVariant::fromValue<qulonglong>(state_.revision));

  auto signal = QDBusMessage::createSignal(
      configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
      QStringLiteral("PropertiesChanged"));
  signal.setArguments({configInterface, changed, QStringList()});

  if (!connection_.send(signal)) {
    qWarning() << "Failed to publish configuration change";
  }
  emit publicationInputsChanged();
}

} // namespace HyprShelld
