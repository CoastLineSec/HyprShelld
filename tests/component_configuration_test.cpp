#include "component_config_test_fixture.h"
#include "componentd/system_catalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtTest>

#include <algorithm>

using namespace HyprShelld;

namespace {

QByteArray defaultsBytes()
{
    return Tests::readBytes(QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE));
}

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(
        QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)
    );
}

QByteArray encode(QJsonObject object)
{
    auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    return bytes;
}

Components::ConfigurationCatalogEntry declarativeCatalogEntry(
    const QString &packageDigest
)
{
    return {
        .packageDigest = packageDigest,
        .type = Components::ComponentType::BarWidget,
        .origin = Components::ComponentOrigin::User,
        .settingsSchema = {},
        .requestedCapabilities = {},
        .componentApiVersion = QString::fromLatin1(
            Components::currentComponentApiVersion
        ),
        .runtimeKind = Components::RuntimeKind::DeclarativeV1,
        .dependencyIds = {},
        .activationSupported = true,
        .declarativeRuntime = QByteArrayLiteral(
            R"({"documentVersion":1,"text":{"literal":"Clock"},"type":"text-pill"})"
        ),
    };
}

Components::ConfigurationCatalogEntry settingDeclarativeCatalogEntry(
    const QString &packageDigest
)
{
    const auto schema = Components::parseSettingsSchema(QByteArrayView(
        QByteArrayLiteral(R"({"schemaVersion":1,"settings":[{"key":"label","scope":"component","type":"string","label":"Label","description":"Text shown in the pill.","group":"appearance","order":1,"default":"Clock","minimumLength":1,"maximumLength":64}]})")
    ));
    Q_ASSERT(schema);
    auto entry = declarativeCatalogEntry(packageDigest);
    entry.settingsSchema = *schema.value;
    entry.declarativeRuntime = QByteArrayLiteral(
        R"({"documentVersion":1,"text":{"setting":"label"},"type":"text-pill"})"
    );
    return entry;
}

} // namespace

class ComponentConfigurationTest final : public QObject {
    Q_OBJECT

private slots:
    void sharedCalendarSelectionsAreBoundedCanonicalAndUnique()
    {
        const auto timeId = QString::fromLatin1(Components::timeComponentId);
        const auto schema = catalog().entries.value(timeId).settingsSchema;
        const auto selected = schema.find(QStringLiteral("sharedCalendars"));
        QVERIFY(selected);
        QCOMPARE(selected->defaultValue, QJsonValue(QJsonArray{}));
        const auto id = QStringLiteral("bccb07d3-c379-42e1-b082-cb7770aa968e");
        const QJsonArray rejected{
            id, QJsonArray{id, id}, QJsonArray{id.toUpper()}, QJsonArray{QStringLiteral("{") + id + QStringLiteral("}")},
            QJsonArray{QStringLiteral("00000000-0000-0000-0000-000000000000")},
            QJsonArray{false}, QJsonArray{QStringLiteral("https://example.test/calendar")},
        };
        for (const auto &value : rejected)
            QVERIFY(!Components::normalizeSettingValue(*selected, value));
        QJsonArray sources;
        for (int index = 1; index <= 256; ++index)
            sources.append(QStringLiteral("00000000-0000-4000-8000-%1").arg(index, 12, 16, QLatin1Char('0')));
        QVERIFY(Components::normalizeSettingValue(*selected, sources));
        auto defaults = Components::parseComponentConfiguration(defaultsBytes(), catalog());
        QVERIFY(defaults);
        const auto clock = QString::fromLatin1(Components::timeDefaultInstanceId);
        defaults.value->instances[clock].settings.insert(QStringLiteral("sharedCalendars"), sources);
        const auto roundTrip = Components::parseComponentConfiguration(
            Components::serializeComponentConfiguration(*defaults.value), catalog()
        );
        QVERIFY(roundTrip);
        QCOMPARE(*roundTrip.value, *defaults.value);
        sources.append(id);
        QVERIFY(!Components::normalizeSettingValue(*selected, sources));
    }

    void activeWindowSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::activeWindowComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto instance = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, instance, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::activeWindowWidgetDefaults());
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));

        for (const auto &definition : schema.settings) {
            const auto &key = definition.key;
            for (const auto &option : definition.options) {
                auto settings = *defaults.value;
                settings[key] = option.value;
                QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
            }
            auto invalid = *defaults.value;
            invalid[key] = QStringLiteral("unknown");
            QVERIFY(!Components::normalizeSettings(schema, instance, invalid));
            QVERIFY(!Components::isValidActiveWindowWidgetSettings(invalid));
            invalid.remove(key);
            QVERIFY(!Components::isValidActiveWindowWidgetSettings(invalid));
        }
        for (const auto width : {99.0, 100.5, 501.0}) {
            auto invalid = *defaults.value;
            invalid[QStringLiteral("maxWidth")] = width;
            QVERIFY(!Components::normalizeSettings(schema, instance, invalid));
            QVERIFY(!Components::isValidActiveWindowWidgetSettings(invalid));
        }
        for (const int width : {100, 257, 500}) {
            auto settings = *defaults.value;
            settings[QStringLiteral("maxWidth")] = width;
            settings[QStringLiteral("showIcon")] = false;
            settings[QStringLiteral("showTitle")] = false;
            QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
            const auto normalized = Components::normalizeSettings(schema, instance, settings);
            QVERIFY(normalized);
            QCOMPARE(*normalized.value, settings);
        }
        auto unexpected = *defaults.value;
        unexpected.insert(QStringLiteral("title"), QStringLiteral("Private window title"));
        QVERIFY(!Components::normalizeSettings(schema, instance, unexpected));
        QVERIFY(!Components::isValidActiveWindowWidgetSettings(unexpected));
    }

    void keepAwakeSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::keepAwakeComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        const QJsonObject expected{{"duration", "60"}, {"scope", "both"}, {"display", "icon"}};
        QCOMPARE(*defaults.value, expected);
        QCOMPARE(Components::statusWidgetDefaults(id), expected);
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, expected));

        for (const auto &duration : QJsonArray{"15", "30", "60", "120", "indefinite"}) {
            for (const auto &policy : QJsonArray{"display", "suspend", "both"}) {
                for (const auto &display : QJsonArray{"icon", "icon-remaining"}) {
                    const QJsonObject settings{{"duration", duration}, {"scope", policy}, {"display", display}};
                    const auto result = Components::normalizeSettings(schema, scope, settings);
                    QVERIFY(result);
                    QCOMPARE(*result.value, settings);
                    QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
                }
            }
        }
        for (const auto &key : expected.keys()) {
            auto settings = expected;
            settings.remove(key);
            QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
            for (const auto &value : QJsonArray{60, "0", "unknown", false}) {
                settings[key] = value;
                QVERIFY(!Components::normalizeSettings(schema, scope, settings));
                QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
            }
        }
        auto settings = expected;
        settings.insert(QStringLiteral("active"), true);
        QVERIFY(!Components::normalizeSettings(schema, scope, settings));
        QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
    }

    void nightLightSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::nightLightComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::nightLightWidgetDefaults());
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));

        const auto key = QStringLiteral("display");
        for (const auto &value : QJsonArray{"icon", "icon-temperature", false, "invalid", 42}) {
            const QJsonObject settings{{key, value}};
            const auto accepted = value.toString() == u"icon" || value.toString() == u"icon-temperature";
            QCOMPARE(bool(Components::normalizeSettings(schema, scope, settings)), accepted);
            QCOMPARE(Components::isValidStatusWidgetSettings(id, settings), accepted);
        }
        auto extra = *defaults.value;
        extra.insert(QStringLiteral("temperature"), 4500);
        QVERIFY(!Components::normalizeSettings(schema, scope, extra));
        QVERIFY(!Components::isValidNightLightWidgetSettings(extra));
    }

    void weatherSchemaMatchesBarSettings()
    {
        const auto id = QString::fromLatin1(Components::weatherComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::weatherWidgetDefaults());
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));
        QJsonObject candidate = *defaults.value;
        candidate.insert(QStringLiteral("placeId"), QStringLiteral("c-0123456789abcdef0123"));
        candidate.insert(QStringLiteral("showUnit"), true);
        candidate.insert(QStringLiteral("stackAlignment"), QStringLiteral("right"));
        candidate.insert(QStringLiteral("layout"), QStringLiteral("stacked"));
        for (const auto &v : QJsonArray{"temperature", "feels", "icon", "invalid", 3, QJsonValue::Null}) {
            candidate.insert(QStringLiteral("display"), v);
            const bool valid = v.isString() && v.toString() != u"invalid";
            QCOMPARE(bool(Components::normalizeSettings(schema, scope, candidate)), valid);
            QCOMPARE(Components::isValidStatusWidgetSettings(id, candidate), valid);
        }
        candidate = *defaults.value;
        candidate.insert(QStringLiteral("latitude"), 40.0);
        QVERIFY(!Components::normalizeSettings(schema, scope, candidate));
        QVERIFY(!Components::isValidWeatherWidgetSettings(candidate));
        candidate = *defaults.value;
        candidate.insert(QStringLiteral("placeId"), QStringLiteral("p-0123456789abcdef0123"));
        QVERIFY(Components::isValidWeatherWidgetSettings(candidate));
        candidate.insert(QStringLiteral("placeId"), QStringLiteral("42.34,-90.64"));
        QVERIFY(!Components::isValidWeatherWidgetSettings(candidate));
    }

    void scratchPadSettingsContainOnlyTheIndicatorPreference()
    {
        const auto id = QString::fromLatin1(Components::scratchPadComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::scratchPadWidgetDefaults());
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        const auto key = QStringLiteral("showIndicator");
        QCOMPARE(defaults.value->value(key), QJsonValue(true));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));
        for (const auto &value : QJsonArray{true, false, "true", 1, QJsonValue::Null}) {
            const QJsonObject settings{{key, value}};
            QCOMPARE(bool(Components::normalizeSettings(schema, scope, settings)), value.isBool());
            QCOMPARE(Components::isValidStatusWidgetSettings(id, settings), value.isBool());
        }
        auto extra = *defaults.value;
        extra.insert(QStringLiteral("text"), QStringLiteral("private note"));
        QVERIFY(!Components::normalizeSettings(schema, scope, extra));
        QVERIFY(!Components::isValidScratchPadWidgetSettings(extra));
    }

    void privacyIndicatorOnlyAcceptsInstancePreferences()
    {
        const auto live = catalog();
        const auto id = QString::fromLatin1(Components::privacyIndicatorComponentId);
        const auto entry = live.entries.value(id);
        const auto defaults = Components::normalizeSettings(entry.settingsSchema, Components::SettingScope::Instance, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::privacyIndicatorWidgetDefaults());
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(entry.settingsSchema, Components::SettingScope::Component, *defaults.value));

        auto config = Components::parseComponentConfiguration(defaultsBytes(), live);
        QVERIFY(config);
        QVERIFY(!config.value->components.contains(id));
        const auto instance = QStringLiteral("c0734533-c2a5-4bab-9cad-ad270b092295");
        config.value->components.insert(id, {.packageDigest = entry.packageDigest, .enabled = true});
        config.value->instances.insert(instance, {.componentId = id, .enabled = true, .settings = *defaults.value});
        config.value->bars[QString::fromLatin1(Components::defaultBarLayoutId)].end.append(instance);
        auto &settings = config.value->instances[instance].settings;
        const auto parse = [&] {
            return Components::parseComponentConfiguration(
                Components::serializeComponentConfiguration(*config.value), live);
        };
        const auto idle = QStringLiteral("idleColor");
        const auto capture = QStringLiteral("captureColor");
        const auto usb = QStringLiteral("checkUsbCameras");
        QCOMPARE(settings.value(QStringLiteral("showIdle")), QJsonValue(true));
        QCOMPARE(settings.value(usb), QJsonValue(false));
        QCOMPARE(settings.value(idle).toString(), QStringLiteral("gray"));
        QCOMPARE(settings.value(capture).toString(), QStringLiteral("amber"));
        settings[QStringLiteral("showIdle")] = false;
        settings[usb] = true;
        for (const auto &color : Components::privacyIndicatorColors()) {
            settings[idle] = color;
            settings[capture] = QStringLiteral("#a8b9cf");
            QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
            const auto checked = parse();
            QVERIFY(checked);
            QCOMPARE(checked.value->instances.value(instance).settings, settings);
        }
        for (const auto &key : {idle, capture}) {
            for (const auto &bad : QJsonArray{"#fff", "#00000000", "#ab12GG", "#FFFFFF", "red", "invalid",
                                              " primary", "amber\n", false, 1, QJsonValue::Null}) {
                settings = *defaults.value;
                settings[key] = bad;
                QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
                QVERIFY(!parse());
            }
        }
        for (const auto &key : {QStringLiteral("showIdle"), usb}) {
            for (const auto &bad : QJsonArray{"true", "false", 1, QJsonValue::Null}) {
                settings = *defaults.value;
                settings[key] = bad;
                QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
                QVERIFY(!parse());
            }
        }
        settings = *defaults.value;
        settings[QStringLiteral("appName")] = QStringLiteral("Example");
        QVERIFY(!Components::isValidStatusWidgetSettings(id, settings));
        QVERIFY(!parse());
    }

    void keyboardLayoutSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::keyboardLayoutComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::keyboardLayoutWidgetDefaults());
        QCOMPARE(defaults.value->value(QStringLiteral("keyboard")), QJsonValue(QStringLiteral("")));
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));

        for (const auto *display : {"code", "name", "icon", "icon-code"}) {
            for (int flags = 0; flags < 4; ++flags) {
                const QJsonObject settings{
                    {QStringLiteral("display"), QString::fromLatin1(display)},
                    {QStringLiteral("showCapsLock"), bool(flags & 1)},
                    {QStringLiteral("showNumLock"), bool(flags & 2)},
                };
                const auto normalized = Components::normalizeSettings(schema, scope, settings);
                QVERIFY(normalized);
                QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
                auto current = settings;
                current.insert(QStringLiteral("keyboard"), QStringLiteral(""));
                QCOMPARE(*normalized.value, current);
                QVERIFY(Components::isValidStatusWidgetSettings(id, current));
            }
        }

        for (const auto &key : defaults.value->keys()) {
            if (key == u"keyboard")
                continue;
            auto invalid = *defaults.value;
            invalid[key] = QStringLiteral("unknown");
            QVERIFY(!Components::normalizeSettings(schema, scope, invalid));
            QVERIFY(!Components::isValidKeyboardLayoutWidgetSettings(invalid));
            invalid.remove(key);
            QVERIFY(!Components::isValidKeyboardLayoutWidgetSettings(invalid));
        }
        auto unexpected = *defaults.value;
        unexpected.insert(QStringLiteral("layout"), QStringLiteral("de"));
        QVERIFY(!Components::normalizeSettings(schema, scope, unexpected));
        QVERIFY(!Components::isValidKeyboardLayoutWidgetSettings(unexpected));
    }

    void keyboardLayoutAcceptsOnlyExactDeviceTokens()
    {
        const auto live = catalog();
        auto config = Components::parseComponentConfiguration(defaultsBytes(), live);
        QVERIFY(config);
        const auto id = QString::fromLatin1(Components::keyboardLayoutComponentId);
        const auto instance = QStringLiteral("5bf1b129-5319-46d7-a84f-19d838db4ef6");
        config.value->components.insert(id, {.packageDigest = live.entries.value(id).packageDigest, .enabled = true});
        config.value->instances.insert(instance, {.componentId = id, .enabled = true,
                                                  .settings = Components::keyboardLayoutWidgetDefaults()});
        config.value->bars[QString::fromLatin1(Components::defaultBarLayoutId)].end.append(instance);
        auto &settings = config.value->instances[instance].settings;
        const auto parse = [&] {
            return Components::parseComponentConfiguration(
                Components::serializeComponentConfiguration(*config.value), live);
        };
        const auto key = QStringLiteral("keyboard");
        QVERIFY(!Components::isValidKeyboardSelector(QStringView{}));
        for (const auto &name : {QStringLiteral("at-translated-set-2-keyboard"), QStringLiteral("USB_04:7.2+1"),
                                QStringLiteral("main-1"), QString(256, QLatin1Char('a'))}) {
            settings[key] = name;
            QVERIFY(Components::isValidKeyboardSelector(name));
            QVERIFY(Components::isValidKeyboardLayoutWidgetSettings(settings));
            const auto checked = parse();
            QVERIFY(checked);
            QCOMPARE(checked.value->instances.value(instance).settings, settings);
        }
        for (const auto &value : QJsonArray{
                 QJsonValue::Null, false, 42, QStringLiteral("all"), QStringLiteral("MAIN"),
                 QStringLiteral("active"), QStringLiteral("current"), QStringLiteral(" a"),
                 QStringLiteral("a b"), QStringLiteral("a,b"), QStringLiteral("a;b"),
                 QStringLiteral("a/b"), QStringLiteral("a\n"), QStringLiteral("a\u200bb"),
                 QString(257, QLatin1Char('a'))}) {
            settings[key] = value;
            QVERIFY(!Components::isValidKeyboardLayoutWidgetSettings(settings));
            QVERIFY(!parse());
        }
    }

    void systemMonitorSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::systemMonitorComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::systemMonitorWidgetDefaults());
        QCOMPARE(defaults.value->value(QStringLiteral("display")).toString(), QStringLiteral("percent"));
        QCOMPARE(defaults.value->value(QStringLiteral("graphWidth")).toString(), QStringLiteral("48"));
        QCOMPARE(defaults.value->value(QStringLiteral("graphHistory")).toString(), QStringLiteral("30"));
        QCOMPARE(defaults.value->value(QStringLiteral("showTemperature")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("showFrequency")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("showCores")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("showMemoryDetails")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("showVirtualMachines")), QJsonValue(false));
        QCOMPARE(defaults.value->value(QStringLiteral("showGpu")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("gpuDevice")), QJsonValue(QStringLiteral("auto")));
        QCOMPARE(defaults.value->value(QStringLiteral("showStorage")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("storageDevice")), QJsonValue(QStringLiteral("auto")));
        QCOMPARE(defaults.value->value(QStringLiteral("showDriveHealth")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("driveWarnings")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("driveTemperature")), QJsonValue(QStringLiteral("70")));
        QCOMPARE(defaults.value->value(QStringLiteral("showSensors")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("sensorTemperature")), QJsonValue(QStringLiteral("off")));
        QCOMPARE(defaults.value->value(QStringLiteral("sensorFanMinimum")), QJsonValue(QStringLiteral("off")));
        QCOMPARE(defaults.value->value(QStringLiteral("sensorOverrides")), QJsonValue(QStringLiteral("{}")));
        QCOMPARE(defaults.value->value(QStringLiteral("showApplications")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("applicationSort")), QJsonValue(QStringLiteral("cpu")));
        QCOMPARE(defaults.value->value(QStringLiteral("applicationLimit")), QJsonValue(QStringLiteral("5")));
        QCOMPARE(defaults.value->value(QStringLiteral("showCpu")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("showMemory")), QJsonValue(true));
        QCOMPARE(defaults.value->value(QStringLiteral("sectionOrder")).toString(),
                 QStringLiteral("cpu,memory,storage,sensors,gpu,virtualMachines,applications"));
        QCOMPARE(defaults.value->value(QStringLiteral("expandedSections")).toString(),
                 QStringLiteral("cpu,memory,storage,gpu,virtualMachines"));
        QCOMPARE(*defaults.value, Components::statusWidgetDefaults(id));
        QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, *defaults.value));

        for (const auto &definition : schema.settings) {
            const auto &key = definition.key;
            if (definition.type == Components::SettingType::Boolean) {
                auto settings = *defaults.value;
                settings[key] = !settings.value(key).toBool();
                QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
                const auto normalized = Components::normalizeSettings(schema, scope, settings);
                QVERIFY(normalized);
                QCOMPARE(*normalized.value, settings);
            }
            for (const auto &option : definition.options) {
                auto settings = *defaults.value;
                settings[key] = option.value;
                settings[QStringLiteral("showGraphs")] = false;
                QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
                const auto normalized = Components::normalizeSettings(schema, scope, settings);
                QVERIFY(normalized);
                QCOMPARE(*normalized.value, settings);
            }
            auto invalid = *defaults.value;
            invalid[key] = definition.type == Components::SettingType::String
                ? QString(4097, QLatin1Char('a')) : QStringLiteral("unknown");
            QVERIFY(!Components::normalizeSettings(schema, scope, invalid));
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(invalid));
            invalid.remove(key);
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(invalid));
        }
        for (const auto &key : {QStringLiteral("graphWidth"), QStringLiteral("graphHistory")}) {
            const auto value = defaults.value->value(key).toString();
            for (const auto &bad : {QJsonValue(value.toInt()), QJsonValue(QStringLiteral("0") + value),
                                    QJsonValue(QStringLiteral("45"))}) {
                auto invalid = *defaults.value;
                invalid[key] = bad;
                QVERIFY(!Components::normalizeSettings(schema, scope, invalid));
                QVERIFY(!Components::isValidSystemMonitorWidgetSettings(invalid));
            }
        }
        for (const auto &limit : {QJsonValue(5), QJsonValue(QStringLiteral("05")), QJsonValue(QStringLiteral("0"))}) {
            auto invalid = *defaults.value;
            invalid[QStringLiteral("showApplications")] = false;
            invalid[QStringLiteral("applicationLimit")] = limit;
            QVERIFY(!Components::normalizeSettings(schema, scope, invalid));
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(invalid));
        }
        auto custom = *defaults.value;
        const auto overrides = QStringLiteral("sensorOverrides");
        const auto row = QStringLiteral(R"({"0123456789abcdef0123456789abcdef":%1})");
        custom[overrides] = row.arg(QStringLiteral(R"({"name":"Chassis fan","hidden":true,"muted":true})"));
        QVERIFY(Components::normalizeSettings(schema, scope, custom));
        QVERIFY(Components::isValidSystemMonitorWidgetSettings(custom));
        for (const auto &invalid : {QStringLiteral("[]"), QStringLiteral("{?}"),
                                    QStringLiteral(R"({"hwmon0":{"name":"Fan"}})"),
                                    QStringLiteral(R"({"__proto__":{"hidden":true}})"),
                                    row.arg(QStringLiteral("true")), row.arg(QStringLiteral("{}")),
                                    row.arg(QStringLiteral(R"({"extra":false})")),
                                    row.arg(QStringLiteral(R"({"hidden":1})")),
                                    row.arg(QStringLiteral(R"({"muted":true,"muted":false})")),
                                    row.arg(QStringLiteral(R"({"name":"<b>Fan</b>"})")),
                                    row.arg(QStringLiteral(R"({"name":"\u202eFan"})")),
                                    row.arg(QStringLiteral(R"({"name":"\n"})")),
                                    row.arg(QStringLiteral(R"({"name":"%1"})").arg(QString(49, QLatin1Char('a'))))}) {
            custom[overrides] = invalid;
            QVERIFY2(!Components::isValidSystemMonitorWidgetSettings(custom), qPrintable(invalid));
        }
        for (const auto &invalid : {QJsonValue(70), QJsonValue(QStringLiteral("71")), QJsonValue(QStringLiteral("070"))}) {
            auto settings = *defaults.value;
            settings[QStringLiteral("driveWarnings")] = false;
            settings[QStringLiteral("driveTemperature")] = invalid;
            QVERIFY(!Components::normalizeSettings(schema, scope, settings));
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(settings));
        }
        auto unexpected = *defaults.value;
        unexpected.insert(QStringLiteral("socketPath"), QStringLiteral("/tmp/custom"));
        QVERIFY(!Components::normalizeSettings(schema, scope, unexpected));
        QVERIFY(!Components::isValidSystemMonitorWidgetSettings(unexpected));
    }

    void systemMonitorValidatesSectionLists()
    {
        const auto live = catalog();
        auto config = Components::parseComponentConfiguration(defaultsBytes(), live);
        QVERIFY(config);
        const auto id = QString::fromLatin1(Components::systemMonitorComponentId);
        const auto instance = QStringLiteral("4d1889a8-e26e-4f00-a31f-ccf9d6bfa8f3");
        config.value->components.insert(id, {.packageDigest = live.entries.value(id).packageDigest, .enabled = true});
        config.value->instances.insert(instance, {.componentId = id, .enabled = true,
                                                  .settings = Components::systemMonitorWidgetDefaults()});
        config.value->bars[QString::fromLatin1(Components::defaultBarLayoutId)].end.append(instance);
        auto &settings = config.value->instances[instance].settings;
        const auto accepted = [&] {
            return Components::parseComponentConfiguration(
                Components::serializeComponentConfiguration(*config.value), live);
        };
        const auto order = QStringLiteral("sectionOrder");
        const auto expanded = QStringLiteral("expandedSections");
        for (const auto *key : {"showCpu", "showMemory", "showGpu", "showStorage", "showSensors",
                                "showVirtualMachines", "showApplications"})
            settings[QString::fromLatin1(key)] = false;
        for (const auto &selection : {QStringLiteral(""), QStringLiteral("applications,gpu"),
                                      settings.value(order).toString()}) {
            settings[expanded] = selection;
            QVERIFY(Components::isValidSystemMonitorWidgetSettings(settings));
            const auto checked = accepted();
            QVERIFY(checked);
            QCOMPARE(checked.value->instances.value(instance).settings, settings);
        }
        for (const auto *invalid : {"cpu,cpu", ",cpu", "cpu,", "cpu,,memory", "CPU", "gpu, storage", "unknown"}) {
            settings[expanded] = QString::fromLatin1(invalid);
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(settings));
            const auto result = accepted();
            QVERIFY(!result);
            QVERIFY(std::any_of(result.errors.cbegin(), result.errors.cend(), [](const auto &error) {
                return error.code == QStringLiteral("component-config.invalid-monitor-sections");
            }));
        }
        settings[expanded] = QStringLiteral("");
        for (const auto *invalid : {"", "cpu,memory", "gpu,memory,storage,sensors,gpu,virtualMachines,applications",
                                    "cpu,memory,storage,sensors,bus,virtualMachines,applications"}) {
            settings[order] = QString::fromLatin1(invalid);
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(settings));
            QVERIFY(!accepted());
        }
    }

    void systemMonitorOnlyAcceptsCanonicalDeviceSelections()
    {
        const auto live = catalog();
        auto config = Components::parseComponentConfiguration(defaultsBytes(), live);
        QVERIFY(config);
        const auto id = QString::fromLatin1(Components::systemMonitorComponentId);
        const auto instance = QStringLiteral("4d1889a8-e26e-4f00-a31f-ccf9d6bfa8f3");
        config.value->components.insert(id, {.packageDigest = live.entries.value(id).packageDigest, .enabled = true});
        config.value->instances.insert(instance, {.componentId = id, .enabled = true,
                                                  .settings = Components::systemMonitorWidgetDefaults()});
        config.value->bars[QString::fromLatin1(Components::defaultBarLayoutId)].end.append(instance);
        auto &settings = config.value->instances[instance].settings;
        const auto accepted = [&] {
            return Components::parseComponentConfiguration(
                Components::serializeComponentConfiguration(*config.value), live);
        };
        for (const auto *valid : {"auto", "0000:03:00.0", "abcd:ff:1f.7"}) {
            settings[QStringLiteral("gpuDevice")] = QString::fromLatin1(valid);
            QVERIFY(Components::isValidSystemMonitorWidgetSettings(settings));
            const auto checked = accepted();
            QVERIFY(checked);
            QCOMPARE(checked.value->instances.value(instance).settings, settings);
        }
        for (const auto *invalid : {"", "card0", "8086:56a0", "03:00.0", "0000:0A:00.0",
                                    "0000:01:20.0", "0000:01:00.8", "0000:03:00x0"}) {
            settings[QStringLiteral("gpuDevice")] = QString::fromLatin1(invalid);
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(settings));
            QVERIFY(!accepted());
        }
        settings[QStringLiteral("gpuDevice")] = QStringLiteral("auto");
        for (const auto *valid : {"auto", "all", "sda", "sdab", "vda", "xvdb", "nvme2n1", "mmcblk0"}) {
            settings[QStringLiteral("storageDevice")] = QString::fromLatin1(valid);
            QVERIFY(Components::isValidSystemMonitorWidgetSettings(settings));
            const auto checked = accepted();
            QVERIFY(checked);
            QCOMPARE(checked.value->instances.value(instance).settings, settings);
        }
        for (const auto *invalid : {"", "AUTO", "/dev/sda", "sda1", "dm-0", "nvme2n1p1", "mmcblk0p2", "sdb\n",
                                    "loop0", "../sda", "sdabcdefghijklmnopqrstuvwxyzabcd"}) {
            settings[QStringLiteral("storageDevice")] = QString::fromLatin1(invalid);
            QVERIFY(!Components::isValidSystemMonitorWidgetSettings(settings));
            QVERIFY(!accepted());
        }
    }

    void mediaWidgetSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::mediaComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        constexpr auto scope = Components::SettingScope::Instance;
        const auto defaults = Components::normalizeSettings(schema, scope, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::mediaWidgetDefaults());
        for (const auto *display : {"icon", "title", "artist-title"}) {
            for (const int width : {100, 221, 400}) {
                auto settings = *defaults.value;
                settings[QStringLiteral("display")] = QString::fromLatin1(display);
                settings[QStringLiteral("maxWidth")] = width;
                settings[QStringLiteral("hideWhenInactive")] = false;
                settings[QStringLiteral("showArtwork")] = false;
                QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
                const auto normalized = Components::normalizeSettings(schema, scope, settings);
                QVERIFY(normalized);
                QCOMPARE(*normalized.value, settings);
                QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, settings));
            }
        }
        for (const auto &key : defaults.value->keys()) {
            auto malformed = *defaults.value;
            malformed[key] = QStringLiteral("unknown");
            QVERIFY(!Components::isValidMediaWidgetSettings(malformed));
            QVERIFY(!Components::normalizeSettings(schema, scope, malformed));
            malformed.remove(key);
            QVERIFY(!Components::isValidMediaWidgetSettings(malformed));
        }
        for (const auto width : {99.0, 100.5, 401.0}) {
            auto malformed = *defaults.value;
            malformed[QStringLiteral("maxWidth")] = width;
            QVERIFY(!Components::isValidMediaWidgetSettings(malformed));
            QVERIFY(!Components::normalizeSettings(schema, scope, malformed));
        }
        auto extra = *defaults.value;
        extra.insert(QStringLiteral("command"), true);
        QVERIFY(!Components::isValidMediaWidgetSettings(extra));
    }

    void bluetoothWidgetSchemaMatchesProtectedPlanSettings()
    {
        const auto id = QString::fromLatin1(Components::bluetoothComponentId);
        const auto schema = catalog().entries.value(id).settingsSchema;
        const auto defaults = Components::normalizeSettings(schema, Components::SettingScope::Instance, {});
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::bluetoothWidgetDefaults());
        QCOMPARE(defaults.value->value(QStringLiteral("display")), QJsonValue(QStringLiteral("icon")));
        QVERIFY(Components::isValidBluetoothWidgetSettings({}));
        for (const auto *display : {"icon", "count", "battery"}) {
            auto settings = *defaults.value;
            settings[QStringLiteral("display")] = QString::fromLatin1(display);
            settings[QStringLiteral("layout")] = QStringLiteral("stacked");
            settings[QStringLiteral("order")] = QStringLiteral("value-first");
            settings[QStringLiteral("emphasis")] = QStringLiteral("value");
            settings[QStringLiteral("stackAlignment")] = QStringLiteral("left");
            QVERIFY(Components::isValidStatusWidgetSettings(id, settings));
            const auto normalized = Components::normalizeSettings(schema, Components::SettingScope::Instance, settings);
            QVERIFY(normalized);
            QCOMPARE(*normalized.value, settings);
            QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, settings));
        }
        for (const auto &key : defaults.value->keys()) {
            auto malformed = *defaults.value;
            malformed[key] = QStringLiteral("unknown");
            QVERIFY(!Components::isValidBluetoothWidgetSettings(malformed));
            QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Instance, malformed));
            malformed.remove(key);
            QVERIFY(!Components::isValidBluetoothWidgetSettings(malformed));
        }
        auto extra = *defaults.value;
        extra.insert(QStringLiteral("unit"), QStringLiteral("decibels"));
        QVERIFY(!Components::isValidBluetoothWidgetSettings(extra));
    }

    void audioWidgetSchemaMatchesProtectedPlanSettings()
    {
        const auto live = catalog();
        for (const auto *id : {Components::audioComponentId, Components::microphoneComponentId}) {
            const auto schema = live.entries.value(QString::fromLatin1(id)).settingsSchema;
            const auto defaults = Components::normalizeSettings(schema, Components::SettingScope::Instance, {});
            QVERIFY(defaults);
            QCOMPARE(*defaults.value, Components::audioWidgetDefaults());
            const auto component = Components::normalizeSettings(schema, Components::SettingScope::Component, {});
            QVERIFY(component && component.value->isEmpty());
            QVERIFY(Components::isValidAudioWidgetSettings({}));
            auto settings = *defaults.value;
            settings[QStringLiteral("showLevel")] = true;
            settings[QStringLiteral("layout")] = QStringLiteral("stacked");
            settings[QStringLiteral("order")] = QStringLiteral("value-first");
            settings[QStringLiteral("emphasis")] = QStringLiteral("icon");
            settings[QStringLiteral("unit")] = QStringLiteral("decibels");
            settings[QStringLiteral("stackAlignment")] = QStringLiteral("right");
            QVERIFY(Components::isValidAudioWidgetSettings(settings));
            const auto normalized = Components::normalizeSettings(schema, Components::SettingScope::Instance, settings);
            QVERIFY(normalized);
            QCOMPARE(*normalized.value, settings);
            QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Component, settings));
            for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
                auto malformed = settings;
                malformed[it.key()] = QStringLiteral("unknown");
                QVERIFY(!Components::isValidAudioWidgetSettings(malformed));
                QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Instance, malformed));
                malformed.remove(it.key());
                QCOMPARE(Components::isValidAudioWidgetSettings(malformed), it.key() == QStringLiteral("stackAlignment"));
            }
        }
    }

    void timeSchemaKeepsGlobalClockPreferencesSeparate()
    {
        const auto timeId = QString::fromLatin1(Components::timeComponentId);
        const auto schema = catalog().entries.value(timeId).settingsSchema;
        QCOMPARE(schema.settings.size(), 10);

        const auto defaults = Components::normalizeSettings(
            schema, Components::SettingScope::Instance, {}
        );
        QVERIFY(defaults);
        QCOMPARE(*defaults.value, Components::timeDefaultSettings());
        QJsonObject instance = *defaults.value;
        instance.insert(QStringLiteral("showLocalEvents"), false);
        instance.insert(QStringLiteral("sharedCalendars"), QJsonArray{
            QStringLiteral("bccb07d3-c379-42e1-b082-cb7770aa968e"),
            QStringLiteral("659a6149-c4ad-4397-8348-944359540a95"),
        });
        instance.insert(QStringLiteral("layout"), QStringLiteral("stacked"));
        instance.insert(QStringLiteral("order"), QStringLiteral("date-first"));
        instance.insert(QStringLiteral("emphasis"), QStringLiteral("time"));
        instance.insert(QStringLiteral("stackAlignment"), QStringLiteral("left"));
        QVERIFY(Components::isValidTimeSettings(instance));
        const auto stacked = Components::normalizeSettings(schema, Components::SettingScope::Instance, instance);
        QVERIFY(stacked);
        QCOMPARE(*stacked.value, instance);
        for (const auto &key : {QStringLiteral("layout"), QStringLiteral("order"), QStringLiteral("emphasis"), QStringLiteral("stackAlignment")}) {
            auto invalid = instance;
            invalid.insert(key, QStringLiteral("unknown"));
            QVERIFY(!Components::isValidTimeSettings(invalid));
            QVERIFY(!Components::normalizeSettings(schema, Components::SettingScope::Instance, invalid));
        }
        for (const auto seconds : {false, true}) {
            const QJsonObject values{{QStringLiteral("showSeconds"), seconds}};
            const auto normalized = Components::normalizeSettings(
                schema, Components::SettingScope::Instance, values
            );
            QVERIFY(!normalized);
        }
        for (const auto &key : {QStringLiteral("leadingZero"),
                               QStringLiteral("showPeriod"),
                               QStringLiteral("hourCycle")}) {
            auto values = Components::timeDefaultSettings();
            values.insert(key, true);
            QVERIFY(!Components::normalizeSettings(
                schema, Components::SettingScope::Instance, values
            ));
        }
        QVERIFY(!Components::normalizeSettings(
            schema, Components::SettingScope::Instance,
            {{QStringLiteral("showSeconds"), 1}}
        ));
        QVERIFY(Components::normalizeSettings(
            schema, Components::SettingScope::Component, {}
        ));
    }

    void parsesProtectedDefaults()
    {
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(defaultsBytes()),
            catalog()
        );
        QVERIFY2(parsed, qPrintable(parsed.errors.isEmpty()
            ? QString() : parsed.errors.front().message));
        QCOMPARE(parsed.value->revision, quint64(0));
        QCOMPARE(parsed.value->components.size(), 19);
        QCOMPARE(parsed.value->instances.size(), 11);
        const auto tray = QString::fromLatin1(Components::systemTrayDefaultInstanceId);
        const auto trayId = QString::fromLatin1(Components::systemTrayComponentId);
        QVERIFY(parsed.value->components.value(trayId).enabled);
        QCOMPARE(parsed.value->instances.value(tray).componentId, trayId);
        QVERIFY(parsed.value->instances.value(tray).enabled);
        QVERIFY(parsed.value->instances.value(tray).settings.isEmpty());
        const auto media = QString::fromLatin1(Components::mediaDefaultInstanceId);
        QCOMPARE(parsed.value->instances.value(media).settings, Components::mediaWidgetDefaults());
        const auto bluetooth = QString::fromLatin1(Components::bluetoothDefaultInstanceId);
        QCOMPARE(parsed.value->instances.value(bluetooth).settings, Components::bluetoothWidgetDefaults());
        const auto audio = QString::fromLatin1(Components::audioDefaultInstanceId);
        const auto audioId = QString::fromLatin1(Components::audioComponentId);
        QVERIFY(parsed.value->components.value(audioId).enabled);
        QCOMPARE(parsed.value->instances.value(audio).componentId, audioId);
        QVERIFY(parsed.value->instances.value(audio).enabled);
        QCOMPARE(parsed.value->instances.value(audio).settings, Components::audioWidgetDefaults());
        const auto microphone = QString::fromLatin1(Components::microphoneDefaultInstanceId);
        const auto microphoneId = QString::fromLatin1(Components::microphoneComponentId);
        QVERIFY(parsed.value->components.value(microphoneId).enabled);
        QCOMPARE(parsed.value->instances.value(microphone).componentId, microphoneId);
        QVERIFY(parsed.value->instances.value(microphone).enabled);
        QCOMPARE(parsed.value->instances.value(microphone).settings, Components::audioWidgetDefaults());
        QCOMPARE(parsed.value->bars.first().end, QStringList({
            tray, QString::fromLatin1(Components::networkDefaultInstanceId),
            bluetooth, audio, microphone, QString::fromLatin1(Components::notificationsDefaultInstanceId),
            QString::fromLatin1(Components::powerDefaultInstanceId)
        }));
        QCOMPARE(parsed.value->instances.value(QString::fromLatin1(
            Components::timeDefaultInstanceId)).settings,
            Components::timeDefaultSettings());
        QCOMPARE(parsed.value->bars.first().center, QStringList{
            QString::fromLatin1(Components::timeDefaultInstanceId)
        });
        QCOMPARE(parsed.value->bars.size(), 1);
        QCOMPARE(
            parsed.value->instances.value(QString::fromLatin1(
                Components::workspaceSwitcherDefaultInstanceId
            )).settings,
            Components::workspaceSwitcherDefaultSettings()
        );
        QVERIFY(
            parsed.value->instances.value(QString::fromLatin1(
                Components::launcherDefaultInstanceId
            )).settings.isEmpty()
        );
        QCOMPARE(
            parsed.value->bars.value(QString::fromLatin1(
                Components::defaultBarLayoutId
            )).start,
            QStringList({
                QString::fromLatin1(Components::launcherDefaultInstanceId),
                QString::fromLatin1(
                    Components::workspaceSwitcherDefaultInstanceId
                ),
                media,
            })
        );
        const auto canonical = Components::serializeComponentConfiguration(
            *parsed.value
        );
        const auto reparsed = Components::parseComponentConfiguration(
            QByteArrayView(canonical), catalog()
        );
        QVERIFY(reparsed);
        QCOMPARE(*reparsed.value, *parsed.value);
    }

    void protectedDefaultDigestMatchesSystemCatalog()
    {
        const auto system = Components::SystemCatalog::load(
            QStringLiteral(HYPRSHELLD_SOURCE_COMPONENT_DIR)
        );
        QVERIFY2(system.ok(), qPrintable(system.error));
        const auto defaults = QJsonDocument::fromJson(defaultsBytes()).object()
                                  .value(QStringLiteral("components")).toObject();
        auto preconfigured = system.catalog->componentIds();
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::activeWindowComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::privacyIndicatorComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::keyboardLayoutComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::keepAwakeComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::nightLightComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::scratchPadComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::weatherComponentId)));
        QVERIFY(preconfigured.removeOne(QString::fromLatin1(Components::systemMonitorComponentId)));
        QCOMPARE(defaults.keys(), preconfigured);
        for (const auto &id : defaults.keys()) {
            const auto *entry = system.catalog->find(id);
            QVERIFY2(entry, qPrintable(id));
            QCOMPARE(defaults.value(id).toObject().value(QStringLiteral("packageDigest")).toString(),
                     entry->packageDigest);
        }
    }

    void normalizesMatchingSchemaDefaults()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto instances = root.value(QStringLiteral("instances")).toObject();
        const auto instanceId = QString::fromLatin1(Components::workspaceSwitcherDefaultInstanceId);
        auto instance = instances.value(instanceId).toObject();
        instance.insert(QStringLiteral("settings"), QJsonObject());
        instances.insert(instanceId, instance);
        root.insert(QStringLiteral("instances"), instances);

        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)),
            catalog()
        );
        QVERIFY(parsed);
        QCOMPARE(
            parsed.value->instances.value(instanceId).settings,
            Components::workspaceSwitcherDefaultSettings()
        );
    }

    void rejectsFormatVersion_data()
    {
        QTest::addColumn<QJsonValue>("version");
        QTest::addColumn<QString>("code");
        QTest::newRow("missing") << QJsonValue(QJsonValue::Undefined)
                                  << QStringLiteral("component-config.invalid-format");
        QTest::newRow("string") << QJsonValue(QStringLiteral("1"))
                                 << QStringLiteral("component-config.invalid-format");
        QTest::newRow("zero") << QJsonValue(0)
                               << QStringLiteral("component-config.invalid-format");
        QTest::newRow("fractional") << QJsonValue(1.5)
                                     << QStringLiteral("component-config.invalid-format");
        QTest::newRow("future") << QJsonValue(2)
                                 << QStringLiteral("component-config.unsupported-format");
    }

    void rejectsFormatVersion()
    {
        QFETCH(QJsonValue, version);
        QFETCH(QString, code);
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        if (version.isUndefined()) {
            root.remove(QStringLiteral("formatVersion"));
        } else {
            root.insert(QStringLiteral("formatVersion"), version);
        }
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)),
            catalog()
        );
        QVERIFY(!parsed);
        QVERIFY(std::ranges::any_of(parsed.errors, [&code](const auto &error) {
            return error.code == code;
        }));
    }

    void rejectsDuplicateJsonKeys()
    {
        auto bytes = defaultsBytes();
        bytes.replace(
            QByteArrayLiteral("\"formatVersion\": 1,"),
            QByteArrayLiteral("\"formatVersion\":1,\"formatVersion\":1,")
        );
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(bytes), catalog()
        );
        QVERIFY(!parsed);
        QCOMPARE(parsed.errors.front().code, QStringLiteral("json.duplicate-key"));
    }

    void rejectsInvalidRevisions_data()
    {
        QTest::addColumn<QJsonValue>("revision");
        QTest::newRow("leading-zero") << QJsonValue(QStringLiteral("01"));
        QTest::newRow("overflow")
            << QJsonValue(QStringLiteral("18446744073709551616"));
        QTest::newRow("fractional") << QJsonValue(1.5);
        QTest::newRow("number") << QJsonValue(1);
    }

    void rejectsInvalidRevisions()
    {
        QFETCH(QJsonValue, revision);
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        root.insert(QStringLiteral("revision"), revision);
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        );
        QVERIFY(!parsed);
        QVERIFY(std::ranges::any_of(parsed.errors, [](const auto &error) {
            return error.code == QStringLiteral("component-config.invalid-revision");
        }));
    }

    void rejectsInvalidInstanceIds_data()
    {
        QTest::addColumn<QString>("instanceId");
        QTest::newRow("uppercase")
            << QStringLiteral("7B4E2329-4320-4E15-894D-218FA690D782");
        QTest::newRow("wrong-version")
            << QStringLiteral("7b4e2329-4320-1e15-894d-218fa690d782");
        QTest::newRow("wrong-variant")
            << QStringLiteral("7b4e2329-4320-4e15-094d-218fa690d782");
    }

    void rejectsInvalidInstanceIds()
    {
        QFETCH(QString, instanceId);
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto instances = root.value(QStringLiteral("instances")).toObject();
        const auto instance = instances.begin().value();
        instances = QJsonObject{{instanceId, instance}};
        root.insert(QStringLiteral("instances"), instances);
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        auto layout = bars.value(QStringLiteral("main")).toObject();
        auto regions = layout.value(QStringLiteral("regions")).toObject();
        regions.insert(QStringLiteral("start"), QJsonArray{instanceId});
        layout.insert(QStringLiteral("regions"), regions);
        bars.insert(QStringLiteral("main"), layout);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }

    void validatesNamedOutputSelectors()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        auto layout = bars.value(QStringLiteral("main")).toObject();
        layout.insert(
            QStringLiteral("outputs"),
            QJsonObject{
                {QStringLiteral("mode"), QStringLiteral("named")},
                {QStringLiteral("names"), QJsonArray{
                    QStringLiteral("DP-1"), QStringLiteral("DP-2")}},
            }
        );
        bars.insert(QStringLiteral("main"), layout);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));

        auto outputs = layout.value(QStringLiteral("outputs")).toObject();
        outputs.insert(
            QStringLiteral("names"),
            QJsonArray{QStringLiteral("DP-2"), QStringLiteral("DP-1")}
        );
        layout.insert(QStringLiteral("outputs"), outputs);
        bars.insert(QStringLiteral("main"), layout);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }

    void rejectsUnknownFieldsAndWrongSettingScopes()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto componentId = components.begin().key();
        auto desired = components.value(componentId).toObject();
        desired.insert(QStringLiteral("callerSchema"), QJsonObject());
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("showIdentifiers"), true}}
        );
        components.insert(componentId, desired);
        root.insert(QStringLiteral("components"), components);
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        );
        QVERIFY(!parsed);
        QVERIFY(parsed.errors.size() >= 2);
    }

    void boundsDormantSettingsAndRecordCounts()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto componentId = components.begin().key();
        auto desired = components.value(componentId).toObject();
        desired.insert(QStringLiteral("packageDigest"), QString(64, QLatin1Char('b')));
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("futureValue"), QString(4097, QLatin1Char('x'))}}
        );
        components.insert(componentId, desired);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));

        QJsonObject tooMany;
        for (int index = 0; index < 513; ++index) {
            tooMany.insert(
                QStringLiteral("org.example.component%1").arg(index),
                QJsonObject()
            );
        }
        root.insert(QStringLiteral("components"), tooMany);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }

    void boundsDocumentSize()
    {
        const QByteArray oversized(
            Components::maximumComponentConfigurationBytes + 1,
            ' '
        );
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(oversized), catalog()
        ));
    }

    void boundsDocumentDepth()
    {
        QByteArray deeplyNested;
        for (int depth = 0; depth < 40; ++depth) {
            deeplyNested.append("{\"value\":");
        }
        deeplyNested.append("{}");
        deeplyNested.append(QByteArray(40, '}'));
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(deeplyNested), catalog()
        ));
    }

    void boundsInstanceCount()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        const auto existingInstances = root.value(
            QStringLiteral("instances")
        ).toObject();
        const auto prototype = existingInstances.begin().value();
        QJsonObject tooManyInstances;
        for (int index = 0; index < 1025; ++index) {
            tooManyInstances.insert(
                QStringLiteral("00000000-0000-4000-8000-%1")
                    .arg(index, 12, 16, QLatin1Char('0')),
                prototype
            );
        }
        root.insert(QStringLiteral("instances"), tooManyInstances);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }

    void boundsLayoutCount()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        const auto existingLayouts = layouts.value(
            QStringLiteral("bars")
        ).toObject();
        const auto prototypeLayout = existingLayouts.begin().value();
        QJsonObject tooManyLayouts;
        for (int index = 0; index < 33; ++index) {
            tooManyLayouts.insert(
                QStringLiteral("layout-%1").arg(index), prototypeLayout
            );
        }
        layouts.insert(QStringLiteral("bars"), tooManyLayouts);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }

    void rejectsMalformedDormantData()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto id = components.begin().key();
        auto desired = components.value(id).toObject();
        desired.insert(QStringLiteral("packageDigest"), QString(64, QLatin1Char('b')));
        desired.insert(
            QStringLiteral("grantedCapabilities"),
            QJsonArray{QStringLiteral("invalid-")}
        );
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("InvalidKey"), QStringLiteral("value")}}
        );
        components.insert(id, desired);
        root.insert(QStringLiteral("components"), components);
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        );
        QVERIFY(!parsed);
        QVERIFY(parsed.errors.size() >= 2);
    }

    void retainsWellFormedDigestMismatchAsInert()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto id = components.begin().key();
        auto desired = components.value(id).toObject();
        desired.insert(QStringLiteral("packageDigest"), QString(64, QLatin1Char('b')));
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("futureValue"), true}}
        );
        components.insert(id, desired);
        root.insert(QStringLiteral("components"), components);
        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        );
        QVERIFY(parsed);
        QCOMPARE(parsed.value->components.first().settings.size(), 1);
    }

    void rejectsActivationOfMatchingUserPackage()
    {
        auto currentCatalog = catalog();
        const auto componentId = QStringLiteral("org.example.clock");
        const auto packageDigest = QString(64, QLatin1Char('b'));
        currentCatalog.entries.insert(
            componentId,
            {
                .packageDigest = packageDigest,
                .type = Components::ComponentType::BarWidget,
                .origin = Components::ComponentOrigin::User,
                .settingsSchema = {},
                .requestedCapabilities = {},
            }
        );

        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        components.insert(
            componentId,
            QJsonObject{
                {QStringLiteral("packageDigest"), packageDigest},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("grantedCapabilities"), QJsonArray{}},
                {QStringLiteral("settings"), QJsonObject{}},
            }
        );
        root.insert(QStringLiteral("components"), components);

        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        );
        QVERIFY(!parsed);
        QVERIFY(std::ranges::any_of(parsed.errors, [](const auto &error) {
            return error.code == QStringLiteral(
                "component-config.user-runtime-unavailable"
            );
        }));

        auto desired = components.value(componentId).toObject();
        desired.insert(QStringLiteral("enabled"), false);
        components.insert(componentId, desired);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        ));
    }

    void allowsOnlyExactDataOnlyUserActivation()
    {
        auto currentCatalog = catalog();
        const auto componentId = QStringLiteral("org.example.clock");
        const auto packageDigest = QString(64, QLatin1Char('b'));
        currentCatalog.entries.insert(
            componentId, declarativeCatalogEntry(packageDigest)
        );

        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        components.insert(componentId, QJsonObject{
            {QStringLiteral("packageDigest"), packageDigest},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("grantedCapabilities"), QJsonArray{}},
            {QStringLiteral("settings"), QJsonObject{}},
        });
        root.insert(QStringLiteral("components"), components);

        const auto instanceId = QStringLiteral(
            "d9a61b25-670b-44cb-a824-9e52772e79f1"
        );
        auto instances = root.value(QStringLiteral("instances")).toObject();
        instances.insert(instanceId, QJsonObject{
            {QStringLiteral("componentId"), componentId},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("settings"), QJsonObject{}},
        });
        root.insert(QStringLiteral("instances"), instances);
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        auto main = bars.value(QStringLiteral("main")).toObject();
        auto regions = main.value(QStringLiteral("regions")).toObject();
        auto end = regions.value(QStringLiteral("end")).toArray();
        end.append(instanceId);
        regions.insert(QStringLiteral("end"), end);
        main.insert(QStringLiteral("regions"), regions);
        bars.insert(QStringLiteral("main"), main);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);

        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        );
        QVERIFY2(parsed, qPrintable(parsed.errors.isEmpty()
            ? QString() : parsed.errors.front().message));
        QCOMPARE(parsed.value->components.value(componentId).enabled, true);
        QCOMPARE(parsed.value->instances.value(instanceId).settings, QJsonObject{});

        auto badInstance = instances.value(instanceId).toObject();
        badInstance.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("instanceTitle"), QStringLiteral("x")}}
        );
        instances.insert(instanceId, badInstance);
        root.insert(QStringLiteral("instances"), instances);
        const auto withInstanceSettings =
            Components::parseComponentConfiguration(
                QByteArrayView(encode(root)), currentCatalog
            );
        QVERIFY(!withInstanceSettings);
        QVERIFY(std::ranges::any_of(
            withInstanceSettings.errors,
            [](const auto &error) {
                return error.code == QStringLiteral(
                    "component-config.declarative-instance-settings-forbidden"
                );
            }
        ));
    }

    void requiresActiveDeclarativeWidgetsInTheMainLayout()
    {
        auto currentCatalog = catalog();
        const auto componentId = QStringLiteral("org.example.clock");
        const auto packageDigest = QString(64, QLatin1Char('b'));
        currentCatalog.entries.insert(
            componentId, declarativeCatalogEntry(packageDigest)
        );

        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        components.insert(componentId, QJsonObject{
            {QStringLiteral("packageDigest"), packageDigest},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("grantedCapabilities"), QJsonArray{}},
            {QStringLiteral("settings"), QJsonObject{}},
        });
        root.insert(QStringLiteral("components"), components);

        const auto instanceId = QStringLiteral(
            "d9a61b25-670b-44cb-a824-9e52772e79f1"
        );
        auto instances = root.value(QStringLiteral("instances")).toObject();
        instances.insert(instanceId, QJsonObject{
            {QStringLiteral("componentId"), componentId},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("settings"), QJsonObject{}},
        });
        root.insert(QStringLiteral("instances"), instances);

        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        bars.insert(QStringLiteral("secondary"), QJsonObject{
            {QStringLiteral("outputs"), QJsonObject{
                {QStringLiteral("mode"), QStringLiteral("all")},
            }},
            {QStringLiteral("regions"), QJsonObject{
                {QStringLiteral("start"), QJsonArray{}},
                {QStringLiteral("center"), QJsonArray{}},
                {QStringLiteral("end"), QJsonArray{instanceId}},
            }},
        });
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);

        const auto active = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        );
        QVERIFY(!active);
        QVERIFY(std::ranges::any_of(active.errors, [](const auto &error) {
            return error.code == QStringLiteral(
                "component-config.declarative-main-layout-required"
            );
        }));

        auto component = components.value(componentId).toObject();
        component.insert(QStringLiteral("enabled"), false);
        components.insert(componentId, component);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        ));

        component.insert(QStringLiteral("enabled"), true);
        component.insert(
            QStringLiteral("packageDigest"),
            QString(64, QLatin1Char('c'))
        );
        components.insert(componentId, component);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        ));
    }

    void keepsCapabilitiesDependenciesAndInvalidDocumentsInert()
    {
        const auto componentId = QStringLiteral("org.example.clock");
        const auto packageDigest = QString(64, QLatin1Char('b'));
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        components.insert(componentId, QJsonObject{
            {QStringLiteral("packageDigest"), packageDigest},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("grantedCapabilities"), QJsonArray{}},
            {QStringLiteral("settings"), QJsonObject{}},
        });
        root.insert(QStringLiteral("components"), components);

        auto entry = declarativeCatalogEntry(packageDigest);
        for (const auto scenario : {
                 QStringLiteral("capability"),
                 QStringLiteral("dependency"),
                 QStringLiteral("invalid-document"),
             }) {
            auto currentCatalog = catalog();
            auto candidate = entry;
            if (scenario == QStringLiteral("capability")) {
                candidate.requestedCapabilities.insert(
                    QStringLiteral("example.read")
                );
            } else if (scenario == QStringLiteral("dependency")) {
                candidate.dependencyIds.append(
                    QStringLiteral("org.example.dependency")
                );
            } else {
                candidate.declarativeRuntime = QByteArrayLiteral("{}");
            }
            currentCatalog.entries.insert(componentId, std::move(candidate));
            const auto parsed = Components::parseComponentConfiguration(
                QByteArrayView(encode(root)), currentCatalog
            );
            QVERIFY2(!parsed, qPrintable(scenario));
            QVERIFY(std::ranges::any_of(
                parsed.errors,
                [](const auto &error) {
                    return error.code == QStringLiteral(
                        "component-config.user-runtime-unavailable"
                    );
                }
            ));
        }
    }

    void rejectsResolvedDeclarativeTextThatWouldPoisonTheRuntimePlan()
    {
        auto currentCatalog = catalog();
        const auto componentId = QStringLiteral("org.example.clock");
        const auto packageDigest = QString(64, QLatin1Char('b'));
        currentCatalog.entries.insert(
            componentId, settingDeclarativeCatalogEntry(packageDigest)
        );

        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        components.insert(componentId, QJsonObject{
            {QStringLiteral("packageDigest"), packageDigest},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("grantedCapabilities"), QJsonArray{}},
            {QStringLiteral("settings"), QJsonObject{
                {QStringLiteral("label"), QStringLiteral(" padded ")},
            }},
        });
        root.insert(QStringLiteral("components"), components);

        const auto rejected = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        );
        QVERIFY(!rejected);
        QVERIFY(std::ranges::any_of(rejected.errors, [](const auto &error) {
            return error.code == QStringLiteral(
                "component-config.invalid-declarative-resolved-text"
            );
        }));

        auto desired = components.value(componentId).toObject();
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("label"), QStringLiteral("Clock")}}
        );
        components.insert(componentId, desired);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), currentCatalog
        ));
    }

    void preservesBoundedDormantFractionalNumbers()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto id = components.begin().key();
        auto desired = components.value(id).toObject();
        desired.insert(
            QStringLiteral("packageDigest"),
            QString(64, QLatin1Char('b'))
        );
        desired.insert(
            QStringLiteral("settings"),
            QJsonObject{{QStringLiteral("futureValue"), 1.25}}
        );
        components.insert(id, desired);
        root.insert(QStringLiteral("components"), components);

        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        );
        QVERIFY(parsed);
        const auto canonical = Components::serializeComponentConfiguration(
            *parsed.value
        );
        const auto reparsed = Components::parseComponentConfiguration(
            QByteArrayView(canonical), catalog()
        );
        QVERIFY(reparsed);
        QCOMPARE(*reparsed.value, *parsed.value);
        QCOMPARE(
            reparsed.value->components.first().settings.value(
                QStringLiteral("futureValue")
            ).toDouble(),
            1.25
        );
    }

    void rejectsDormantNumbersThatCannotRoundTripSafely_data()
    {
        QTest::addColumn<QByteArray>("number");
        QTest::addColumn<QString>("code");
        QTest::newRow("above-safe-range")
            << QByteArrayLiteral("9007199254740993")
            << QStringLiteral("json.lossy-number");
        QTest::newRow("exact-but-outside-safe-range")
            << QByteArrayLiteral("9007199254740992")
            << QStringLiteral("component-config.invalid-setting-number");
        QTest::newRow("in-range-halfway-rounding")
            << QByteArrayLiteral("9007199254740990.5")
            << QStringLiteral("json.lossy-number");
        QTest::newRow("positive-underflow")
            << QByteArrayLiteral("1e-400")
            << QStringLiteral("json.invalid-number");
        QTest::newRow("negative-underflow")
            << QByteArrayLiteral("-1e-400")
            << QStringLiteral("json.invalid-number");
    }

    void rejectsDormantNumbersThatCannotRoundTripSafely()
    {
        QFETCH(QByteArray, number);
        QFETCH(QString, code);

        auto bytes = defaultsBytes();
        const auto oldSettings = QByteArrayLiteral(
            "\"settings\": {\n        \"showIdentifiers\": true,"
        );
        const auto newSettings = QByteArrayLiteral(
            "\"settings\": {\n        \"futureValue\": "
        ) + number + QByteArrayLiteral(",\n        \"showIdentifiers\": true,");
        QVERIFY(bytes.contains(oldSettings));
        bytes.replace(oldSettings, newSettings);
        const auto id = QString::fromLatin1(Components::workspaceSwitcherId);
        const auto digest = catalog().entries.value(id).packageDigest.toLatin1();
        QVERIFY(!digest.isEmpty() && bytes.contains(digest));
        bytes.replace(
            QByteArrayLiteral("\"packageDigest\": \"") + digest + QByteArrayLiteral("\""),
            QByteArrayLiteral(
                "\"packageDigest\": \"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\""
            )
        );

        const auto parsed = Components::parseComponentConfiguration(
            QByteArrayView(bytes), catalog()
        );
        QVERIFY(!parsed);
        QVERIFY(std::ranges::any_of(
            parsed.errors,
            [&code](const auto &error) { return error.code == code; }
        ));
    }

    void rejectsDuplicateAndMissingPlacements()
    {
        auto root = QJsonDocument::fromJson(defaultsBytes()).object();
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        auto layout = bars.value(QStringLiteral("main")).toObject();
        auto regions = layout.value(QStringLiteral("regions")).toObject();
        const auto id = regions.value(QStringLiteral("start")).toArray().first();
        regions.insert(QStringLiteral("center"), QJsonArray{id});
        layout.insert(QStringLiteral("regions"), regions);
        bars.insert(QStringLiteral("main"), layout);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));

        regions.insert(QStringLiteral("start"), QJsonArray());
        regions.insert(QStringLiteral("center"), QJsonArray());
        layout.insert(QStringLiteral("regions"), regions);
        bars.insert(QStringLiteral("main"), layout);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        QVERIFY(!Components::parseComponentConfiguration(
            QByteArrayView(encode(root)), catalog()
        ));
    }
};

QTEST_GUILESS_MAIN(ComponentConfigurationTest)
#include "component_configuration_test.moc"
