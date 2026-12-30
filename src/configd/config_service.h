#pragma once

#include "config_store.h"
#include "time/wall_clock_timer.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld {

class AutomaticTimeZone;
class HourCyclePublisher;
class HyprtoolkitSync;
class GeoClueClient;
class HyprsunsetController;
class DesktopAppearanceObserver;

class ConfigService final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_PROPERTY(uint BarHeight READ barHeight)
  Q_PROPERTY(bool DockEnabled READ dockEnabled)
  Q_PROPERTY(bool NotificationHistoryEnabled READ notificationHistoryEnabled)
  Q_PROPERTY(bool BatteryWarningsEnabled READ batteryWarningsEnabled)
  Q_PROPERTY(QString PreferredBluetoothAdapter READ preferredBluetoothAdapter)
  Q_PROPERTY(bool HideLockScreenNotifications READ hideLockScreenNotifications)
  Q_PROPERTY(bool ConnectedFrameEnabled READ connectedFrameEnabled)
  Q_PROPERTY(uint DockIconSize READ dockIconSize)
  Q_PROPERTY(uint DockItemSpacing READ dockItemSpacing)
  Q_PROPERTY(uint TrayVisibleLimit READ trayVisibleLimit)
  Q_PROPERTY(uint TrayIconSpacing READ trayIconSpacing)
  Q_PROPERTY(QString TrayExpansion READ trayExpansion)
  Q_PROPERTY(QString TrayTint READ trayTint)
  Q_PROPERTY(uint TrayTintStrength READ trayTintStrength)
  Q_PROPERTY(QStringList TrayOrder READ trayOrder)
  Q_PROPERTY(QStringList TrayHidden READ trayHidden)
  Q_PROPERTY(uint FrameRailThickness READ frameRailThickness)
  Q_PROPERTY(uint FrameInnerRadius READ frameInnerRadius)
  Q_PROPERTY(bool DockPinDropSupported READ dockPinDropSupported CONSTANT)
  Q_PROPERTY(uint MaximumDockPins READ maximumDockPins CONSTANT)
  Q_PROPERTY(QStringList DockPins READ dockPins)
  Q_PROPERTY(QStringList DockPinnedDesktopIds READ dockPinnedDesktopIds)
  Q_PROPERTY(QString DockPinnedDesktopId READ dockPinnedDesktopId)
  Q_PROPERTY(QString StandaloneBarOutput READ standaloneBarOutput)
  Q_PROPERTY(bool StandaloneBarAutoHide READ standaloneBarAutoHide)
  Q_PROPERTY(QString StandaloneBarVisibilityMode READ standaloneBarVisibilityMode)
  Q_PROPERTY(QString StandaloneDockOutput READ standaloneDockOutput)
  Q_PROPERTY(QString StandaloneDockEdge READ standaloneDockEdge)
  Q_PROPERTY(QString StandaloneBarEdge READ standaloneBarEdge)
  Q_PROPERTY(QString ConnectedFrameBarEdge READ connectedFrameBarEdge)
  Q_PROPERTY(QString ConnectedFrameDockEdge READ connectedFrameDockEdge)
  Q_PROPERTY(QString DockVisibilityMode READ dockVisibilityMode)
  Q_PROPERTY(QString ConnectedFrameOutput READ connectedFrameOutput)
  Q_PROPERTY(QString BarAttachmentMode READ barAttachmentMode)
  Q_PROPERTY(bool ShellBorderEnabled READ shellBorderEnabled)
  Q_PROPERTY(uint ShellBorderWidth READ shellBorderWidth)
  Q_PROPERTY(uint ShellBorderRadius READ shellBorderRadius)
  Q_PROPERTY(bool SyncHyprlandWindowBorders READ syncHyprlandWindowBorders)
  Q_PROPERTY(uint ShellInnerSpacing READ shellInnerSpacing)
  Q_PROPERTY(uint ShellOuterSpacing READ shellOuterSpacing)
  Q_PROPERTY(bool SyncHyprlandWindowSpacing READ syncHyprlandWindowSpacing)
  Q_PROPERTY(QString AppearanceMode READ appearanceMode)
  Q_PROPERTY(bool ApplicationThemesEnabled READ applicationThemesEnabled)
  Q_PROPERTY(QString ControlStyle READ controlStyle)
  Q_PROPERTY(QString MapProvider READ mapProvider)
  Q_PROPERTY(QString TimeHourCycle READ timeHourCycle)
  Q_PROPERTY(QString TimeLocale READ timeLocale)
  Q_PROPERTY(bool TimeLeadingZero READ timeLeadingZero)
  Q_PROPERTY(bool TimeShowPeriod READ timeShowPeriod)
  Q_PROPERTY(bool TimeShowSeconds READ timeShowSeconds)
  Q_PROPERTY(QString FontFamily READ fontFamily)
  Q_PROPERTY(QString IconTheme READ iconTheme)
  Q_PROPERTY(QString LockLoginSettingsJson READ lockLoginSettingsJson)
  Q_PROPERTY(QString IdleLockSettingsJson READ idleLockSettingsJson)
  Q_PROPERTY(QString AppearanceAutomationSource READ appearanceAutomationSource)
  Q_PROPERTY(QString AppearanceScheduleMode READ appearanceScheduleMode)
  Q_PROPERTY(uint AppearanceDarkStartMinute READ appearanceDarkStartMinute)
  Q_PROPERTY(uint AppearanceLightStartMinute READ appearanceLightStartMinute)
  Q_PROPERTY(QString AppearanceLocationSource READ appearanceLocationSource)
  Q_PROPERTY(bool AppearanceHasLocation READ appearanceHasLocation)
  Q_PROPERTY(double AppearanceLatitude READ appearanceLatitude)
  Q_PROPERTY(double AppearanceLongitude READ appearanceLongitude)
  Q_PROPERTY(QString ScheduledAppearanceMode READ scheduledAppearanceMode)
  Q_PROPERTY(QString EffectiveAppearanceMode READ effectiveAppearanceMode)
  Q_PROPERTY(QString AppearanceNextTransition READ appearanceNextTransition)
  Q_PROPERTY(QString AppearanceSunrise READ appearanceSunrise)
  Q_PROPERTY(QString AppearanceSunset READ appearanceSunset)
  Q_PROPERTY(QString AppearanceAutomationStatus READ appearanceAutomationStatus)
  Q_PROPERTY(bool NightLightEnabled READ nightLightEnabled)
  Q_PROPERTY(bool NightLightAutomatic READ nightLightAutomatic)
  Q_PROPERTY(QString NightLightScheduleMode READ nightLightScheduleMode)
  Q_PROPERTY(uint NightLightDarkStartMinute READ nightLightDarkStartMinute)
  Q_PROPERTY(uint NightLightLightStartMinute READ nightLightLightStartMinute)
  Q_PROPERTY(QString NightLightLocationSource READ nightLightLocationSource)
  Q_PROPERTY(bool NightLightHasLocation READ nightLightHasLocation)
  Q_PROPERTY(double NightLightLatitude READ nightLightLatitude)
  Q_PROPERTY(double NightLightLongitude READ nightLightLongitude)
  Q_PROPERTY(uint NightLightTemperature READ nightLightTemperature)
  Q_PROPERTY(uint NightLightDayTemperature READ nightLightDayTemperature)
  Q_PROPERTY(bool NightLightGradual READ nightLightGradual)
  Q_PROPERTY(uint NightLightBrightness READ nightLightBrightness)
  Q_PROPERTY(bool NightLightTwilight READ nightLightTwilight)
  Q_PROPERTY(uint NightLightCurrentBrightness READ nightLightCurrentBrightness)
  Q_PROPERTY(QString NightLightOverride READ nightLightOverride)
  Q_PROPERTY(
      QStringList LauncherFavoriteDesktopIds READ launcherFavoriteDesktopIds)
  Q_PROPERTY(QString SearchDefaultSurfaceMode READ searchDefaultSurfaceMode)
  Q_PROPERTY(
      bool SearchApplicationResultsEnabled READ searchApplicationResultsEnabled)
  Q_PROPERTY(bool SearchWebResultsEnabled READ searchWebResultsEnabled)
  Q_PROPERTY(QString SearchWebEngine READ searchWebEngine)
  Q_PROPERTY(QString WallpaperJson READ wallpaperJson)
  Q_PROPERTY(QString ColorsJson READ colorsJson)
  Q_PROPERTY(QString RecentColorsJson READ recentColorsJson)
  Q_PROPERTY(bool SearchFilesystemEnabled READ searchFilesystemEnabled)
  Q_PROPERTY(HyprShelld::SearchFilesystemRoots SearchFilesystemRoots READ
                 searchFilesystemRoots)
  Q_PROPERTY(
      bool SearchFilesystemIncludeHidden READ searchFilesystemIncludeHidden)
  Q_PROPERTY(
      bool SearchFilesystemFollowSymlinks READ searchFilesystemFollowSymlinks)
  Q_PROPERTY(bool SearchFilesystemIncludeNestedMounts READ
                 searchFilesystemIncludeNestedMounts)
  Q_PROPERTY(bool SearchFilesystemAllowRemoteFilesystems READ
                 searchFilesystemAllowRemoteFilesystems)
  Q_PROPERTY(bool SearchFilesystemSearchTextAndMarkupContents READ
                 searchFilesystemSearchTextAndMarkupContents)
  Q_PROPERTY(bool SearchFilesystemSearchSourceCodeContents READ
                 searchFilesystemSearchSourceCodeContents)
  Q_PROPERTY(bool SearchFilesystemSearchDocumentContents READ
                 searchFilesystemSearchDocumentContents)
  Q_PROPERTY(bool SearchFilesystemSearchDocumentProperties READ
                 searchFilesystemSearchDocumentProperties)
  Q_PROPERTY(bool SearchFilesystemSearchMediaMetadata READ
                 searchFilesystemSearchMediaMetadata)
  Q_PROPERTY(bool SearchFilesystemSearchEmbeddedGpsLocation READ
                 searchFilesystemSearchEmbeddedGpsLocation)
  Q_PROPERTY(bool SearchFilesystemSearchUserExtendedAttributes READ
                 searchFilesystemSearchUserExtendedAttributes)
  Q_PROPERTY(uint SearchFilesystemMaximumExtractedInputSizeMiB READ
                 searchFilesystemMaximumExtractedInputSizeMiB)
  Q_PROPERTY(bool SearchFilesystemShowMatchedExcerpts READ
                 searchFilesystemShowMatchedExcerpts)
  Q_PROPERTY(bool HyprsunsetAvailable READ hyprsunsetAvailable)
  Q_PROPERTY(QString NightLightRuntimeState READ nightLightRuntimeState)
  Q_PROPERTY(
      uint NightLightCurrentTemperature READ nightLightCurrentTemperature)
  Q_PROPERTY(QString NightLightNextTransition READ nightLightNextTransition)
  Q_PROPERTY(QString NightLightSunrise READ nightLightSunrise)
  Q_PROPERTY(QString NightLightSunset READ nightLightSunset)
  Q_PROPERTY(QString NightLightStatus READ nightLightStatus)
  Q_PROPERTY(qulonglong Revision READ revision)
  Q_PROPERTY(QString RecoveryState READ recoveryState)

public:
  ConfigService(ConfigStore store, const ConfigLoadResult &loaded,
                QDBusConnection connection, QObject *parent = nullptr);

  [[nodiscard]] uint barHeight() const;
  [[nodiscard]] bool dockEnabled() const;
  [[nodiscard]] bool notificationHistoryEnabled() const;
  [[nodiscard]] bool batteryWarningsEnabled() const;
  [[nodiscard]] QString preferredBluetoothAdapter() const;
  [[nodiscard]] bool hideLockScreenNotifications() const;
  [[nodiscard]] bool connectedFrameEnabled() const;
  [[nodiscard]] uint dockIconSize() const;
  [[nodiscard]] uint dockItemSpacing() const;
  [[nodiscard]] uint trayVisibleLimit() const;
  [[nodiscard]] uint trayIconSpacing() const;
  [[nodiscard]] QString trayExpansion() const;
  [[nodiscard]] QString trayTint() const;
  [[nodiscard]] uint trayTintStrength() const;
  [[nodiscard]] QStringList trayOrder() const;
  [[nodiscard]] QStringList trayHidden() const;
  [[nodiscard]] uint frameRailThickness() const;
  [[nodiscard]] uint frameInnerRadius() const;
  [[nodiscard]] bool dockPinDropSupported() const { return true; }
  [[nodiscard]] uint maximumDockPins() const;
  [[nodiscard]] QStringList dockPins() const;
  [[nodiscard]] QStringList dockPinnedDesktopIds() const;
  [[nodiscard]] QString dockPinnedDesktopId() const;
  [[nodiscard]] QString standaloneBarOutput() const;
  [[nodiscard]] bool standaloneBarAutoHide() const;
  [[nodiscard]] QString standaloneBarVisibilityMode() const;
  [[nodiscard]] QString standaloneDockOutput() const;
  [[nodiscard]] QString standaloneDockEdge() const;
  [[nodiscard]] QString standaloneBarEdge() const;
  [[nodiscard]] QString connectedFrameBarEdge() const;
  [[nodiscard]] QString connectedFrameDockEdge() const;
  [[nodiscard]] QString dockVisibilityMode() const;
  [[nodiscard]] QString connectedFrameOutput() const;
  [[nodiscard]] QString barAttachmentMode() const;
  [[nodiscard]] bool shellBorderEnabled() const;
  [[nodiscard]] uint shellBorderWidth() const;
  [[nodiscard]] uint shellBorderRadius() const;
  [[nodiscard]] bool syncHyprlandWindowBorders() const;
  [[nodiscard]] uint shellInnerSpacing() const;
  [[nodiscard]] uint shellOuterSpacing() const;
  [[nodiscard]] bool syncHyprlandWindowSpacing() const;
  [[nodiscard]] QString appearanceMode() const;
  [[nodiscard]] bool applicationThemesEnabled() const;
  [[nodiscard]] QString controlStyle() const;
  [[nodiscard]] QString mapProvider() const;
  [[nodiscard]] QString timeHourCycle() const;
  [[nodiscard]] QString timeLocale() const;
  [[nodiscard]] bool timeLeadingZero() const;
  [[nodiscard]] bool timeShowPeriod() const;
  [[nodiscard]] bool timeShowSeconds() const;
  [[nodiscard]] QString fontFamily() const;
  [[nodiscard]] QString iconTheme() const;
  [[nodiscard]] QString lockLoginSettingsJson() const;
  [[nodiscard]] QString idleLockSettingsJson() const;
  [[nodiscard]] QString appearanceAutomationSource() const;
  [[nodiscard]] QString appearanceScheduleMode() const;
  [[nodiscard]] uint appearanceDarkStartMinute() const;
  [[nodiscard]] uint appearanceLightStartMinute() const;
  [[nodiscard]] QString appearanceLocationSource() const;
  [[nodiscard]] bool appearanceHasLocation() const;
  [[nodiscard]] double appearanceLatitude() const;
  [[nodiscard]] double appearanceLongitude() const;
  [[nodiscard]] QString scheduledAppearanceMode() const;
  [[nodiscard]] QString effectiveAppearanceMode() const;
  [[nodiscard]] QString appearanceNextTransition() const;
  [[nodiscard]] QString appearanceSunrise() const;
  [[nodiscard]] QString appearanceSunset() const;
  [[nodiscard]] QString appearanceAutomationStatus() const;
  [[nodiscard]] bool nightLightEnabled() const;
  [[nodiscard]] bool nightLightAutomatic() const;
  [[nodiscard]] QString nightLightScheduleMode() const;
  [[nodiscard]] uint nightLightDarkStartMinute() const;
  [[nodiscard]] uint nightLightLightStartMinute() const;
  [[nodiscard]] QString nightLightLocationSource() const;
  [[nodiscard]] bool nightLightHasLocation() const;
  [[nodiscard]] double nightLightLatitude() const;
  [[nodiscard]] double nightLightLongitude() const;
  [[nodiscard]] uint nightLightTemperature() const;
  [[nodiscard]] uint nightLightDayTemperature() const;
  [[nodiscard]] bool nightLightGradual() const;
  [[nodiscard]] uint nightLightBrightness() const { return state_.nightLight.nightBrightness; }
  [[nodiscard]] bool nightLightTwilight() const { return state_.nightLight.twilight; }
  [[nodiscard]] uint nightLightCurrentBrightness() const { return nightLightCurrentBrightness_; }
  [[nodiscard]] QString nightLightOverride() const { return nightLightOverride_; }
  [[nodiscard]] QStringList launcherFavoriteDesktopIds() const;
  [[nodiscard]] QString searchDefaultSurfaceMode() const;
  [[nodiscard]] bool searchApplicationResultsEnabled() const;
  [[nodiscard]] bool searchWebResultsEnabled() const;
  [[nodiscard]] QString searchWebEngine() const;
  [[nodiscard]] QString wallpaperJson() const;
  [[nodiscard]] QString colorsJson() const;
  [[nodiscard]] QString recentColorsJson() const;
  [[nodiscard]] bool searchFilesystemEnabled() const;
  [[nodiscard]] SearchFilesystemRoots searchFilesystemRoots() const;
  [[nodiscard]] bool searchFilesystemIncludeHidden() const;
  [[nodiscard]] bool searchFilesystemFollowSymlinks() const;
  [[nodiscard]] bool searchFilesystemIncludeNestedMounts() const;
  [[nodiscard]] bool searchFilesystemAllowRemoteFilesystems() const;
  [[nodiscard]] bool searchFilesystemSearchTextAndMarkupContents() const;
  [[nodiscard]] bool searchFilesystemSearchSourceCodeContents() const;
  [[nodiscard]] bool searchFilesystemSearchDocumentContents() const;
  [[nodiscard]] bool searchFilesystemSearchDocumentProperties() const;
  [[nodiscard]] bool searchFilesystemSearchMediaMetadata() const;
  [[nodiscard]] bool searchFilesystemSearchEmbeddedGpsLocation() const;
  [[nodiscard]] bool searchFilesystemSearchUserExtendedAttributes() const;
  [[nodiscard]] uint searchFilesystemMaximumExtractedInputSizeMiB() const;
  [[nodiscard]] bool searchFilesystemShowMatchedExcerpts() const;
  [[nodiscard]] bool hyprsunsetAvailable() const;
  [[nodiscard]] QString nightLightRuntimeState() const;
  [[nodiscard]] uint nightLightCurrentTemperature() const;
  [[nodiscard]] QString nightLightNextTransition() const;
  [[nodiscard]] QString nightLightSunrise() const;
  [[nodiscard]] QString nightLightSunset() const;
  [[nodiscard]] QString nightLightStatus() const;
  [[nodiscard]] qulonglong revision() const;
  [[nodiscard]] QString recoveryState() const;
  [[nodiscard]] const ConfigState &publicationInputs() const { return state_; }

  void authorizeLegacyWorkspaceRetirement();
  void attachAppearanceRuntime(GeoClueClient *geoClue,
                               HyprsunsetController *hyprsunset,
                               AutomaticTimeZone *timeZone = nullptr);
  void attachDesktopAppearance(DesktopAppearanceObserver *observer);
  void startHyprtoolkitSync(const QString &path);

signals:
  void publicationInputsChanged() const;
  void batteryWarningsEnabledChanged(bool enabled) const;
  void TimeZoneStatusChanged();
  void TimeFormatSharingStatusChanged();
  void HyprtoolkitStatusChanged();

public slots:
  qulonglong SetBarHeight(uint height);
  qulonglong ResetBarHeight();
  qulonglong SetDockEnabled(bool enabled);
  qulonglong ResetDockEnabled();
  qulonglong SetNotificationHistoryEnabled(bool enabled);
  qulonglong ResetNotificationHistoryEnabled();
  qulonglong SetBatteryWarningsEnabled(bool enabled);
  qulonglong SetPreferredBluetoothAdapter(const QString &address);
  qulonglong ResetBatteryWarningsEnabled();
  qulonglong SetHideLockScreenNotifications(bool enabled);
  qulonglong ResetHideLockScreenNotifications();
  qulonglong SetConnectedFrameEnabled(bool enabled);
  qulonglong ResetConnectedFrameEnabled();
  qulonglong SetDockIconSize(uint size);
  qulonglong ResetDockIconSize();
  qulonglong SetDockItemSpacing(uint spacing);
  qulonglong ResetDockItemSpacing();
  qulonglong SetTrayAppearance(uint limit, uint spacing, const QString &expansion,
                               const QString &tint, uint strength);
  qulonglong SetTrayOrganization(const QStringList &order, const QStringList &hidden,
                                 const QStringList &expectedOrder, const QStringList &expectedHidden);
  qulonglong ResetTrayPreferences();
  qulonglong SetFrameRailThickness(uint thickness);
  qulonglong ResetFrameRailThickness();
  qulonglong SetFrameInnerRadius(uint radius);
  qulonglong ResetFrameInnerRadius();
  qulonglong AddDockPin(const QString &desktopId);
  qulonglong RemoveDockPin(const QString &desktopId);
  qulonglong MoveDockPinTo(const QString &desktopId, const QString &targetId,
                           const QStringList &expectedPins);
  qulonglong MoveDockPinBefore(const QString &desktopId, const QString &beforeId);
  qulonglong ReplaceDockPin(const QString &oldId, const QString &newId);
  qulonglong SetDockPinnedDesktopId(const QString &desktopId);
  qulonglong SetStandaloneBarOutput(const QString &output);
  qulonglong SetStandaloneBarAutoHide(bool enabled);
  qulonglong SetStandaloneBarVisibilityMode(const QString &mode);
  qulonglong SetStandaloneDockOutput(const QString &output);
  qulonglong SetStandaloneDockEdge(const QString &edge);
  qulonglong SetStandaloneBarEdge(const QString &edge);
  qulonglong SetConnectedFrameBarEdge(const QString &edge);
  qulonglong SetConnectedFrameDockEdge(const QString &edge);
  qulonglong SetDockVisibilityMode(const QString &mode);
  qulonglong SetConnectedFrameOutput(const QString &output);
  qulonglong SetBarAttachmentMode(const QString &mode);
  qulonglong ResetBarAttachmentMode();
  qulonglong SetSharedBorder(bool enabled, uint width, uint radius,
                             bool syncHyprlandWindowBorders);
  qulonglong ResetSharedBorder();
  qulonglong SetSharedSpacing(uint inner, uint outer,
                              bool syncHyprlandWindowSpacing);
  qulonglong ResetSharedSpacing();
  qulonglong SetAppearanceMode(const QString &mode);
  qulonglong ResetAppearanceMode();
  qulonglong SetApplicationThemesEnabled(bool enabled, qulonglong expectedRevision);
  qulonglong SetControlStyle(const QString &style);
  qulonglong ResetControlStyle();
  qulonglong SetMapProvider(const QString &provider, qulonglong expectedRevision);
  qulonglong ResetMapProvider(qulonglong expectedRevision);
  qulonglong SetTimePreferences(const QString &hourCycle, const QString &localeName,
                               bool leadingZero, bool showPeriod);
  QVariantMap GetTimeZoneStatus();
  qulonglong SetAutomaticTimeZone(bool enabled);
  qulonglong RetryAutomaticTimeZone();
  QVariantMap GetTimeFormatSharingStatus();
  QVariantMap GetHyprtoolkitStatus();
  QString SetHyprtoolkitSync(bool enabled, const QString &token);
  qulonglong SetTimeFormatSharing(bool enabled);
  qulonglong RetryTimeFormatSharing();
  qulonglong ResetTimePreferences();
  qulonglong SetTimeShowSeconds(bool showSeconds);
  qulonglong SetSharedTypography(const QString &fontFamily, const QString &iconTheme,
                                 qulonglong expectedRevision);
  qulonglong ResetSharedTypography(qulonglong expectedRevision);
  qulonglong SetLockLoginSettings(const QString &json, qulonglong expectedRevision);
  qulonglong ResetLockLoginSettings(qulonglong expectedRevision);
  qulonglong SetIdleLockSettings(const QString &json, qulonglong expectedRevision);
  qulonglong ResetIdleLockSettings(qulonglong expectedRevision);
  qulonglong
  SetAppearanceAutomation(const QString &source, const QString &scheduleMode,
                          uint darkStartMinute, uint lightStartMinute,
                          const QString &locationSource, bool hasLocation,
                          double latitude, double longitude);
  qulonglong ResetAppearanceAutomation();
  qulonglong SetNightLightSettings(bool enabled, bool automatic,
                                   const QString &scheduleMode,
                                   uint darkStartMinute, uint lightStartMinute,
                                   const QString &locationSource,
                                   bool hasLocation, double latitude,
                                   double longitude, uint nightTemperature,
                                   uint dayTemperature, bool gradual);
  qulonglong ResetNightLightSettings();
  qulonglong ApplySunsetRoutine();
  qulonglong SetNightLightEnabled(bool enabled);
  qulonglong SetNightLightTemperature(uint temperature);
  qulonglong SetNightLightDimming(uint brightness);
  qulonglong SetNightLightTwilight(bool twilight);
  qulonglong SetNightLightOverride(const QString &mode);
  qulonglong RetryLocation();
  qulonglong
  SetLauncherFavoriteDesktopIds(const QStringList &favoriteDesktopIds);
  qulonglong ResetLauncherFavoriteDesktopIds();
  qulonglong SetSearchExperience(const QString &defaultSurfaceMode,
                                 bool applicationResultsEnabled,
                                 bool webResultsEnabled,
                                 const QString &webEngine);
  qulonglong ResetSearchExperience();
  qulonglong SetSearchFilesystem(bool enabled,
                                 const SearchFilesystemRoots &roots,
                                 bool includeHidden, bool followSymlinks,
                                 bool includeNestedMounts,
                                 bool allowRemoteFilesystems);
  qulonglong SetSearchFilesystemIndexing(
      bool searchTextAndMarkupContents, bool searchSourceCodeContents,
      bool searchDocumentContents, bool searchDocumentProperties,
      bool searchMediaMetadata, bool searchEmbeddedGpsLocation,
      bool searchUserExtendedAttributes, uint maximumExtractedInputSizeMiB,
      bool showMatchedExcerpts);
  qulonglong ResetSearchFilesystem();
  qulonglong SetWallpaper(const QString &json, qulonglong expectedRevision);
  qulonglong ResetWallpaper(qulonglong expectedRevision);
  qulonglong SetColors(const QString &json, qulonglong expectedRevision);
  qulonglong ResetColors(qulonglong expectedRevision);
  qulonglong RecordRecentColor(const QString &valueJson,
                               qulonglong expectedRevision);

private:
  qulonglong setBarHeight(uint height);
  qulonglong setSharedBorder(bool enabled, uint width, uint radius,
                             bool syncHyprlandWindowBorders);
  qulonglong setSharedSpacing(uint inner, uint outer,
                              bool syncHyprlandWindowSpacing);
  qulonglong setAppearanceMode(const QString &mode);
  qulonglong setTimePreferences(const QString &hourCycle, const QString &localeName,
                                bool leadingZero, bool showPeriod, bool showSeconds);
  qulonglong persistSharedPreferences(ConfigState next);
  qulonglong setPanelEdge(const QString &edge, bool bar, bool framed);
  qulonglong
  setAppearanceAutomation(const AppearanceAutomationConfig &automation);
  qulonglong setNightLightSettings(const NightLightConfig &nightLight,
                                   bool linkAppearance = false);
  qulonglong
  setLauncherFavoriteDesktopIds(const QStringList &favoriteDesktopIds);
  qulonglong setSearchExperience(const SearchExperienceConfig &experience);
  qulonglong setSearchFilesystem(const SearchFilesystemConfig &filesystem);
  [[nodiscard]] bool validateSchedule(const ScheduleConfig &schedule,
                                      QString &message) const;
  void reconcileRuntime();
  [[nodiscard]] bool geoClueNeeded() const;
  void publishRuntimeChange(const QString &previousEffectiveAppearanceMode,
                            const QString &previousScheduledAppearanceMode,
                            const QString &previousAppearanceNextTransition,
                            const QString &previousAppearanceSunrise,
                            const QString &previousAppearanceSunset,
                            const QString &previousAppearanceStatus,
                            const QString &previousNightLightRuntimeState,
                            uint previousNightLightCurrentTemperature,
                            uint previousBrightness,
                            const QString &previousOverride,
                            const QString &previousNightLightNextTransition,
                            const QString &previousNightLightSunrise,
                            const QString &previousNightLightSunset,
                            const QString &previousNightLightStatus) const;
  void attemptLegacyWorkspaceRetirement();
  bool validateDockPin(const QString &desktopId) const;
  void reportError(const QString &name, const QString &message) const;
  void publishChange(const ConfigState &previous) const;

  ConfigStore store_;
  ConfigState state_;
  QString recoveryState_;
  QDBusConnection connection_;
  std::optional<LegacyWorkspaceSettings> legacyWorkspaceSettings_;
  bool legacyWorkspaceRetirementPending_ = false;
  bool legacyWorkspaceRetirementAuthorized_ = false;
  QTimer legacyWorkspaceRetirementTimer_;
  WallClockTimer automationTimer_;
  QPointer<GeoClueClient> geoClue_;
  QPointer<AutomaticTimeZone> automaticTimeZone_;
  HourCyclePublisher *hourPublisher_;
  HyprtoolkitSync *hyprtoolkit_ = nullptr;
  QPointer<HyprsunsetController> hyprsunset_;
  QPointer<DesktopAppearanceObserver> desktopAppearance_;
  QString effectiveAppearanceMode_ = QStringLiteral("dark");
  QString scheduledAppearanceMode_ = QStringLiteral("system");
  QString appearanceNextTransition_;
  QString appearanceSunrise_;
  QString appearanceSunset_;
  QString appearanceAutomationStatus_ = QStringLiteral("desktop");
  bool hyprsunsetAvailable_ = false;
  QString nightLightRuntimeState_ = QStringLiteral("disabled");
  uint nightLightCurrentTemperature_ = 0;
  uint nightLightCurrentBrightness_ = 0;
  QString nightLightOverride_ = QStringLiteral("auto");
  QString requestedOverride_ = QStringLiteral("auto");
  QDateTime overrideUntil_;
  bool overrideStartedDark_ = false;
  bool scheduledNight_ = false;
  QString nightLightNextTransition_;
  QString nightLightSunrise_;
  QString nightLightSunset_;
  QString nightLightStatus_ = QStringLiteral("disabled");
  bool runtimeReconcileInProgress_ = false;
  bool runtimeReconcilePending_ = false;
};

} // namespace HyprShelld
