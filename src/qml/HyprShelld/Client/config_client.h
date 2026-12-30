#pragma once

#include <QDBusConnection>
#include <QDBusPendingCall>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class OrgHyprshelldConfig1Interface;
class QDBusServiceWatcher;

namespace HyprShelld {

class ConfigClient final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool available READ available NOTIFY availableChanged)
  Q_PROPERTY(bool initialSnapshotPending READ initialSnapshotPending NOTIFY initialSnapshotPendingChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(QVariantMap wallpaperSettings READ wallpaperSettings NOTIFY wallpaperSettingsChanged)
  Q_PROPERTY(bool wallpaperSupported READ wallpaperSupported NOTIFY wallpaperSettingsChanged)
  Q_PROPERTY(bool wallpaperRotationSupported READ wallpaperRotationSupported NOTIFY wallpaperSettingsChanged)
  Q_PROPERTY(QVariantMap colorsSettings READ colorsSettings NOTIFY colorsSettingsChanged)
  Q_PROPERTY(bool colorsSupported READ colorsSupported NOTIFY colorsSettingsChanged)
  Q_PROPERTY(QVariantList recentColors READ recentColors NOTIFY recentColorsChanged)
  Q_PROPERTY(uint barHeight READ barHeight NOTIFY barHeightChanged)
  Q_PROPERTY(bool dockEnabled READ dockEnabled NOTIFY dockEnabledChanged)
  Q_PROPERTY(bool dockSupported READ dockSupported NOTIFY dockSupportChanged)
  Q_PROPERTY(bool notificationHistoryEnabled READ notificationHistoryEnabled NOTIFY notificationHistoryEnabledChanged)
  Q_PROPERTY(bool notificationHistorySupported READ notificationHistorySupported NOTIFY notificationHistorySupportChanged)
  Q_PROPERTY(bool batteryWarningsEnabled READ batteryWarningsEnabled NOTIFY batteryWarningsEnabledChanged)
  Q_PROPERTY(QString preferredBluetoothAdapter READ preferredBluetoothAdapter NOTIFY preferredBluetoothAdapterChanged)
  Q_PROPERTY(bool preferredBluetoothAdapterSupported READ preferredBluetoothAdapterSupported NOTIFY preferredBluetoothAdapterSupportChanged)
  Q_PROPERTY(bool batteryWarningsSupported READ batteryWarningsSupported NOTIFY batteryWarningsSupportChanged)
  Q_PROPERTY(bool hideLockScreenNotifications READ hideLockScreenNotifications NOTIFY lockNotificationPrivacyChanged)
  Q_PROPERTY(bool lockNotificationPrivacySupported READ lockNotificationPrivacySupported NOTIFY lockNotificationPrivacyChanged)
  Q_PROPERTY(bool connectedFrameEnabled READ connectedFrameEnabled NOTIFY connectedFrameEnabledChanged)
  Q_PROPERTY(bool connectedFrameSupported READ connectedFrameSupported NOTIFY connectedFrameSupportChanged)
  Q_PROPERTY(uint dockIconSize READ dockIconSize NOTIFY dockIconSizeChanged)
  Q_PROPERTY(bool dockIconSizeSupported READ dockIconSizeSupported NOTIFY dockIconSizeSupportedChanged)
  Q_PROPERTY(uint minimumDockIconSize READ minimumDockIconSize CONSTANT)
  Q_PROPERTY(uint maximumDockIconSize READ maximumDockIconSize CONSTANT)
  Q_PROPERTY(uint defaultDockIconSize READ defaultDockIconSize CONSTANT)
  Q_PROPERTY(uint dockItemSpacing READ dockItemSpacing NOTIFY dockItemSpacingChanged)
  Q_PROPERTY(bool dockItemSpacingSupported READ dockItemSpacingSupported NOTIFY dockItemSpacingSupportedChanged)
  Q_PROPERTY(uint minimumDockItemSpacing READ minimumDockItemSpacing CONSTANT)
  Q_PROPERTY(uint maximumDockItemSpacing READ maximumDockItemSpacing CONSTANT)
  Q_PROPERTY(uint defaultDockItemSpacing READ defaultDockItemSpacing CONSTANT)
  Q_PROPERTY(QVariantMap trayPreferences READ trayPreferences NOTIFY trayPreferencesChanged)
  Q_PROPERTY(bool trayPreferencesSupported READ trayPreferencesSupported NOTIFY trayPreferencesSupportedChanged)
  Q_PROPERTY(uint frameRailThickness READ frameRailThickness NOTIFY frameRailThicknessChanged)
  Q_PROPERTY(bool frameRailThicknessSupported READ frameRailThicknessSupported NOTIFY frameRailThicknessSupportChanged)
  Q_PROPERTY(uint minimumFrameRailThickness READ minimumFrameRailThickness CONSTANT)
  Q_PROPERTY(uint maximumFrameRailThickness READ maximumFrameRailThickness CONSTANT)
  Q_PROPERTY(uint defaultFrameRailThickness READ defaultFrameRailThickness CONSTANT)
  Q_PROPERTY(uint frameInnerRadius READ frameInnerRadius NOTIFY frameInnerRadiusChanged)
  Q_PROPERTY(bool frameInnerRadiusSupported READ frameInnerRadiusSupported NOTIFY frameInnerRadiusSupportChanged)
  Q_PROPERTY(uint minimumFrameInnerRadius READ minimumFrameInnerRadius CONSTANT)
  Q_PROPERTY(uint maximumFrameInnerRadius READ maximumFrameInnerRadius CONSTANT)
  Q_PROPERTY(uint defaultFrameInnerRadius READ defaultFrameInnerRadius CONSTANT)
  Q_PROPERTY(QStringList dockPinnedDesktopIds READ dockPinnedDesktopIds NOTIFY dockPinnedDesktopIdsChanged)
  Q_PROPERTY(uint maximumDockPins READ maximumDockPins NOTIFY dockPinCapabilitiesChanged)
  Q_PROPERTY(bool dockPinDropSupported READ dockPinDropSupported NOTIFY dockPinCapabilitiesChanged)
  Q_PROPERTY(bool dockPinReorderSupported READ dockPinReorderSupported NOTIFY dockPinCapabilitiesChanged)
  Q_PROPERTY(bool dockPinsSupported READ dockPinsSupported NOTIFY dockPinsSupportChanged)
  Q_PROPERTY(QString dockPinnedDesktopId READ dockPinnedDesktopId NOTIFY dockPinnedDesktopIdChanged)
  Q_PROPERTY(bool dockPinSupported READ dockPinSupported NOTIFY dockPinSupportChanged)
  Q_PROPERTY(QString standaloneBarOutput READ standaloneBarOutput NOTIFY standaloneBarOutputChanged)
  Q_PROPERTY(bool standaloneBarOutputSupported READ standaloneBarOutputSupported NOTIFY standaloneBarOutputSupportChanged)
  Q_PROPERTY(QString standaloneDockOutput READ standaloneDockOutput NOTIFY standaloneDockOutputChanged)
  Q_PROPERTY(bool standaloneDockOutputSupported READ standaloneDockOutputSupported NOTIFY standaloneDockOutputSupportChanged)
  Q_PROPERTY(QString standaloneDockEdge READ standaloneDockEdge NOTIFY standaloneDockEdgeChanged)
  Q_PROPERTY(bool standaloneDockEdgeSupported READ standaloneDockEdgeSupported NOTIFY standaloneDockEdgeSupportChanged)
  Q_PROPERTY(QString standaloneBarEdge READ standaloneBarEdge NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool standaloneBarEdgeSupported READ standaloneBarEdgeSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(QString connectedFrameBarEdge READ connectedFrameBarEdge NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool connectedFrameBarEdgeSupported READ connectedFrameBarEdgeSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(QString connectedFrameDockEdge READ connectedFrameDockEdge NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool connectedFrameDockEdgeSupported READ connectedFrameDockEdgeSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool standaloneBarAutoHide READ standaloneBarAutoHide NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool standaloneBarAutoHideSupported READ standaloneBarAutoHideSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(QString standaloneBarVisibilityMode READ standaloneBarVisibilityMode NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool standaloneBarVisibilityModeSupported READ standaloneBarVisibilityModeSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(QString dockVisibilityMode READ dockVisibilityMode NOTIFY panelPreferencesChanged)
  Q_PROPERTY(bool dockVisibilityModeSupported READ dockVisibilityModeSupported NOTIFY panelPreferencesChanged)
  Q_PROPERTY(QString connectedFrameOutput READ connectedFrameOutput NOTIFY connectedFrameOutputChanged)
  Q_PROPERTY(bool connectedFrameOutputSupported READ connectedFrameOutputSupported NOTIFY connectedFrameOutputSupportChanged)
  Q_PROPERTY(QString barAttachmentMode READ barAttachmentMode NOTIFY barAttachmentModeChanged)
  Q_PROPERTY(bool barAttachmentModeSupported READ barAttachmentModeSupported NOTIFY barAttachmentModeSupportChanged)
  Q_PROPERTY(bool shellBorderEnabled READ shellBorderEnabled NOTIFY
                 sharedBorderChanged)
  Q_PROPERTY(
      uint shellBorderWidth READ shellBorderWidth NOTIFY sharedBorderChanged)
  Q_PROPERTY(
      uint shellBorderRadius READ shellBorderRadius NOTIFY sharedBorderChanged)
  Q_PROPERTY(bool syncHyprlandWindowBorders READ syncHyprlandWindowBorders
                 NOTIFY sharedBorderChanged)
  Q_PROPERTY(
      uint shellInnerSpacing READ shellInnerSpacing NOTIFY sharedSpacingChanged)
  Q_PROPERTY(
      uint shellOuterSpacing READ shellOuterSpacing NOTIFY sharedSpacingChanged)
  Q_PROPERTY(bool syncHyprlandWindowSpacing READ syncHyprlandWindowSpacing
                 NOTIFY sharedSpacingChanged)
  Q_PROPERTY(
      QString appearanceMode READ appearanceMode NOTIFY appearanceModeChanged)
  Q_PROPERTY(bool applicationThemesEnabled READ applicationThemesEnabled NOTIFY applicationThemesEnabledChanged)
  Q_PROPERTY(bool applicationThemesSupported READ applicationThemesSupported NOTIFY applicationThemesSupportedChanged)
  Q_PROPERTY(QString controlStyle READ controlStyle NOTIFY controlStyleChanged)
  Q_PROPERTY(QString mapProvider READ mapProvider NOTIFY mapProviderChanged)
  Q_PROPERTY(bool controlStyleSupported READ controlStyleSupported NOTIFY controlStyleSupportedChanged)
  Q_PROPERTY(bool mapProviderSupported READ mapProviderSupported NOTIFY mapProviderSupportedChanged)
  Q_PROPERTY(QString timeHourCycle READ timeHourCycle NOTIFY timePreferencesChanged)
  Q_PROPERTY(QString timeLocale READ timeLocale NOTIFY timePreferencesChanged)
  Q_PROPERTY(bool timeLeadingZero READ timeLeadingZero NOTIFY timePreferencesChanged)
  Q_PROPERTY(bool timeShowPeriod READ timeShowPeriod NOTIFY timePreferencesChanged)
  Q_PROPERTY(bool timeShowSeconds READ timeShowSeconds NOTIFY timePreferencesChanged)
  Q_PROPERTY(bool timeShowSecondsSupported READ timeShowSecondsSupported NOTIFY timePreferencesChanged)
  Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY sharedTypographyChanged)
  Q_PROPERTY(QString iconTheme READ iconTheme NOTIFY sharedTypographyChanged)
  Q_PROPERTY(bool sharedTypographySupported READ sharedTypographySupported NOTIFY sharedTypographyChanged)
  Q_PROPERTY(QVariantMap lockLoginSettings READ lockLoginSettings NOTIFY lockLoginSettingsChanged)
  Q_PROPERTY(bool lockLoginSettingsSupported READ lockLoginSettingsSupported NOTIFY lockLoginSettingsChanged)
  Q_PROPERTY(QVariantMap idleLockSettings READ idleLockSettings NOTIFY idleLockSettingsChanged)
  Q_PROPERTY(bool idleLockSettingsSupported READ idleLockSettingsSupported NOTIFY idleLockSettingsChanged)
  Q_PROPERTY(bool timePreferencesSupported READ timePreferencesSupported NOTIFY timePreferencesChanged)
  Q_PROPERTY(bool timePreferencesReady READ timePreferencesReady NOTIFY timePreferencesChanged)
  Q_PROPERTY(QString appearanceAutomationSource READ appearanceAutomationSource
                 NOTIFY appearanceAutomationChanged)
  Q_PROPERTY(QString appearanceScheduleMode READ appearanceScheduleMode NOTIFY
                 appearanceAutomationChanged)
  Q_PROPERTY(uint appearanceDarkStartMinute READ appearanceDarkStartMinute
                 NOTIFY appearanceAutomationChanged)
  Q_PROPERTY(uint appearanceLightStartMinute READ appearanceLightStartMinute
                 NOTIFY appearanceAutomationChanged)
  Q_PROPERTY(QString appearanceLocationSource READ appearanceLocationSource
                 NOTIFY appearanceAutomationChanged)
  Q_PROPERTY(bool appearanceHasLocation READ appearanceHasLocation NOTIFY
                 appearanceAutomationChanged)
  Q_PROPERTY(double appearanceLatitude READ appearanceLatitude NOTIFY
                 appearanceAutomationChanged)
  Q_PROPERTY(double appearanceLongitude READ appearanceLongitude NOTIFY
                 appearanceAutomationChanged)
  Q_PROPERTY(QString scheduledAppearanceMode READ scheduledAppearanceMode NOTIFY
                 appearanceRuntimeChanged)
  Q_PROPERTY(QString effectiveAppearanceMode READ effectiveAppearanceMode NOTIFY effectiveAppearanceModeChanged)
  Q_PROPERTY(bool effectiveAppearanceSupported READ effectiveAppearanceSupported NOTIFY effectiveAppearanceModeChanged)
  Q_PROPERTY(QString appearanceNextTransition READ appearanceNextTransition
                 NOTIFY appearanceRuntimeChanged)
  Q_PROPERTY(QString appearanceSunrise READ appearanceSunrise NOTIFY
                 appearanceRuntimeChanged)
  Q_PROPERTY(QString appearanceSunset READ appearanceSunset NOTIFY
                 appearanceRuntimeChanged)
  Q_PROPERTY(QString appearanceAutomationStatus READ appearanceAutomationStatus
                 NOTIFY appearanceRuntimeChanged)
  Q_PROPERTY(
      bool nightLightEnabled READ nightLightEnabled NOTIFY nightLightChanged)
  Q_PROPERTY(bool nightLightAutomatic READ nightLightAutomatic NOTIFY
                 nightLightChanged)
  Q_PROPERTY(QString nightLightScheduleMode READ nightLightScheduleMode NOTIFY
                 nightLightChanged)
  Q_PROPERTY(uint nightLightDarkStartMinute READ nightLightDarkStartMinute
                 NOTIFY nightLightChanged)
  Q_PROPERTY(uint nightLightLightStartMinute READ nightLightLightStartMinute
                 NOTIFY nightLightChanged)
  Q_PROPERTY(QString nightLightLocationSource READ nightLightLocationSource
                 NOTIFY nightLightChanged)
  Q_PROPERTY(bool nightLightHasLocation READ nightLightHasLocation NOTIFY
                 nightLightChanged)
  Q_PROPERTY(double nightLightLatitude READ nightLightLatitude NOTIFY
                 nightLightChanged)
  Q_PROPERTY(double nightLightLongitude READ nightLightLongitude NOTIFY
                 nightLightChanged)
  Q_PROPERTY(uint nightLightTemperature READ nightLightTemperature NOTIFY
                 nightLightChanged)
  Q_PROPERTY(uint nightLightDayTemperature READ nightLightDayTemperature NOTIFY
                 nightLightChanged)
  Q_PROPERTY(
      bool nightLightGradual READ nightLightGradual NOTIFY nightLightChanged)
  Q_PROPERTY(bool nightLightRoutineSupported READ nightLightRoutineSupported
                 NOTIFY nightLightRoutineSupportedChanged)
  Q_PROPERTY(uint nightLightBrightness READ nightLightBrightness NOTIFY
                 nightLightChanged)
  Q_PROPERTY(bool nightLightTwilight READ nightLightTwilight NOTIFY
                 nightLightChanged)
  Q_PROPERTY(QStringList launcherFavoriteDesktopIds READ
                 launcherFavoriteDesktopIds NOTIFY launcherFavoritesChanged)
  Q_PROPERTY(QString searchDefaultSurfaceMode READ searchDefaultSurfaceMode
                 NOTIFY searchExperienceChanged)
  Q_PROPERTY(bool searchApplicationResultsEnabled READ
                 searchApplicationResultsEnabled NOTIFY searchExperienceChanged)
  Q_PROPERTY(bool searchWebResultsEnabled READ searchWebResultsEnabled NOTIFY
                 searchExperienceChanged)
  Q_PROPERTY(QString searchWebEngine READ searchWebEngine NOTIFY
                 searchExperienceChanged)
  Q_PROPERTY(bool searchFilesystemEnabled READ searchFilesystemEnabled NOTIFY
                 searchFilesystemChanged)
  Q_PROPERTY(QVariantList searchFilesystemRoots READ searchFilesystemRoots
                 NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemIncludeHidden READ
                 searchFilesystemIncludeHidden NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemFollowSymlinks READ
                 searchFilesystemFollowSymlinks NOTIFY searchFilesystemChanged)
  Q_PROPERTY(
      bool searchFilesystemIncludeNestedMounts READ
          searchFilesystemIncludeNestedMounts NOTIFY searchFilesystemChanged)
  Q_PROPERTY(
      bool searchFilesystemAllowRemoteFilesystems READ
          searchFilesystemAllowRemoteFilesystems NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemSearchTextAndMarkupContents READ
                 searchFilesystemSearchTextAndMarkupContents NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemSearchSourceCodeContents READ
                 searchFilesystemSearchSourceCodeContents NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(
      bool searchFilesystemSearchDocumentContents READ
          searchFilesystemSearchDocumentContents NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemSearchDocumentProperties READ
                 searchFilesystemSearchDocumentProperties NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(
      bool searchFilesystemSearchMediaMetadata READ
          searchFilesystemSearchMediaMetadata NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemSearchEmbeddedGpsLocation READ
                 searchFilesystemSearchEmbeddedGpsLocation NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(bool searchFilesystemSearchUserExtendedAttributes READ
                 searchFilesystemSearchUserExtendedAttributes NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(uint searchFilesystemMaximumExtractedInputSizeMiB READ
                 searchFilesystemMaximumExtractedInputSizeMiB NOTIFY
                     searchFilesystemChanged)
  Q_PROPERTY(
      bool searchFilesystemShowMatchedExcerpts READ
          searchFilesystemShowMatchedExcerpts NOTIFY searchFilesystemChanged)
  Q_PROPERTY(bool hyprsunsetAvailable READ hyprsunsetAvailable NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightRuntimeState READ nightLightRuntimeState NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(uint nightLightCurrentTemperature READ nightLightCurrentTemperature
                 NOTIFY nightLightRuntimeChanged)
  Q_PROPERTY(uint nightLightCurrentBrightness READ nightLightCurrentBrightness
                 NOTIFY nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightOverride READ nightLightOverride NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightNextTransition READ nightLightNextTransition
                 NOTIFY nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightSunrise READ nightLightSunrise NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightSunset READ nightLightSunset NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(QString nightLightStatus READ nightLightStatus NOTIFY
                 nightLightRuntimeChanged)
  Q_PROPERTY(qulonglong revision READ revision NOTIFY revisionChanged)
  Q_PROPERTY(QString revisionToken READ revisionToken NOTIFY revisionChanged)
  Q_PROPERTY(
      QString recoveryState READ recoveryState NOTIFY recoveryStateChanged)
  Q_PROPERTY(uint minimumBarHeight READ minimumBarHeight CONSTANT)
  Q_PROPERTY(uint maximumBarHeight READ maximumBarHeight CONSTANT)
  Q_PROPERTY(uint defaultBarHeight READ defaultBarHeight CONSTANT)
  Q_PROPERTY(
      bool defaultShellBorderEnabled READ defaultShellBorderEnabled CONSTANT)
  Q_PROPERTY(uint minimumShellBorderWidth READ minimumShellBorderWidth CONSTANT)
  Q_PROPERTY(uint maximumShellBorderWidth READ maximumShellBorderWidth CONSTANT)
  Q_PROPERTY(uint defaultShellBorderWidth READ defaultShellBorderWidth CONSTANT)
  Q_PROPERTY(
      uint minimumShellBorderRadius READ minimumShellBorderRadius CONSTANT)
  Q_PROPERTY(
      uint maximumShellBorderRadius READ maximumShellBorderRadius CONSTANT)
  Q_PROPERTY(
      uint defaultShellBorderRadius READ defaultShellBorderRadius CONSTANT)
  Q_PROPERTY(bool defaultSyncHyprlandWindowBorders READ
                 defaultSyncHyprlandWindowBorders CONSTANT)
  Q_PROPERTY(uint minimumShellSpacing READ minimumShellSpacing CONSTANT)
  Q_PROPERTY(uint maximumShellSpacing READ maximumShellSpacing CONSTANT)
  Q_PROPERTY(
      uint defaultShellInnerSpacing READ defaultShellInnerSpacing CONSTANT)
  Q_PROPERTY(
      uint defaultShellOuterSpacing READ defaultShellOuterSpacing CONSTANT)
  Q_PROPERTY(bool defaultSyncHyprlandWindowSpacing READ
                 defaultSyncHyprlandWindowSpacing CONSTANT)
  Q_PROPERTY(QString defaultAppearanceMode READ defaultAppearanceMode CONSTANT)
  Q_PROPERTY(QString lastErrorName READ lastErrorName NOTIFY lastErrorChanged)
  Q_PROPERTY(QString lastErrorOperation READ lastErrorOperation NOTIFY
                 lastErrorChanged)
  Q_PROPERTY(
      QString lastErrorMessage READ lastErrorMessage NOTIFY lastErrorChanged)

public:
  explicit ConfigClient(QObject *parent = nullptr);
  ConfigClient(QDBusConnection connection, QObject *parent);

  [[nodiscard]] bool available() const;
  [[nodiscard]] bool initialSnapshotPending() const { return initialSnapshotPending_; }
  [[nodiscard]] bool busy() const;
  [[nodiscard]] uint barHeight() const;
  [[nodiscard]] bool dockEnabled() const;
  [[nodiscard]] bool dockSupported() const;
  [[nodiscard]] bool notificationHistoryEnabled() const;
  [[nodiscard]] bool notificationHistorySupported() const;
  [[nodiscard]] bool batteryWarningsEnabled() const;
  [[nodiscard]] QString preferredBluetoothAdapter() const;
  [[nodiscard]] bool preferredBluetoothAdapterSupported() const;
  [[nodiscard]] bool batteryWarningsSupported() const;
  [[nodiscard]] bool hideLockScreenNotifications() const;
  [[nodiscard]] bool lockNotificationPrivacySupported() const;
  [[nodiscard]] bool connectedFrameEnabled() const;
  [[nodiscard]] bool connectedFrameSupported() const;
  [[nodiscard]] uint dockIconSize() const;
  [[nodiscard]] bool dockIconSizeSupported() const;
  [[nodiscard]] uint minimumDockIconSize() const;
  [[nodiscard]] uint maximumDockIconSize() const;
  [[nodiscard]] uint defaultDockIconSize() const;
  [[nodiscard]] uint dockItemSpacing() const;
  [[nodiscard]] bool dockItemSpacingSupported() const;
  [[nodiscard]] uint minimumDockItemSpacing() const;
  [[nodiscard]] uint maximumDockItemSpacing() const;
  [[nodiscard]] uint defaultDockItemSpacing() const;
  [[nodiscard]] QVariantMap trayPreferences() const;
  [[nodiscard]] bool trayPreferencesSupported() const;
  [[nodiscard]] uint frameRailThickness() const;
  [[nodiscard]] bool frameRailThicknessSupported() const;
  [[nodiscard]] uint minimumFrameRailThickness() const;
  [[nodiscard]] uint maximumFrameRailThickness() const;
  [[nodiscard]] uint defaultFrameRailThickness() const;
  [[nodiscard]] uint frameInnerRadius() const;
  [[nodiscard]] bool frameInnerRadiusSupported() const;
  [[nodiscard]] uint minimumFrameInnerRadius() const;
  [[nodiscard]] uint maximumFrameInnerRadius() const;
  [[nodiscard]] uint defaultFrameInnerRadius() const;
  [[nodiscard]] QStringList dockPinnedDesktopIds() const;
  [[nodiscard]] uint maximumDockPins() const;
  [[nodiscard]] bool dockPinDropSupported() const;
  [[nodiscard]] bool dockPinReorderSupported() const;
  [[nodiscard]] bool dockPinsSupported() const;
  [[nodiscard]] QString dockPinnedDesktopId() const;
  [[nodiscard]] bool dockPinSupported() const;
  [[nodiscard]] QString standaloneBarOutput() const;
  [[nodiscard]] bool standaloneBarOutputSupported() const;
  [[nodiscard]] QString standaloneDockOutput() const;
  [[nodiscard]] bool standaloneDockOutputSupported() const;
  [[nodiscard]] QString standaloneDockEdge() const;
  [[nodiscard]] bool standaloneDockEdgeSupported() const;
  [[nodiscard]] QString standaloneBarEdge() const;
  [[nodiscard]] bool standaloneBarEdgeSupported() const;
  [[nodiscard]] QString connectedFrameBarEdge() const;
  [[nodiscard]] bool connectedFrameBarEdgeSupported() const;
  [[nodiscard]] QString connectedFrameDockEdge() const;
  [[nodiscard]] bool connectedFrameDockEdgeSupported() const;
  [[nodiscard]] bool standaloneBarAutoHide() const;
  [[nodiscard]] bool standaloneBarAutoHideSupported() const;
  [[nodiscard]] QString standaloneBarVisibilityMode() const;
  [[nodiscard]] bool standaloneBarVisibilityModeSupported() const;
  [[nodiscard]] QString dockVisibilityMode() const;
  [[nodiscard]] bool dockVisibilityModeSupported() const;
  [[nodiscard]] QString connectedFrameOutput() const;
  [[nodiscard]] bool connectedFrameOutputSupported() const;
  [[nodiscard]] QString barAttachmentMode() const;
  [[nodiscard]] bool barAttachmentModeSupported() const;
  [[nodiscard]] bool shellBorderEnabled() const;
  [[nodiscard]] uint shellBorderWidth() const;
  [[nodiscard]] uint shellBorderRadius() const;
  [[nodiscard]] bool syncHyprlandWindowBorders() const;
  [[nodiscard]] uint shellInnerSpacing() const;
  [[nodiscard]] uint shellOuterSpacing() const;
  [[nodiscard]] bool syncHyprlandWindowSpacing() const;
  [[nodiscard]] QString appearanceMode() const;
  [[nodiscard]] bool applicationThemesEnabled() const;
  [[nodiscard]] bool applicationThemesSupported() const;
  [[nodiscard]] QString controlStyle() const;
  [[nodiscard]] QString mapProvider() const;
  [[nodiscard]] bool controlStyleSupported() const;
  [[nodiscard]] bool mapProviderSupported() const;
  [[nodiscard]] QString timeHourCycle() const;
  // A validated snapshot, including legacy defaults, survives owner loss.
  [[nodiscard]] bool timePreferencesReady() const { return projectionEstablished_; }
  [[nodiscard]] QString timeLocale() const;
  [[nodiscard]] bool timeLeadingZero() const;
  [[nodiscard]] bool timeShowPeriod() const;
  [[nodiscard]] bool timeShowSeconds() const;
  [[nodiscard]] bool timeShowSecondsSupported() const;
  [[nodiscard]] QString fontFamily() const;
  [[nodiscard]] QString iconTheme() const;
  [[nodiscard]] bool sharedTypographySupported() const;
  [[nodiscard]] QVariantMap lockLoginSettings() const;
  [[nodiscard]] bool lockLoginSettingsSupported() const;
  [[nodiscard]] QVariantMap idleLockSettings() const;
  [[nodiscard]] bool idleLockSettingsSupported() const;
  [[nodiscard]] bool timePreferencesSupported() const;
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
  [[nodiscard]] bool effectiveAppearanceSupported() const;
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
  [[nodiscard]] bool nightLightRoutineSupported() const;
  [[nodiscard]] uint nightLightBrightness() const;
  [[nodiscard]] bool nightLightTwilight() const;
  [[nodiscard]] QStringList launcherFavoriteDesktopIds() const;
  [[nodiscard]] QString searchDefaultSurfaceMode() const;
  [[nodiscard]] bool searchApplicationResultsEnabled() const;
  [[nodiscard]] bool searchWebResultsEnabled() const;
  [[nodiscard]] QString searchWebEngine() const;
  [[nodiscard]] QVariantMap wallpaperSettings() const;
  [[nodiscard]] bool wallpaperSupported() const;
  [[nodiscard]] bool wallpaperRotationSupported() const;
  [[nodiscard]] QVariantMap colorsSettings() const;
  [[nodiscard]] bool colorsSupported() const;
  [[nodiscard]] QVariantList recentColors() const;
  [[nodiscard]] bool searchFilesystemEnabled() const;
  [[nodiscard]] QVariantList searchFilesystemRoots() const;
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
  [[nodiscard]] uint nightLightCurrentBrightness() const;
  [[nodiscard]] QString nightLightOverride() const;
  [[nodiscard]] QString nightLightNextTransition() const;
  [[nodiscard]] QString nightLightSunrise() const;
  [[nodiscard]] QString nightLightSunset() const;
  [[nodiscard]] QString nightLightStatus() const;
  [[nodiscard]] qulonglong revision() const;
  [[nodiscard]] QString revisionToken() const;
  [[nodiscard]] QString recoveryState() const;
  [[nodiscard]] uint minimumBarHeight() const;
  [[nodiscard]] uint maximumBarHeight() const;
  [[nodiscard]] uint defaultBarHeight() const;
  [[nodiscard]] bool defaultShellBorderEnabled() const;
  [[nodiscard]] uint minimumShellBorderWidth() const;
  [[nodiscard]] uint maximumShellBorderWidth() const;
  [[nodiscard]] uint defaultShellBorderWidth() const;
  [[nodiscard]] uint minimumShellBorderRadius() const;
  [[nodiscard]] uint maximumShellBorderRadius() const;
  [[nodiscard]] uint defaultShellBorderRadius() const;
  [[nodiscard]] bool defaultSyncHyprlandWindowBorders() const;
  [[nodiscard]] uint minimumShellSpacing() const;
  [[nodiscard]] uint maximumShellSpacing() const;
  [[nodiscard]] uint defaultShellInnerSpacing() const;
  [[nodiscard]] uint defaultShellOuterSpacing() const;
  [[nodiscard]] bool defaultSyncHyprlandWindowSpacing() const;
  [[nodiscard]] QString defaultAppearanceMode() const;
  [[nodiscard]] QString lastErrorName() const;
  [[nodiscard]] QString lastErrorOperation() const;
  [[nodiscard]] QString lastErrorMessage() const;

  Q_INVOKABLE void setBarHeight(uint height);
  Q_INVOKABLE void resetBarHeight();
  Q_INVOKABLE void setDockEnabled(bool enabled);
  Q_INVOKABLE void resetDockEnabled();
  Q_INVOKABLE void setNotificationHistoryEnabled(bool enabled);
  Q_INVOKABLE void resetNotificationHistoryEnabled();
  Q_INVOKABLE void setBatteryWarningsEnabled(bool enabled);
  Q_INVOKABLE void setPreferredBluetoothAdapter(const QString &address);
  Q_INVOKABLE void resetBatteryWarningsEnabled();
  Q_INVOKABLE void setHideLockScreenNotifications(bool enabled);
  Q_INVOKABLE void resetHideLockScreenNotifications();
  Q_INVOKABLE void setConnectedFrameEnabled(bool enabled);
  Q_INVOKABLE void resetConnectedFrameEnabled();
  Q_INVOKABLE void setDockIconSize(uint size);
  Q_INVOKABLE void resetDockIconSize();
  Q_INVOKABLE void setDockItemSpacing(uint spacing);
  Q_INVOKABLE void resetDockItemSpacing();
  Q_INVOKABLE bool isValidTrayId(const QString &id) const;
  Q_INVOKABLE void setTrayAppearance(uint limit, uint spacing, const QString &expansion,
                                     const QString &tint, uint strength);
  Q_INVOKABLE void setTrayOrganization(const QStringList &order, const QStringList &hidden,
                                       const QStringList &expectedOrder,
                                       const QStringList &expectedHidden);
  Q_INVOKABLE void resetTrayPreferences();
  Q_INVOKABLE void setFrameRailThickness(uint thickness);
  Q_INVOKABLE void resetFrameRailThickness();
  Q_INVOKABLE void setFrameInnerRadius(uint radius);
  Q_INVOKABLE void resetFrameInnerRadius();
  Q_INVOKABLE void addDockPin(const QString &desktopId);
  Q_INVOKABLE void removeDockPin(const QString &desktopId);
  Q_INVOKABLE void moveDockPinTo(const QString &desktopId, const QString &targetId,
                                 const QStringList &expectedPins);
  Q_INVOKABLE void moveDockPinBefore(const QString &desktopId, const QString &beforeId);
  Q_INVOKABLE void replaceDockPin(const QString &oldId, const QString &newId);
  Q_INVOKABLE void setDockPinnedDesktopId(const QString &desktopId);
  Q_INVOKABLE void setStandaloneBarOutput(const QString &output);
  Q_INVOKABLE void setStandaloneDockOutput(const QString &output);
  Q_INVOKABLE void setStandaloneDockEdge(const QString &edge);
  Q_INVOKABLE void setStandaloneBarEdge(const QString &edge);
  Q_INVOKABLE void setConnectedFrameBarEdge(const QString &edge);
  Q_INVOKABLE void setConnectedFrameDockEdge(const QString &edge);
  Q_INVOKABLE void setStandaloneBarAutoHide(bool enabled);
  Q_INVOKABLE void setStandaloneBarVisibilityMode(const QString &mode);
  Q_INVOKABLE void setDockVisibilityMode(const QString &mode);
  Q_INVOKABLE QString edgeConflict(const QString &component, bool framed, const QString &edge) const;
  Q_INVOKABLE void setConnectedFrameOutput(const QString &output);
  Q_INVOKABLE void setBarAttachmentMode(const QString &mode);
  Q_INVOKABLE void resetBarAttachmentMode();
  Q_INVOKABLE void setSharedBorder(bool enabled, uint width, uint radius,
                                   bool syncHyprlandWindowBorders);
  Q_INVOKABLE void resetSharedBorder();
  Q_INVOKABLE void setSharedSpacing(uint inner, uint outer,
                                    bool syncHyprlandWindowSpacing);
  Q_INVOKABLE void resetSharedSpacing();
  Q_INVOKABLE void setAppearanceMode(const QString &mode);
  Q_INVOKABLE void resetAppearanceMode();
  Q_INVOKABLE void setApplicationThemesEnabled(bool enabled);
  Q_INVOKABLE void setControlStyle(const QString &style);
  Q_INVOKABLE void resetControlStyle();
  Q_INVOKABLE void setMapProvider(const QString &provider);
  Q_INVOKABLE void resetMapProvider();
  Q_INVOKABLE void setTimePreferences(const QString &hourCycle, const QString &localeName,
                                     bool leadingZero, bool showPeriod);
  Q_INVOKABLE void resetTimePreferences();
  Q_INVOKABLE void setTimeShowSeconds(bool showSeconds);
  Q_INVOKABLE void setSharedTypography(const QString &fontFamily, const QString &iconTheme,
                                       const QString &expectedRevision);
  Q_INVOKABLE void resetSharedTypography(const QString &expectedRevision);
  Q_INVOKABLE void setLockLoginSettings(const QVariantMap &settings, const QString &expectedRevision);
  Q_INVOKABLE void resetLockLoginSettings(const QString &expectedRevision);
  Q_INVOKABLE void setIdleLockSettings(const QVariantMap &settings, const QString &expectedRevision);
  Q_INVOKABLE void resetIdleLockSettings(const QString &expectedRevision);
  Q_INVOKABLE void
  setAppearanceAutomation(const QString &source, const QString &scheduleMode,
                          uint darkStartMinute, uint lightStartMinute,
                          const QString &locationSource, bool hasLocation,
                          double latitude, double longitude);
  Q_INVOKABLE void resetAppearanceAutomation();
  Q_INVOKABLE void
  setNightLightSettings(bool enabled, bool automatic,
                        const QString &scheduleMode, uint darkStartMinute,
                        uint lightStartMinute, const QString &locationSource,
                        bool hasLocation, double latitude, double longitude,
                        uint nightTemperature, uint dayTemperature,
                        bool gradual);
  Q_INVOKABLE void setNightLightDimming(uint brightness);
  Q_INVOKABLE void setNightLightTwilight(bool twilight);
  Q_INVOKABLE void applySunsetRoutine();
  Q_INVOKABLE void setNightLightOverride(const QString &mode);
  Q_INVOKABLE void setNightLightEnabled(bool enabled);
  Q_INVOKABLE void setNightLightTemperature(uint temperature);
  Q_INVOKABLE void resetNightLightSettings();
  Q_INVOKABLE void retryLocation();
  Q_INVOKABLE void
  setLauncherFavoriteDesktopIds(const QStringList &favoriteDesktopIds);
  Q_INVOKABLE void resetLauncherFavoriteDesktopIds();
  Q_INVOKABLE void setSearchExperience(const QString &defaultSurfaceMode,
                                       bool applicationResultsEnabled,
                                       bool webResultsEnabled,
                                       const QString &webEngine);
  Q_INVOKABLE void resetSearchExperience();
  Q_INVOKABLE void setSearchFilesystem(bool enabled, const QVariantList &roots,
                                       bool includeHidden, bool followSymlinks,
                                       bool includeNestedMounts,
                                       bool allowRemoteFilesystems);
  Q_INVOKABLE void setSearchFilesystemIndexing(
      bool searchTextAndMarkupContents, bool searchSourceCodeContents,
      bool searchDocumentContents, bool searchDocumentProperties,
      bool searchMediaMetadata, bool searchEmbeddedGpsLocation,
      bool searchUserExtendedAttributes, uint maximumExtractedInputSizeMiB,
      bool showMatchedExcerpts);
  Q_INVOKABLE void resetSearchFilesystem();
  Q_INVOKABLE void setWallpaper(const QVariantMap &settings, const QString &expectedRevision);
  Q_INVOKABLE void resetWallpaper(const QString &expectedRevision);
  Q_INVOKABLE void setColors(const QVariantMap &settings, const QString &expectedRevision);
  Q_INVOKABLE void resetColors(const QString &expectedRevision);
  Q_INVOKABLE void recordRecentColor(const QVariantMap &value, const QString &expectedRevision);
  Q_INVOKABLE void rememberColor(const QVariantMap &value);
  Q_INVOKABLE void clearError();

signals:
  void availableChanged();
  void initialSnapshotPendingChanged();
  void busyChanged();
  void barHeightChanged();
  void dockEnabledChanged();
  void dockSupportChanged();
  void notificationHistoryEnabledChanged();
  void notificationHistorySupportChanged();
  void batteryWarningsEnabledChanged();
  void preferredBluetoothAdapterChanged();
  void preferredBluetoothAdapterSupportChanged();
  void batteryWarningsSupportChanged();
  void lockNotificationPrivacyChanged();
  void connectedFrameEnabledChanged();
  void connectedFrameSupportChanged();
  void dockIconSizeChanged();
  void dockIconSizeSupportedChanged();
  void dockItemSpacingChanged();
  void dockItemSpacingSupportedChanged();
  void trayPreferencesChanged();
  void trayPreferencesSupportedChanged();
  void frameRailThicknessChanged();
  void frameRailThicknessSupportChanged();
  void frameInnerRadiusChanged();
  void frameInnerRadiusSupportChanged();
  void dockPinnedDesktopIdsChanged();
  void dockPinsSupportChanged();
  void dockPinCapabilitiesChanged();
  void dockPinnedDesktopIdChanged();
  void dockPinSupportChanged();
  void standaloneBarOutputChanged();
  void standaloneBarOutputSupportChanged();
  void standaloneDockOutputChanged();
  void standaloneDockOutputSupportChanged();
  void standaloneDockEdgeChanged();
  void standaloneDockEdgeSupportChanged();
  void panelPreferencesChanged();
  void connectedFrameOutputChanged();
  void connectedFrameOutputSupportChanged();
  void barAttachmentModeChanged();
  void barAttachmentModeSupportChanged();
  void sharedBorderChanged();
  void sharedSpacingChanged();
  void appearanceModeChanged();
  void applicationThemesEnabledChanged();
  void applicationThemesSupportedChanged();
  void applicationThemesSaveFinished(bool ok);
  void controlStyleChanged();
  void mapProviderChanged();
  void controlStyleSupportedChanged();
  void mapProviderSupportedChanged();
  void mapProviderSaveFinished(bool ok);
  void timePreferencesChanged();
  void sharedTypographyChanged();
  void sharedTypographyMutationFinished(bool success, const QString &revisionToken);
  void lockLoginSettingsChanged();
  void lockLoginMutationFinished(bool success, const QString &revisionToken);
  void idleLockSettingsChanged();
  void idleLockMutationFinished(bool success, const QString &revisionToken);
  void appearanceAutomationChanged();
  void appearanceRuntimeChanged();
  void effectiveAppearanceModeChanged();
  void nightLightChanged();
  void nightLightRoutineSupportedChanged();
  void launcherFavoritesChanged();
  void searchExperienceChanged();
  void searchFilesystemChanged();
  void wallpaperSettingsChanged();
  void wallpaperMutationFinished(bool success, const QString &revisionToken);
  void colorsSettingsChanged();
  void colorsMutationFinished(bool success, const QString &revisionToken);
  void recentColorsChanged();
  void recentColorMutationFinished(bool success, const QString &revisionToken);
  void nightLightRuntimeChanged();
  void revisionChanged();
  void recoveryStateChanged();
  void lastErrorChanged();
  void operationFailed(const QString &name, const QString &message);

private slots:
  void propertiesChanged(const QString &interfaceName,
                         const QVariantMap &changed,
                         const QStringList &invalidated);
  void serviceOwnerChanged(const QString &name, const QString &oldOwner,
                           const QString &newOwner);

private:
  void refresh();
  [[nodiscard]] bool applyProperties(const QVariantMap &properties,
                                     bool requireComplete);
  bool canEditDockPins();
  bool canEditTrayPreferences();
  void beginMutation(const QDBusPendingCall &call, const QString &operation);
  [[nodiscard]] bool nightLightRoutineMutationAllowed();
  void drainRememberedColors();
  [[nodiscard]] bool sharedPresentationMutationAllowed(const QString &expectedRevision,
                                                       quint64 &revision, const QString &operation);
  [[nodiscard]] bool wallpaperMutationAllowed(const QString &expectedRevision,
                                             quint64 &revision);
  [[nodiscard]] bool colorMutationAllowed(const QString &expectedRevision,
                                         quint64 &revision,
                                         const QString &operation);
  void setAvailable(bool available);
  void setError(const QString &name, const QString &message,
                const QString &operation);

  QDBusConnection connection_;
  OrgHyprshelldConfig1Interface *interface_ = nullptr;
  QDBusServiceWatcher *serviceWatcher_ = nullptr;
  quint64 ownerGeneration_ = 0;
  quint64 refreshGeneration_ = 0;
  int pendingOperations_ = 0;
  bool available_ = false;
  bool initialSnapshotPending_ = true;
  bool projectionEstablished_ = false;
  QVariantMap wallpaperSettings_;
  bool wallpaperSupported_ = false;
  bool wallpaperRotationSupported_ = false;
  QVariantMap colorsSettings_;
  bool colorsSupported_ = false;
  QVariantList recentColors_;
  QVariantList rememberedColors_;
  QVariantMap activeRememberedColor_;
  int recentConflictRetries_ = 0;
  bool recentRefreshPending_ = false;
  uint barHeight_ = 0;
  bool dockEnabled_ = false;
  bool dockSupported_ = false;
  bool notificationHistoryEnabled_ = false;
  bool notificationHistorySupported_ = false;
  bool batteryWarningsEnabled_ = true;
  QString preferredBluetoothAdapter_;
  bool preferredBluetoothAdapterSupported_ = false;
  bool batteryWarningsSupported_ = false;
  bool hideLockScreenNotifications_ = true;
  bool lockNotificationPrivacySupported_ = false;
  bool connectedFrameEnabled_ = false;
  bool connectedFrameSupported_ = false;
  uint dockIconSize_;
  bool dockIconSizeSupported_ = false;
  uint dockItemSpacing_;
  bool dockItemSpacingSupported_ = false;
  QVariantMap trayPreferences_;
  bool trayPreferencesSupported_ = false;
  uint frameRailThickness_;
  bool frameRailThicknessSupported_ = false;
  uint frameInnerRadius_;
  bool frameInnerRadiusSupported_ = false;
  QStringList dockPinnedDesktopIds_;
  bool dockPinsSupported_ = false;
  bool dockPinDropSupported_ = false;
  uint advertisedDockPinLimit_ = 0;
  bool dockPinSupported_ = false;
  QString standaloneBarOutput_;
  bool standaloneBarOutputSupported_ = false;
  QString standaloneDockOutput_;
  bool standaloneDockOutputSupported_ = false;
  QString standaloneDockEdge_;
  bool standaloneDockEdgeSupported_ = false;
  QString standaloneBarEdge_;
  bool standaloneBarEdgeSupported_ = false;
  QString connectedFrameBarEdge_;
  bool connectedFrameBarEdgeSupported_ = false;
  QString connectedFrameDockEdge_;
  bool connectedFrameDockEdgeSupported_ = false;
  QString standaloneBarVisibilityMode_;
  bool standaloneBarVisibilityModeSupported_ = false;
  bool standaloneBarAutoHideSupported_ = false;
  QString dockVisibilityMode_;
  bool dockVisibilityModeSupported_ = false;
  QString connectedFrameOutput_;
  bool connectedFrameOutputSupported_ = false;
  QString barAttachmentMode_;
  bool barAttachmentModeSupported_ = false;
  bool shellBorderEnabled_ = true;
  uint shellBorderWidth_ = 0;
  uint shellBorderRadius_ = 0;
  bool syncHyprlandWindowBorders_ = true;
  uint shellInnerSpacing_ = 0;
  uint shellOuterSpacing_ = 0;
  bool syncHyprlandWindowSpacing_ = true;
  QString appearanceMode_;
  bool applicationThemesEnabled_ = false;
  bool applicationThemesSupported_ = false;
  QString controlStyle_;
  QString mapProvider_;
  bool controlStyleSupported_ = false;
  bool mapProviderSupported_ = false;
  QString timeHourCycle_ = QStringLiteral("12h");
  QString timeLocale_;
  bool timeLeadingZero_ = false;
  bool timeShowPeriod_ = true;
  bool timeShowSeconds_ = false;
  bool timeShowSecondsSupported_ = false;
  QString fontFamily_;
  QString iconTheme_;
  bool sharedTypographySupported_ = false;
  QVariantMap lockLoginSettings_;
  bool lockLoginSettingsSupported_ = false;
  QVariantMap idleLockSettings_;
  bool idleLockSettingsSupported_ = false;
  bool timePreferencesSupported_ = false;
  QString appearanceAutomationSource_;
  QString appearanceScheduleMode_;
  uint appearanceDarkStartMinute_ = 0;
  uint appearanceLightStartMinute_ = 0;
  QString appearanceLocationSource_;
  bool appearanceHasLocation_ = false;
  double appearanceLatitude_ = 0.0;
  double appearanceLongitude_ = 0.0;
  QString scheduledAppearanceMode_;
  QString effectiveAppearanceMode_;
  QString appearanceNextTransition_;
  QString appearanceSunrise_;
  QString appearanceSunset_;
  QString appearanceAutomationStatus_;
  bool nightLightEnabled_ = false;
  bool nightLightAutomatic_ = true;
  QString nightLightScheduleMode_;
  uint nightLightDarkStartMinute_ = 0;
  uint nightLightLightStartMinute_ = 0;
  QString nightLightLocationSource_;
  bool nightLightHasLocation_ = false;
  double nightLightLatitude_ = 0.0;
  double nightLightLongitude_ = 0.0;
  uint nightLightTemperature_ = 0;
  uint nightLightDayTemperature_ = 0;
  bool nightLightGradual_ = true;
  bool nightLightRoutineSupported_ = false;
  uint nightLightBrightness_ = 100;
  bool nightLightTwilight_ = false;
  QStringList launcherFavoriteDesktopIds_;
  QString searchDefaultSurfaceMode_;
  bool searchApplicationResultsEnabled_ = true;
  bool searchWebResultsEnabled_ = true;
  QString searchWebEngine_;
  bool searchFilesystemEnabled_ = false;
  QVariantList searchFilesystemRoots_;
  bool searchFilesystemIncludeHidden_ = false;
  bool searchFilesystemFollowSymlinks_ = false;
  bool searchFilesystemIncludeNestedMounts_ = false;
  bool searchFilesystemAllowRemoteFilesystems_ = false;
  bool searchFilesystemSearchTextAndMarkupContents_ = false;
  bool searchFilesystemSearchSourceCodeContents_ = false;
  bool searchFilesystemSearchDocumentContents_ = false;
  bool searchFilesystemSearchDocumentProperties_ = false;
  bool searchFilesystemSearchMediaMetadata_ = false;
  bool searchFilesystemSearchEmbeddedGpsLocation_ = false;
  bool searchFilesystemSearchUserExtendedAttributes_ = false;
  uint searchFilesystemMaximumExtractedInputSizeMiB_ = 5;
  bool searchFilesystemShowMatchedExcerpts_ = false;
  bool hyprsunsetAvailable_ = false;
  QString nightLightRuntimeState_;
  uint nightLightCurrentTemperature_ = 0;
  uint nightLightCurrentBrightness_ = 0;
  QString nightLightOverride_ = QStringLiteral("auto");
  QString nightLightNextTransition_;
  QString nightLightSunrise_;
  QString nightLightSunset_;
  QString nightLightStatus_;
  qulonglong revision_ = 0;
  QString recoveryState_;
  QString lastErrorName_;
  QString lastErrorOperation_;
  QString lastErrorMessage_;
};

} // namespace HyprShelld
