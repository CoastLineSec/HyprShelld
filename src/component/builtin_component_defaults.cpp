#include "builtin_component_defaults.h"
#include "settings_schema.h"
#include "strict_json.h"
#include "component_contract.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>

#include <QJsonValue>

#include <algorithm>

namespace HyprShelld::Components {
namespace {

bool hasExactKeys(const QJsonObject &object, const QStringList &keys)
{
    auto actual = object.keys();
    auto expected = keys;
    actual.sort();
    expected.sort();
    return actual == expected;
}

bool isExactInteger(const QJsonValue &value, const qint64 minimum, const qint64 maximum)
{
    if (!value.isDouble()) {
        return false;
    }
    const auto integer = value.toInteger(minimum - 1);
    return integer >= minimum
        && integer <= maximum
        && value.toDouble() == static_cast<double>(integer);
}

constexpr auto monitorSections = "cpu,memory,storage,sensors,gpu,virtualMachines,applications";

bool validSensorOverrides(const QString &text)
{
    if (text == u"{}")
        return true;
    if (text.isEmpty() || text.size() > 4096)
        return false;
    const auto sensors = parseStrictJsonObject(text.toUtf8(), {.maximumBytes = 4 * 4096, .maximumDepth = 3});
    if (!sensors)
        return false;
    static const QRegularExpression identity(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    for (auto it = sensors.value->constBegin(); it != sensors.value->constEnd(); ++it) {
        const auto entry = it.value().toObject();
        if (!identity.match(it.key()).hasMatch() || entry.isEmpty())
            return false;
        for (auto field = entry.constBegin(); field != entry.constEnd(); ++field) {
            if (field.key() == u"name") {
                const auto name = field.value().toString();
                if (name.isEmpty() || name.size() > 48 || name != name.trimmed()
                    || name != name.normalized(QString::NormalizationForm_C) || unsafe.match(name).hasMatch())
                    return false;
            } else if ((field.key() != u"hidden" && field.key() != u"muted") || !field.value().isBool()) {
                return false;
            }
        }
    }
    return true;
}

bool isStackAlignment(const QJsonValue &value)
{
    const auto alignment = value.toString();
    return alignment == QLatin1StringView("left") || alignment == QLatin1StringView("center")
        || alignment == QLatin1StringView("right");
}

bool hasValidIconLayout(const QJsonObject &settings)
{
    const auto layout = settings.value(QStringLiteral("layout")).toString();
    const auto order = settings.value(QStringLiteral("order")).toString();
    const auto emphasis = settings.value(QStringLiteral("emphasis")).toString();
    return (layout == u"inline" || layout == u"stacked")
        && (order == u"icon-first" || order == u"value-first")
        && (emphasis == u"equal" || emphasis == u"icon" || emphasis == u"value");
}
} // namespace

QJsonObject audioWidgetDefaults()
{
    return {
        {QStringLiteral("showLevel"), false},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("order"), QStringLiteral("icon-first")},
        {QStringLiteral("emphasis"), QStringLiteral("equal")},
        {QStringLiteral("unit"), QStringLiteral("percent")},
    };
}

bool isValidAudioWidgetSettings(const QJsonObject &settings)
{
    // The original icon-only packages publish an empty settings object.
    if (settings.isEmpty())
        return true;
    const auto unit = settings.value(QStringLiteral("unit")).toString();
    const auto alignment = settings.value(QStringLiteral("stackAlignment"));
    // Earlier numeric faces have the same five fields and center their stack.
    return (alignment.isUndefined() ? settings.size() == 5 : settings.size() == 6 && isStackAlignment(alignment))
        && settings.value(QStringLiteral("showLevel")).isBool()
        && hasValidIconLayout(settings)
        && (unit == QLatin1StringView("percent") || unit == QLatin1StringView("decibels"));
}

QJsonObject activeWindowWidgetDefaults()
{
    return {
        {QStringLiteral("scope"), QStringLiteral("monitor")},
        {QStringLiteral("showIcon"), true},
        {QStringLiteral("showTitle"), true},
        {QStringLiteral("layout"), QStringLiteral("stacked")},
        {QStringLiteral("emphasis"), QStringLiteral("title")},
        {QStringLiteral("stackAlignment"), QStringLiteral("left")},
        {QStringLiteral("maxWidth"), 240},
    };
}

bool isValidActiveWindowWidgetSettings(const QJsonObject &settings)
{
    const auto scope = settings.value(QStringLiteral("scope")).toString();
    const auto layout = settings.value(QStringLiteral("layout")).toString();
    const auto emphasis = settings.value(QStringLiteral("emphasis")).toString();
    return settings.size() == 7 && (scope == u"monitor" || scope == u"global")
        && settings.value(QStringLiteral("showIcon")).isBool()
        && settings.value(QStringLiteral("showTitle")).isBool()
        && (layout == u"stacked" || layout == u"horizontal")
        && (emphasis == u"title" || emphasis == u"app" || emphasis == u"equal")
        && isStackAlignment(settings.value(QStringLiteral("stackAlignment")))
        && isExactInteger(settings.value(QStringLiteral("maxWidth")), 100, 500);
}

QJsonObject privacyIndicatorWidgetDefaults()
{
    return {
        {QStringLiteral("showIdle"), true},
        {QStringLiteral("idleColor"), QStringLiteral("gray")},
        {QStringLiteral("captureColor"), QStringLiteral("amber")},
        {QStringLiteral("checkUsbCameras"), false},
    };
}

const QStringList &privacyIndicatorColors()
{
    static const QStringList colors{
        QStringLiteral("gray"), QStringLiteral("amber"), QStringLiteral("primary"),
        QStringLiteral("secondary"), QStringLiteral("tertiary"), QStringLiteral("companion"),
        QStringLiteral("monochrome"), QStringLiteral("success"), QStringLiteral("warning"),
        QStringLiteral("error"),
    };
    return colors;
}

bool isValidPrivacyIndicatorColor(const QString &color)
{
    static const QRegularExpression rgb(QStringLiteral(R"(\A#[0-9a-f]{6}\z)"));
    return privacyIndicatorColors().contains(color) || rgb.match(color).hasMatch();
}

bool isValidPrivacyIndicatorWidgetSettings(const QJsonObject &settings)
{
    return settings.size() == 4 && settings.value(QStringLiteral("showIdle")).isBool()
        && settings.value(QStringLiteral("checkUsbCameras")).isBool()
        && isValidPrivacyIndicatorColor(settings.value(QStringLiteral("idleColor")).toString())
        && isValidPrivacyIndicatorColor(settings.value(QStringLiteral("captureColor")).toString());
}

QJsonObject keyboardLayoutWidgetDefaults()
{
    return {
        {QStringLiteral("keyboard"), QStringLiteral("")},
        {QStringLiteral("display"), QStringLiteral("code")},
        {QStringLiteral("showCapsLock"), false},
        {QStringLiteral("showNumLock"), false},
    };
}

bool isValidKeyboardSelector(const QStringView selector)
{
    // switchxkblayout takes a single device token and treats these names as aliases.
    static const QRegularExpression token(QStringLiteral(R"(\A[A-Za-z0-9_.:+-]{1,256}\z)"));
    return token.matchView(selector).hasMatch()
        && selector.compare(u"main", Qt::CaseInsensitive) != 0
        && selector.compare(u"all", Qt::CaseInsensitive) != 0
        && selector.compare(u"current", Qt::CaseInsensitive) != 0
        && selector.compare(u"active", Qt::CaseInsensitive) != 0;
}

bool isValidKeyboardLayoutWidgetSettings(const QJsonObject &settings)
{
    const auto display = settings.value(QStringLiteral("display")).toString();
    const auto keyboard = settings.value(QStringLiteral("keyboard"));
    return settings.size() == (keyboard.isUndefined() ? 3 : 4)
        && (keyboard.isUndefined() || (keyboard.isString()
            && (keyboard.toString().isEmpty() || isValidKeyboardSelector(keyboard.toString()))))
        && (display == u"code" || display == u"name" || display == u"icon" || display == u"icon-code")
        && settings.value(QStringLiteral("showCapsLock")).isBool()
        && settings.value(QStringLiteral("showNumLock")).isBool();
}

QJsonObject keepAwakeWidgetDefaults()
{
    return {
        {QStringLiteral("duration"), QStringLiteral("60")},
        {QStringLiteral("scope"), QStringLiteral("both")},
        {QStringLiteral("display"), QStringLiteral("icon")},
    };
}

bool isValidKeepAwakeWidgetSettings(const QJsonObject &settings)
{
    const auto duration = settings.value(QStringLiteral("duration")).toString();
    const auto scope = settings.value(QStringLiteral("scope")).toString();
    const auto display = settings.value(QStringLiteral("display")).toString();
    return settings.size() == 3
        && (duration == u"15" || duration == u"30" || duration == u"60"
            || duration == u"120" || duration == u"indefinite")
        && (scope == u"both" || scope == u"display" || scope == u"suspend")
        && (display == u"icon" || display == u"icon-remaining");
}

QJsonObject nightLightWidgetDefaults()
{
    return {{QStringLiteral("display"), QStringLiteral("icon")}};
}

bool isValidNightLightWidgetSettings(const QJsonObject &settings)
{
    const auto display = settings.value(QStringLiteral("display")).toString();
    return settings.size() == 1 && (display == u"icon" || display == u"icon-temperature");
}

QJsonObject scratchPadWidgetDefaults()
{
    return {{QStringLiteral("showIndicator"), true}};
}

bool isValidScratchPadWidgetSettings(const QJsonObject &settings)
{
    return settings.size() == 1 && settings.value(QStringLiteral("showIndicator")).isBool();
}

QJsonObject weatherWidgetDefaults()
{
    return {
        {QStringLiteral("display"), QStringLiteral("temperature")},
        {QStringLiteral("placeId"), QStringLiteral("")},
        {QStringLiteral("showUnit"), false},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("order"), QStringLiteral("icon-first")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("emphasis"), QStringLiteral("equal")},
    };
}

bool isValidWeatherWidgetSettings(const QJsonObject &settings)
{
    const auto display = settings.value(QStringLiteral("display")).toString();
    static const QRegularExpression placePattern(QStringLiteral(R"(\A(?:[cp]-[0-9a-f]{20})?\z)"));
    const auto placeId = settings.value(QStringLiteral("placeId"));
    return settings.size() == (placeId.isUndefined() ? 6 : 7)
        && (placeId.isUndefined() || (placeId.isString() && placePattern.match(placeId.toString()).hasMatch()))
        && (display == u"icon" || display == u"temperature" || display == u"feels")
        && settings.value(QStringLiteral("showUnit")).isBool()
        && isStackAlignment(settings.value(QStringLiteral("stackAlignment")))
        && hasValidIconLayout(settings);
}

QJsonObject systemMonitorWidgetDefaults()
{
    return {
        {QStringLiteral("metrics"), QStringLiteral("both")},
        {QStringLiteral("display"), QStringLiteral("percent")},
        {QStringLiteral("graphWidth"), QStringLiteral("48")},
        {QStringLiteral("graphHistory"), QStringLiteral("30")},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("order"), QStringLiteral("icon-first")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("emphasis"), QStringLiteral("equal")},
        {QStringLiteral("refresh"), QStringLiteral("live")},
        {QStringLiteral("showGraphs"), true},
        {QStringLiteral("showTemperature"), true},
        {QStringLiteral("showFrequency"), true},
        {QStringLiteral("showCores"), true},
        {QStringLiteral("showMemoryDetails"), true},
        {QStringLiteral("showVirtualMachines"), false},
        {QStringLiteral("showGpu"), true},
        {QStringLiteral("gpuDevice"), QStringLiteral("auto")},
        {QStringLiteral("showStorage"), true},
        {QStringLiteral("storageDevice"), QStringLiteral("auto")},
        {QStringLiteral("showDriveHealth"), true},
        {QStringLiteral("driveWarnings"), true},
        {QStringLiteral("driveTemperature"), QStringLiteral("70")},
        {QStringLiteral("showSensors"), true},
        {QStringLiteral("sensorTemperature"), QStringLiteral("off")},
        {QStringLiteral("sensorFanMinimum"), QStringLiteral("off")},
        {QStringLiteral("sensorOverrides"), QStringLiteral("{}")},
        {QStringLiteral("showApplications"), true},
        {QStringLiteral("applicationSort"), QStringLiteral("cpu")},
        {QStringLiteral("applicationLimit"), QStringLiteral("5")},
        {QStringLiteral("showCpu"), true},
        {QStringLiteral("showMemory"), true},
        {QStringLiteral("sectionOrder"), QString::fromLatin1(monitorSections)},
        {QStringLiteral("expandedSections"), QStringLiteral("cpu,memory,storage,gpu,virtualMachines")},
    };
}

bool isValidSystemMonitorSections(const QJsonObject &settings)
{
    const auto order = settings.value(QStringLiteral("sectionOrder")).toString();
    const auto expanded = settings.value(QStringLiteral("expandedSections"));
    const QLatin1StringView sections(monitorSections);
    if (order.size() != sections.size() || !expanded.isString() || expanded.toString().size() > sections.size())
        return false;

    auto remaining = sections.toString().split(u',');
    const auto ordered = order.split(u',');
    for (const auto &id : ordered) {
        if (!remaining.removeOne(id))
            return false;
    }
    if (!remaining.isEmpty())
        return false;

    // A hidden section retains its expansion preference for when it returns.
    if (!expanded.toString().isEmpty()) {
        auto available = ordered;
        const auto selected = expanded.toString().split(u',');
        for (const auto &id : selected) {
            if (!available.removeOne(id))
                return false;
        }
    }
    return true;
}

bool isValidStorageSelection(QStringView selection)
{
    // hyprhwmon reports whole drives, never partitions or filesystem paths.
    static const QRegularExpression diskName(
        QStringLiteral(R"(\A(?:sd[a-z]+|vd[a-z]+|xvd[a-z]+|nvme[0-9]+n[0-9]+|mmcblk[0-9]+)\z)"));
    return selection == u"auto" || selection == u"all"
        || (selection.size() <= 31 && diskName.matchView(selection).hasMatch());
}

bool isValidSystemMonitorWidgetSettings(const QJsonObject &settings)
{
    const auto metrics = settings.value(QStringLiteral("metrics")).toString();
    const auto display = settings.value(QStringLiteral("display")).toString();
    const auto graphWidth = settings.value(QStringLiteral("graphWidth")).toString();
    const auto graphHistory = settings.value(QStringLiteral("graphHistory")).toString();
    const auto refresh = settings.value(QStringLiteral("refresh")).toString();
    const auto device = settings.value(QStringLiteral("gpuDevice")).toString();
    const auto temperature = settings.value(QStringLiteral("driveTemperature")).toString();
    const auto sensorTemp = settings.value(QStringLiteral("sensorTemperature")).toString();
    const auto fan = settings.value(QStringLiteral("sensorFanMinimum")).toString();
    const auto sort = settings.value(QStringLiteral("applicationSort")).toString();
    const auto limit = settings.value(QStringLiteral("applicationLimit")).toString();
    static const QRegularExpression pciAddress(QStringLiteral(R"(\A[0-9a-f]{4}:[0-9a-f]{2}:[01][0-9a-f]\.[0-7]\z)"));
    return settings.size() == 33
        && settings.value(QStringLiteral("showCpu")).isBool()
        && settings.value(QStringLiteral("showMemory")).isBool()
        && isValidSystemMonitorSections(settings)
        && settings.value(QStringLiteral("showApplications")).isBool()
        && (sort == u"cpu" || sort == u"memory")
        && (limit == u"3" || limit == u"5" || limit == u"10" || limit == u"15")
        && settings.value(QStringLiteral("showSensors")).isBool()
        && (sensorTemp == u"off" || sensorTemp == u"60" || sensorTemp == u"70" || sensorTemp == u"80"
            || sensorTemp == u"85" || sensorTemp == u"90" || sensorTemp == u"100")
        && (fan == u"off" || fan == u"1" || fan == u"300" || fan == u"500" || fan == u"800"
            || fan == u"1000" || fan == u"1500")
        && validSensorOverrides(settings.value(QStringLiteral("sensorOverrides")).toString())
        && settings.value(QStringLiteral("showStorage")).isBool()
        && isValidStorageSelection(settings.value(QStringLiteral("storageDevice")).toString())
        && settings.value(QStringLiteral("showDriveHealth")).isBool()
        && settings.value(QStringLiteral("driveWarnings")).isBool()
        && (temperature == u"off" || temperature == u"50" || temperature == u"60"
            || temperature == u"70" || temperature == u"80" || temperature == u"90")
        && (metrics == u"both" || metrics == u"cpu" || metrics == u"memory" || metrics == u"gpu" || metrics == u"all")
        && (device == u"auto" || pciAddress.match(device).hasMatch())
        && settings.value(QStringLiteral("showGpu")).isBool()
        && (display == u"icon" || display == u"percent" || display == u"usage"
            || display == u"graph" || display == u"graph-percent")
        && (graphWidth == u"32" || graphWidth == u"48" || graphWidth == u"64" || graphWidth == u"80")
        && (graphHistory == u"15" || graphHistory == u"30" || graphHistory == u"60")
        && hasValidIconLayout(settings) && isStackAlignment(settings.value(QStringLiteral("stackAlignment")))
        && (refresh == u"live" || refresh == u"2s" || refresh == u"5s")
        && settings.value(QStringLiteral("showGraphs")).isBool()
        && settings.value(QStringLiteral("showTemperature")).isBool()
        && settings.value(QStringLiteral("showFrequency")).isBool()
        && settings.value(QStringLiteral("showCores")).isBool()
        && settings.value(QStringLiteral("showMemoryDetails")).isBool()
        && settings.value(QStringLiteral("showVirtualMachines")).isBool();
}

QJsonObject mediaWidgetDefaults()
{
    return {
        {QStringLiteral("display"), QStringLiteral("artist-title")},
        {QStringLiteral("showArtwork"), true},
        {QStringLiteral("hideWhenInactive"), true},
        {QStringLiteral("maxWidth"), 220},
    };
}

bool isValidMediaWidgetSettings(const QJsonObject &settings)
{
    const auto display = settings.value(QStringLiteral("display")).toString();
    return settings.size() == 4 && (display == u"icon" || display == u"title" || display == u"artist-title")
        && settings.value(QStringLiteral("showArtwork")).isBool()
        && settings.value(QStringLiteral("hideWhenInactive")).isBool()
        && isExactInteger(settings.value(QStringLiteral("maxWidth")), 100, 400);
}

QJsonObject bluetoothWidgetDefaults()
{
    return {
        {QStringLiteral("display"), QStringLiteral("icon")},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("order"), QStringLiteral("icon-first")},
        {QStringLiteral("emphasis"), QStringLiteral("equal")},
    };
}

bool isValidBluetoothWidgetSettings(const QJsonObject &settings)
{
    // The original Bluetooth widget published only an icon and no settings.
    if (settings.isEmpty()) return true;
    const auto display = settings.value(QStringLiteral("display")).toString();
    return settings.size() == 5 && (display == u"icon" || display == u"count" || display == u"battery")
        && hasValidIconLayout(settings) && isStackAlignment(settings.value(QStringLiteral("stackAlignment")));
}

QJsonObject powerWidgetDefaults()
{
    return {
        {QStringLiteral("showLock"), true},
        {QStringLiteral("showSuspend"), true},
        {QStringLiteral("showHibernate"), true},
        {QStringLiteral("showLogout"), true},
        {QStringLiteral("showReboot"), true},
        {QStringLiteral("showPowerOff"), true},
        {QStringLiteral("confirmActions"), true},
    };
}

bool isValidPowerWidgetSettings(const QJsonObject &settings)
{
    const auto defaults = powerWidgetDefaults();
    return settings.keys() == defaults.keys()
        && std::ranges::all_of(settings, [](const QJsonValue &value) { return value.isBool(); });
}

QJsonObject networkWidgetDefaults()
{
    return {
        {QStringLiteral("face"), QStringLiteral("icon")},
        {QStringLiteral("unit"), QStringLiteral("bytes")},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("showTraffic"), false},
        {QStringLiteral("showUsage"), false},
    };
}

bool isValidNetworkWidgetSettings(const QJsonObject &settings)
{
    if (settings.isEmpty())
        return true;
    const auto face = settings.value(QStringLiteral("face")).toString();
    const auto unit = settings.value(QStringLiteral("unit")).toString();
    const auto layout = settings.value(QStringLiteral("layout")).toString();
    return settings.size() == 6
        && (face == u"icon" || face == u"name" || face == u"rates" || face == u"graph")
        && (unit == u"bytes" || unit == u"bits") && (layout == u"inline" || layout == u"stacked")
        && isStackAlignment(settings.value(QStringLiteral("stackAlignment")))
        && settings.value(QStringLiteral("showTraffic")).isBool()
        && settings.value(QStringLiteral("showUsage")).isBool();
}

QJsonObject statusWidgetDefaults(QStringView componentId)
{
    if (componentId == QLatin1StringView(activeWindowComponentId))
        return activeWindowWidgetDefaults();
    if (componentId == QLatin1StringView(privacyIndicatorComponentId))
        return privacyIndicatorWidgetDefaults();
    if (componentId == QLatin1StringView(keyboardLayoutComponentId))
        return keyboardLayoutWidgetDefaults();
    if (componentId == QLatin1StringView(keepAwakeComponentId))
        return keepAwakeWidgetDefaults();
    if (componentId == QLatin1StringView(nightLightComponentId))
        return nightLightWidgetDefaults();
    if (componentId == QLatin1StringView(scratchPadComponentId))
        return scratchPadWidgetDefaults();
    if (componentId == QLatin1StringView(weatherComponentId))
        return weatherWidgetDefaults();
    if (componentId == QLatin1StringView(systemMonitorComponentId))
        return systemMonitorWidgetDefaults();
    if (componentId == QLatin1StringView(mediaComponentId))
        return mediaWidgetDefaults();
    if (componentId == QLatin1StringView(bluetoothComponentId))
        return bluetoothWidgetDefaults();
    if (isAudioWidget(componentId))
        return audioWidgetDefaults();
    if (componentId == QLatin1StringView(powerComponentId))
        return powerWidgetDefaults();
    return componentId == QLatin1StringView(networkComponentId) ? networkWidgetDefaults() : QJsonObject{};
}

bool isValidStatusWidgetSettings(QStringView componentId, const QJsonObject &settings)
{
    if (componentId == QLatin1StringView(activeWindowComponentId))
        return isValidActiveWindowWidgetSettings(settings);
    if (componentId == QLatin1StringView(privacyIndicatorComponentId))
        return isValidPrivacyIndicatorWidgetSettings(settings);
    if (componentId == QLatin1StringView(keyboardLayoutComponentId))
        return isValidKeyboardLayoutWidgetSettings(settings);
    if (componentId == QLatin1StringView(keepAwakeComponentId))
        return isValidKeepAwakeWidgetSettings(settings);
    if (componentId == QLatin1StringView(nightLightComponentId))
        return isValidNightLightWidgetSettings(settings);
    if (componentId == QLatin1StringView(scratchPadComponentId))
        return isValidScratchPadWidgetSettings(settings);
    if (componentId == QLatin1StringView(weatherComponentId))
        return isValidWeatherWidgetSettings(settings);
    if (componentId == QLatin1StringView(systemMonitorComponentId))
        return isValidSystemMonitorWidgetSettings(settings);
    if (componentId == QLatin1StringView(mediaComponentId))
        return isValidMediaWidgetSettings(settings);
    if (componentId == QLatin1StringView(bluetoothComponentId))
        return isValidBluetoothWidgetSettings(settings);
    if (isAudioWidget(componentId))
        return isValidAudioWidgetSettings(settings);
    if (componentId == QLatin1StringView(powerComponentId))
        return isValidPowerWidgetSettings(settings);
    return componentId == QLatin1StringView(networkComponentId) ? isValidNetworkWidgetSettings(settings) : settings.isEmpty();
}

QJsonObject timeDefaultSettings()
{
    return {
        {QStringLiteral("displayMode"), QStringLiteral("date-time")},
        {QStringLiteral("layout"), QStringLiteral("inline")},
        {QStringLiteral("stackAlignment"), QStringLiteral("center")},
        {QStringLiteral("order"), QStringLiteral("time-first")},
        {QStringLiteral("emphasis"), QStringLiteral("equal")},
        {QStringLiteral("dateStyle"), QStringLiteral("short")},
        {QStringLiteral("customDateFormat"), QStringLiteral("yyyy-MM-dd")},
        {QStringLiteral("clickAction"), QStringLiteral("calendar")},
        {QStringLiteral("showLocalEvents"), true},
        {QStringLiteral("sharedCalendars"), QJsonArray{}},
    };
}

QJsonObject legacyTimeSettings()
{
    auto settings = timeDefaultSettings();
    settings.insert(QStringLiteral("displayMode"), QStringLiteral("time"));
    settings.insert(QStringLiteral("clickAction"), QStringLiteral("time-settings"));
    return settings;
}

bool isValidTimeSettings(const QJsonObject &settings)
{
    // Plans published by the original Time widget carry no per-instance options.
    if (settings.isEmpty()) return true;
    QStringList keys{QStringLiteral("displayMode"), QStringLiteral("dateStyle"),
                     QStringLiteral("customDateFormat")};
    // The first Date & Time package always opened Time settings and had no action key.
    if (settings.contains(QStringLiteral("clickAction"))) {
        const auto action = settings.value(QStringLiteral("clickAction")).toString();
        if (action != QStringLiteral("calendar") && action != QStringLiteral("time-settings"))
            return false;
        keys.append(QStringLiteral("clickAction"));
    }
    if (settings.contains(QStringLiteral("layout"))) {
        const auto layout = settings.value(QStringLiteral("layout")).toString();
        const auto order = settings.value(QStringLiteral("order")).toString();
        const auto emphasis = settings.value(QStringLiteral("emphasis")).toString();
        if (!settings.contains(QStringLiteral("clickAction"))
            || (layout != QStringLiteral("inline") && layout != QStringLiteral("stacked"))
            || (order != QStringLiteral("time-first") && order != QStringLiteral("date-first"))
            || (emphasis != QStringLiteral("equal") && emphasis != QStringLiteral("time")
                && emphasis != QStringLiteral("date"))) {
            return false;
        }
        keys.append({QStringLiteral("layout"), QStringLiteral("order"), QStringLiteral("emphasis")});
    }
    if (settings.contains(QStringLiteral("showLocalEvents"))) {
        if (!settings.value(QStringLiteral("showLocalEvents")).isBool() || !settings.contains(QStringLiteral("layout")))
            return false;
        keys.append(QStringLiteral("showLocalEvents"));
    }
    if (settings.contains(QStringLiteral("sharedCalendars"))) {
        if (!settings.contains(QStringLiteral("showLocalEvents"))
            || !isValidUuidList(settings.value(QStringLiteral("sharedCalendars"))))
            return false;
        keys.append(QStringLiteral("sharedCalendars"));
    }
    if (settings.contains(QStringLiteral("stackAlignment"))) {
        if (!settings.contains(QStringLiteral("sharedCalendars"))
            || !isStackAlignment(settings.value(QStringLiteral("stackAlignment"))))
            return false;
        keys.append(QStringLiteral("stackAlignment"));
    }
    if (!hasExactKeys(settings, keys))
        return false;
    const auto mode = settings.value(QStringLiteral("displayMode")).toString();
    const auto style = settings.value(QStringLiteral("dateStyle")).toString();
    const auto format = settings.value(QStringLiteral("customDateFormat")).toString();
    return (mode == QStringLiteral("date-time") || mode == QStringLiteral("date")
            || mode == QStringLiteral("time"))
        && (style == QStringLiteral("short") || style == QStringLiteral("long")
            || style == QStringLiteral("custom"))
        && !format.isEmpty() && format.size() <= 64
        && std::ranges::none_of(format, [](const QChar ch) {
            return ch.category() == QChar::Other_Control;
        });
}

QJsonObject calendardDefaultSettings()
{
    return {
        {QStringLiteral("defaultView"), QStringLiteral("month")},
        {QStringLiteral("weekStart"), QStringLiteral("follow-region")},
        {QStringLiteral("defaultDurationMinutes"), 60},
    };
}

bool isValidCalendardSettings(const QJsonObject &settings)
{
    if (!hasExactKeys(settings, {QStringLiteral("defaultView"), QStringLiteral("weekStart"),
                                QStringLiteral("defaultDurationMinutes")})) {
        return false;
    }
    const auto week = settings.value(QStringLiteral("weekStart"));
    const auto duration = settings.value(QStringLiteral("defaultDurationMinutes"));
    const auto view = settings.value(QStringLiteral("defaultView"));
    return view.isString()
        && QStringList{QStringLiteral("month"), QStringLiteral("week"),
                       QStringLiteral("day"), QStringLiteral("agenda")}.contains(view.toString())
        && week.isString()
        && (week.toString() == QStringLiteral("follow-region")
            || week.toString() == QStringLiteral("monday")
            || week.toString() == QStringLiteral("sunday"))
        && isExactInteger(duration, 30, 120)
        && duration.toInteger() % 30 == 0;
}

QJsonObject emaildDefaultSettings()
{
    return {};
}

bool isValidEmaildSettings(const QJsonObject &settings)
{
    return settings.isEmpty();
}

QJsonObject workspaceSwitcherDefaultSettings()
{
    return {
        {QStringLiteral("showIdentifiers"), true},
        {QStringLiteral("showNames"), false},
        {QStringLiteral("showApplications"), false},
        {QStringLiteral("maximumApplications"), 3},
        {QStringLiteral("occupiedOnly"), false},
        {QStringLiteral("scrollMode"), QStringLiteral("disabled")},
    };
}

bool isValidWorkspaceSwitcherSettings(const QJsonObject &settings)
{
    if (!hasExactKeys(
            settings,
            {
                QStringLiteral("showIdentifiers"),
                QStringLiteral("showNames"),
                QStringLiteral("showApplications"),
                QStringLiteral("maximumApplications"),
                QStringLiteral("occupiedOnly"),
                QStringLiteral("scrollMode"),
            }
        )) {
        return false;
    }

    const auto showIdentifiers = settings.value(
        QStringLiteral("showIdentifiers")
    );
    const auto showNames = settings.value(QStringLiteral("showNames"));
    const auto showApplications = settings.value(
        QStringLiteral("showApplications")
    );
    const auto maximumApplications = settings.value(
        QStringLiteral("maximumApplications")
    );
    const auto occupiedOnly = settings.value(QStringLiteral("occupiedOnly"));
    const auto scrollMode = settings.value(QStringLiteral("scrollMode"));

    if (!showIdentifiers.isBool() || !showNames.isBool()) {
        return false;
    }
    if (!showApplications.isBool()
        || !isExactInteger(maximumApplications, 1, 5)
        || !occupiedOnly.isBool()
        || !scrollMode.isString()) {
        return false;
    }

    const auto scroll = scrollMode.toString();
    return scroll == QStringLiteral("disabled")
        || scroll == QStringLiteral("normal")
        || scroll == QStringLiteral("reversed");
}

} // namespace HyprShelld::Components
