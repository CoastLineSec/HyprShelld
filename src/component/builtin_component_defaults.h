#pragma once

#include <QJsonObject>
#include <QStringList>
#include <QString>

namespace HyprShelld::Components {

inline constexpr auto workspaceSwitcherDefaultInstanceId =
    "7b4e2329-4320-4e15-894d-218fa690d782";
inline constexpr auto launcherDefaultInstanceId =
    "e4e9c694-3f36-4a4d-9f66-62cb6d7649d5";
inline constexpr auto notificationsDefaultInstanceId =
    "a4f2826e-57e5-46da-b5f8-76f91a88e7fa";
inline constexpr auto systemTrayDefaultInstanceId =
    "80bdbdaf-83a6-4cc6-ac5e-3a145cc311f5";
inline constexpr auto mediaDefaultInstanceId = "00c0204d-12d8-476a-9516-5bf9819b7fa3";
inline constexpr auto bluetoothDefaultInstanceId = "b375bc8f-95aa-4cc1-ac4f-98cd8d3aee30";
inline constexpr auto powerDefaultInstanceId = "25b684de-52f8-40be-9e46-e78b40e0b69a";
inline constexpr auto networkDefaultInstanceId =
    "08f2ab65-fbde-4f96-82dd-3af1438559bf";
inline constexpr auto audioDefaultInstanceId =
    "04aace8f-d129-44eb-ad36-5114bc1bed9a";
inline constexpr auto microphoneDefaultInstanceId =
    "6b6f242a-321d-4bb3-84a7-2db8dfe73f03";
inline constexpr auto timeDefaultInstanceId =
    "f7a734d1-310f-414f-9d6b-dc316f607534";
inline constexpr auto defaultBarLayoutId = "main";

[[nodiscard]] QJsonObject workspaceSwitcherDefaultSettings();
[[nodiscard]] QJsonObject powerWidgetDefaults();
[[nodiscard]] bool isValidPowerWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject networkWidgetDefaults();
[[nodiscard]] bool isValidNetworkWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject activeWindowWidgetDefaults();
[[nodiscard]] bool isValidActiveWindowWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject privacyIndicatorWidgetDefaults();
[[nodiscard]] const QStringList &privacyIndicatorColors();
[[nodiscard]] bool isValidPrivacyIndicatorColor(const QString &color);
[[nodiscard]] bool isValidPrivacyIndicatorWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject keyboardLayoutWidgetDefaults();
[[nodiscard]] bool isValidKeyboardSelector(QStringView selector);
[[nodiscard]] bool isValidKeyboardLayoutWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject keepAwakeWidgetDefaults();
[[nodiscard]] bool isValidKeepAwakeWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject nightLightWidgetDefaults();
[[nodiscard]] bool isValidNightLightWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject scratchPadWidgetDefaults();
[[nodiscard]] bool isValidScratchPadWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject weatherWidgetDefaults();
[[nodiscard]] bool isValidWeatherWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject systemMonitorWidgetDefaults();
[[nodiscard]] bool isValidSystemMonitorSections(const QJsonObject &settings);
[[nodiscard]] bool isValidStorageSelection(QStringView selection);
[[nodiscard]] bool isValidSystemMonitorWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject mediaWidgetDefaults();
[[nodiscard]] bool isValidMediaWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject bluetoothWidgetDefaults();
[[nodiscard]] bool isValidBluetoothWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject statusWidgetDefaults(QStringView componentId);
[[nodiscard]] bool isValidStatusWidgetSettings(QStringView componentId, const QJsonObject &settings);
[[nodiscard]] QJsonObject audioWidgetDefaults();
[[nodiscard]] bool isValidAudioWidgetSettings(const QJsonObject &settings);
[[nodiscard]] QJsonObject timeDefaultSettings();
[[nodiscard]] QJsonObject legacyTimeSettings();
[[nodiscard]] QJsonObject calendardDefaultSettings();
[[nodiscard]] QJsonObject emaildDefaultSettings();
[[nodiscard]] bool isValidCalendardSettings(const QJsonObject &settings);
[[nodiscard]] bool isValidEmaildSettings(const QJsonObject &settings);
[[nodiscard]] bool isValidTimeSettings(const QJsonObject &settings);
[[nodiscard]] bool isValidWorkspaceSwitcherSettings(
    const QJsonObject &settings
);

} // namespace HyprShelld::Components
