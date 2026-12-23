#include "component/builtin_component_defaults.h"
#include "component/component_contract.h"
#include "coordinator/components/component_plan_builder.h"
#include "coordinator/components/component_plan_controller.h"

#include <QSignalSpy>
#include <QTest>

namespace {

using namespace HyprShelld::Components;

const QString digestA(64, QLatin1Char('a'));
const QString digestB(64, QLatin1Char('b'));
const QString workspaceId = QString::fromLatin1(workspaceSwitcherId);
const QString instanceId = QString::fromLatin1(
    workspaceSwitcherDefaultInstanceId
);

RuntimeCatalogSnapshot catalogSnapshot()
{
    RuntimeCatalogSnapshot snapshot;
    snapshot.catalogDigest = digestA;
    snapshot.listedComponentIds = {workspaceId};
    snapshot.entries.insert(workspaceId, {
        .componentId = workspaceId,
        .componentType = QStringLiteral("bar-widget"),
        .packageDigest = digestB,
        .origin = QStringLiteral("system"),
        .removable = false,
        .componentApiVersion = QStringLiteral("1.0"),
        .runtimeKind = QStringLiteral("builtin-v1"),
        .factory = QString::fromLatin1(workspaceSwitcherFactory),
        .capabilityIds = {
            QString::fromLatin1(workspacesReadCapability),
            QString::fromLatin1(workspacesActivateCapability),
        },
    });
    return snapshot;
}

RuntimeConfigurationSnapshot configurationSnapshot()
{
    RuntimeConfigurationSnapshot snapshot;
    snapshot.catalogDigest = digestA;
    snapshot.revision = 4;
    snapshot.components.insert(workspaceId, {
        .enabled = true,
        .packageDigest = digestB,
    });
    snapshot.instances.insert(instanceId, {
        .componentId = workspaceId,
        .enabled = true,
        .settings = workspaceSwitcherDefaultSettings(),
    });
    snapshot.barLayouts.insert(QStringLiteral("main"), {
        .outputMode = QStringLiteral("all"),
        .start = {instanceId},
    });
    return snapshot;
}

RuntimeCatalogSnapshot catalogSnapshotWithLauncher()
{
    auto snapshot = catalogSnapshot();
    const auto launcherId = QString::fromLatin1(launcherComponentId);
    snapshot.listedComponentIds.prepend(launcherId);
    snapshot.entries.insert(launcherId, {
        .componentId = launcherId,
        .componentType = QStringLiteral("bar-widget"),
        .packageDigest = digestB,
        .origin = QStringLiteral("system"),
        .removable = false,
        .componentApiVersion = QStringLiteral("1.0"),
        .runtimeKind = QStringLiteral("builtin-v1"),
        .factory = QString::fromLatin1(launcherComponentFactory),
        .capabilityIds = {
            QString::fromLatin1(launcherOpenCapability),
        },
    });
    return snapshot;
}

RuntimeConfigurationSnapshot configurationSnapshotWithLauncher()
{
    auto snapshot = configurationSnapshot();
    const auto launcherId = QString::fromLatin1(launcherComponentId);
    const auto launcherInstanceId = QString::fromLatin1(
        launcherDefaultInstanceId
    );
    snapshot.components.insert(launcherId, {
        .enabled = true,
        .packageDigest = digestB,
    });
    snapshot.instances.insert(launcherInstanceId, {
        .componentId = launcherId,
        .enabled = true,
        .settings = {},
    });
    snapshot.barLayouts[QStringLiteral("main")].start.prepend(
        launcherInstanceId
    );
    return snapshot;
}

class ComponentPlanTest final : public QObject {
    Q_OBJECT

private slots:
    void timeEnablementAndSettingsAreIndependent()
    {
        auto catalog = catalogSnapshotWithLauncher();
        auto configuration = configurationSnapshotWithLauncher();
        const auto timeId = QString::fromLatin1(timeComponentId);
        const auto timeInstanceId = QString::fromLatin1(timeDefaultInstanceId);
        catalog.listedComponentIds.append(timeId);
        catalog.entries.insert(timeId, {
            .componentId = timeId,
            .componentType = QStringLiteral("bar-widget"),
            .packageDigest = digestB,
            .origin = QStringLiteral("system"),
            .removable = false,
            .componentApiVersion = QStringLiteral("1.0"),
            .runtimeKind = QStringLiteral("builtin-v1"),
            .factory = QString::fromLatin1(timeComponentFactory),
        });
        configuration.components.insert(timeId, {
            .enabled = true, .packageDigest = digestB,
        });
        configuration.instances.insert(timeInstanceId, {
            .componentId = timeId,
            .enabled = true,
            .settings = timeDefaultSettings(),
        });
        configuration.barLayouts[QStringLiteral("main")].center = {timeInstanceId};
        const auto enabled = buildSurfacePlan(catalog, configuration);
        QVERIFY(enabled);
        QCOMPARE(enabled.value->instances.size(), 3);
        QCOMPARE(enabled.value->instances.value(timeInstanceId).settings, timeDefaultSettings());
        configuration.components[timeId].enabled = false;
        const auto disabled = buildSurfacePlan(catalog, configuration);
        QVERIFY(disabled);
        QCOMPARE(disabled.value->instances.size(), 2);
        QVERIFY(disabled.value->barLayouts.value(QStringLiteral("main")).center.isEmpty());
        configuration.components[timeId].enabled = true;
        const auto restored = buildSurfacePlan(catalog, configuration);
        QVERIFY(restored);
        QCOMPARE(restored.value->barLayouts.value(QStringLiteral("main")).center,
            QStringList{timeInstanceId});
        QCOMPARE(restored.value->instances.value(timeInstanceId).settings, timeDefaultSettings());
        for (const auto &key : {QStringLiteral("showSeconds"), QStringLiteral("leadingZero"),
                               QStringLiteral("showPeriod")}) {
            configuration.instances[timeInstanceId].settings.insert(key, true);
            QVERIFY(!buildSurfacePlan(catalog, configuration));
            configuration.instances[timeInstanceId].settings.remove(key);
        }
        catalog.entries[timeId].capabilityIds = {QStringLiteral("shell.time.set")};
        QVERIFY(!buildSurfacePlan(catalog, configuration));
    }

    void statusWidgetPlanHonorsPlacementAndBuiltinAuthority_data()
    {
        QTest::addColumn<QString>("widget");
        QTest::addColumn<QString>("component");
        QTest::addColumn<QString>("factory");
        QTest::newRow("bell") << QString::fromLatin1(notificationsDefaultInstanceId)
                              << QString::fromLatin1(notificationsComponentId)
                              << QString::fromLatin1(notificationsComponentFactory);
        QTest::newRow("network") << QString::fromLatin1(networkDefaultInstanceId)
                              << QString::fromLatin1(networkComponentId)
                              << QString::fromLatin1(networkComponentFactory);
        QTest::newRow("bluetooth") << QString::fromLatin1(bluetoothDefaultInstanceId)
                              << QString::fromLatin1(bluetoothComponentId)
                              << QString::fromLatin1(bluetoothComponentFactory);
        QTest::newRow("active-window") << QStringLiteral("7ebdee15-4c41-47c1-98b9-becabd4d272d")
                                        << QString::fromLatin1(activeWindowComponentId)
                                        << QString::fromLatin1(activeWindowComponentFactory);
        QTest::newRow("keep-awake") << QStringLiteral("d66fab60-e980-486c-8401-f82028d35ab8")
                                      << QString::fromLatin1(keepAwakeComponentId)
                                      << QString::fromLatin1(keepAwakeComponentFactory);
        QTest::newRow("night-light") << QStringLiteral("9cdade08-81e1-45cd-bbe0-4b77426c0b2f")
                                      << QString::fromLatin1(nightLightComponentId)
                                      << QString::fromLatin1(nightLightComponentFactory);
        QTest::newRow("scratch-pad") << QStringLiteral("9af4cde7-703f-4735-bb1e-acaa76a1f90b")
                                      << QString::fromLatin1(scratchPadComponentId)
                                      << QString::fromLatin1(scratchPadComponentFactory);
        QTest::newRow("weather") << QStringLiteral("f7cd77d2-180a-4f82-a829-0333e65a9cbe")
                                      << QString::fromLatin1(weatherComponentId)
                                      << QString::fromLatin1(weatherComponentFactory);
        QTest::newRow("privacy-indicator") << QStringLiteral("c0734533-c2a5-4bab-9cad-ad270b092295")
                                            << QString::fromLatin1(privacyIndicatorComponentId)
                                            << QString::fromLatin1(privacyIndicatorComponentFactory);
        QTest::newRow("keyboard-layout") << QStringLiteral("5bf1b129-5319-46d7-a84f-19d838db4ef6")
                                          << QString::fromLatin1(keyboardLayoutComponentId)
                                          << QString::fromLatin1(keyboardLayoutComponentFactory);
        QTest::newRow("system-monitor") << QStringLiteral("4d1889a8-e26e-4f00-a31f-ccf9d6bfa8f3")
                                         << QString::fromLatin1(systemMonitorComponentId)
                                         << QString::fromLatin1(systemMonitorComponentFactory);
        QTest::newRow("media") << QString::fromLatin1(mediaDefaultInstanceId)
                              << QString::fromLatin1(mediaComponentId)
                              << QString::fromLatin1(mediaComponentFactory);
        QTest::newRow("power") << QString::fromLatin1(powerDefaultInstanceId)
                              << QString::fromLatin1(powerComponentId)
                              << QString::fromLatin1(powerComponentFactory);
        QTest::newRow("tray") << QString::fromLatin1(systemTrayDefaultInstanceId)
                              << QString::fromLatin1(systemTrayComponentId)
                              << QString::fromLatin1(systemTrayComponentFactory);
        QTest::newRow("audio") << QString::fromLatin1(audioDefaultInstanceId)
                              << QString::fromLatin1(audioComponentId)
                              << QString::fromLatin1(audioComponentFactory);
        QTest::newRow("microphone") << QString::fromLatin1(microphoneDefaultInstanceId)
                              << QString::fromLatin1(microphoneComponentId)
                              << QString::fromLatin1(microphoneComponentFactory);
    }

    void statusWidgetPlanHonorsPlacementAndBuiltinAuthority()
    {
        QFETCH(QString, widget);
        QFETCH(QString, component);
        QFETCH(QString, factory);
        auto catalog = catalogSnapshotWithLauncher();
        auto configuration = configurationSnapshotWithLauncher();
        catalog.listedComponentIds.append(component);
        catalog.entries.insert(component, {
            .componentId = component,
            .componentType = QStringLiteral("bar-widget"),
            .packageDigest = digestB,
            .origin = QStringLiteral("system"),
            .removable = false,
            .componentApiVersion = QStringLiteral("1.0"),
            .runtimeKind = QStringLiteral("builtin-v1"),
            .factory = factory,
        });
        configuration.components.insert(component, {.enabled = true, .packageDigest = digestB});
        configuration.instances.insert(widget, {.componentId = component, .enabled = true,
            .settings = statusWidgetDefaults(component)});
        configuration.barLayouts[QStringLiteral("main")].end = {widget};

        const auto plan = buildSurfacePlan(catalog, configuration);
        QVERIFY2(plan, qPrintable(plan.errors.isEmpty() ? QString() : plan.errors.first().message));
        QCOMPARE(plan.value->barLayouts.value(QStringLiteral("main")).end, QStringList{widget});
        QCOMPARE(plan.value->instances.value(widget).factory, factory);
        const auto artifact = makeSurfacePlanArtifact(*plan.value);
        QVERIFY(artifact);
        const auto parsed = parseSurfacePlan(artifact.value->bytes);
        QVERIFY(parsed);
        QCOMPARE(*parsed.value, *plan.value);

        configuration.components[component].enabled = false;
        const auto dormant = buildSurfacePlan(catalog, configuration);
        QVERIFY(dormant);
        QVERIFY(!dormant.value->instances.contains(widget));
        QVERIFY(dormant.value->barLayouts.value(QStringLiteral("main")).end.isEmpty());
        configuration.components[component].enabled = true;
        const auto restored = buildSurfacePlan(catalog, configuration);
        QVERIFY(restored);
        QCOMPARE(*restored.value, *plan.value);

        configuration.instances[widget].enabled = false;
        const auto disabled = buildSurfacePlan(catalog, configuration);
        QVERIFY(disabled);
        QVERIFY(!disabled.value->instances.contains(widget));
        QVERIFY(disabled.value->barLayouts.value(QStringLiteral("main")).end.isEmpty());

        configuration.instances[widget].enabled = true;
        const bool media = component == QLatin1StringView(mediaComponentId);
        const bool activeWindow = component == QLatin1StringView(activeWindowComponentId);
        const bool systemMonitor = component == QLatin1StringView(systemMonitorComponentId);
        const bool privacy = component == QLatin1StringView(privacyIndicatorComponentId);
        const bool keyboardLayout = component == QLatin1StringView(keyboardLayoutComponentId);
        const bool keepAwake = component == QLatin1StringView(keepAwakeComponentId);
        const bool nightLight = component == QLatin1StringView(nightLightComponentId);
        const bool scratchPad = component == QLatin1StringView(scratchPadComponentId);
        const bool weather = component == QLatin1StringView(weatherComponentId);
        if (activeWindow || keyboardLayout || keepAwake || nightLight || scratchPad || weather || systemMonitor
            || privacy || media || isAudioWidget(component)
            || component == QLatin1StringView(bluetoothComponentId)) {
            auto settings = statusWidgetDefaults(component);
            if (activeWindow) {
                settings[QStringLiteral("scope")] = QStringLiteral("global");
                settings[QStringLiteral("showTitle")] = false;
                settings[QStringLiteral("showIcon")] = false;
                settings[QStringLiteral("layout")] = QStringLiteral("horizontal");
                settings[QStringLiteral("maxWidth")] = 310;
            } else if (keepAwake) {
                settings[QStringLiteral("duration")] = QStringLiteral("120");
                settings[QStringLiteral("scope")] = QStringLiteral("display");
                settings[QStringLiteral("display")] = QStringLiteral("icon-remaining");
            } else if (nightLight) {
                settings[QStringLiteral("display")] = QStringLiteral("icon-temperature");
            } else if (weather) {
                settings[QStringLiteral("showUnit")] = true;
            } else if (scratchPad) {
                settings[QStringLiteral("showIndicator")] = false;
            } else if (privacy) {
                settings[QStringLiteral("showIdle")] = false;
                settings[QStringLiteral("idleColor")] = QStringLiteral("#789abc");
                settings[QStringLiteral("captureColor")] = QStringLiteral("primary");
                settings[QStringLiteral("checkUsbCameras")] = true;
            } else if (keyboardLayout) {
                settings[QStringLiteral("keyboard")] = QStringLiteral("external-keyboard-2");
                settings[QStringLiteral("display")] = QStringLiteral("icon-code");
                settings[QStringLiteral("showCapsLock")] = true;
                settings[QStringLiteral("showNumLock")] = true;
            } else if (systemMonitor) {
                settings[QStringLiteral("metrics")] = QStringLiteral("memory");
                settings[QStringLiteral("display")] = QStringLiteral("graph-percent");
                settings[QStringLiteral("graphWidth")] = QStringLiteral("64");
                settings[QStringLiteral("graphHistory")] = QStringLiteral("15");
                settings[QStringLiteral("layout")] = QStringLiteral("stacked");
                settings[QStringLiteral("stackAlignment")] = QStringLiteral("right");
                settings[QStringLiteral("emphasis")] = QStringLiteral("value");
                settings[QStringLiteral("refresh")] = QStringLiteral("5s");
                settings[QStringLiteral("showGraphs")] = false;
                settings[QStringLiteral("showTemperature")] = false;
                settings[QStringLiteral("showFrequency")] = false;
                settings[QStringLiteral("showCores")] = false;
                settings[QStringLiteral("showMemoryDetails")] = false;
                settings[QStringLiteral("showVirtualMachines")] = true;
                settings[QStringLiteral("showGpu")] = false;
                settings[QStringLiteral("gpuDevice")] = QStringLiteral("0000:03:00.0");
                settings[QStringLiteral("showStorage")] = false;
                settings[QStringLiteral("storageDevice")] = QStringLiteral("sdb");
                settings[QStringLiteral("showDriveHealth")] = false;
                settings[QStringLiteral("driveWarnings")] = false;
                settings[QStringLiteral("driveTemperature")] = QStringLiteral("off");
                settings[QStringLiteral("showApplications")] = false;
                settings[QStringLiteral("applicationSort")] = QStringLiteral("memory");
                settings[QStringLiteral("applicationLimit")] = QStringLiteral("15");
                settings[QStringLiteral("showCpu")] = false;
                settings[QStringLiteral("showMemory")] = false;
                settings[QStringLiteral("sectionOrder")] =
                    QStringLiteral("virtualMachines,cpu,memory,storage,sensors,gpu,applications");
                settings[QStringLiteral("expandedSections")] = QStringLiteral("virtualMachines,applications");
                settings[QStringLiteral("showSensors")] = false;
                settings[QStringLiteral("sensorTemperature")] = QStringLiteral("60");
                settings[QStringLiteral("sensorFanMinimum")] = QStringLiteral("1");
                settings[QStringLiteral("sensorOverrides")] =
                    QStringLiteral(R"({"0123456789abcdef0123456789abcdef":{"hidden":true}})");
            } else if (media) {
                settings[QStringLiteral("display")] = QStringLiteral("icon");
                settings[QStringLiteral("showArtwork")] = false;
                settings[QStringLiteral("hideWhenInactive")] = false;
                settings[QStringLiteral("maxWidth")] = 400;
            } else if (isAudioWidget(component)) {
                settings[QStringLiteral("showLevel")] = true;
                settings[QStringLiteral("unit")] = QStringLiteral("decibels");
            } else {
                settings[QStringLiteral("display")] = QStringLiteral("battery");
                settings[QStringLiteral("layout")] = QStringLiteral("stacked");
                settings[QStringLiteral("stackAlignment")] = QStringLiteral("left");
            }
            if (settings.contains(QStringLiteral("order")))
                settings[QStringLiteral("order")] = QStringLiteral("value-first");
            configuration.instances[widget].settings = settings;
            const auto styled = buildSurfacePlan(catalog, configuration);
            QVERIFY(styled);
            QCOMPARE(styled.value->instances.value(widget).settings, settings);
            const auto bytes = makeSurfacePlanArtifact(*styled.value);
            QVERIFY(bytes);
            const auto roundTrip = parseSurfacePlan(bytes.value->bytes);
            QVERIFY(roundTrip);
            QCOMPARE(*roundTrip.value, *styled.value);
            if (privacy || keyboardLayout) {
                const auto copy = QStringLiteral("b5e1782d-580c-424f-9094-1282456f73c7");
                const auto key = privacy ? QStringLiteral("checkUsbCameras") : QStringLiteral("keyboard");
                auto both = configuration;
                auto other = settings;
                if (privacy)
                    other[key] = false;
                else
                    other.remove(key);
                both.instances.insert(copy, {.componentId = component, .enabled = true, .settings = other});
                both.barLayouts[QStringLiteral("main")].end.append(copy);
                const auto independent = buildSurfacePlan(catalog, both);
                QVERIFY(independent);
                QCOMPARE(independent.value->instances.value(copy).settings, other);
                QCOMPARE(independent.value->instances.value(widget).settings, settings);
                both.instances[copy].settings[key] = privacy ? QStringLiteral("true") : QStringLiteral("all");
                QVERIFY(!buildSurfacePlan(catalog, both));
            }
        }
        configuration.instances[widget].settings = {{QStringLiteral("customCommand"), true}};
        QVERIFY(!buildSurfacePlan(catalog, configuration));
        configuration.instances[widget].settings = statusWidgetDefaults(component);
        catalog.entries[component].capabilityIds = {QString::fromLatin1(launcherOpenCapability)};
        QVERIFY(!buildSurfacePlan(catalog, configuration));
        catalog.entries[component].capabilityIds.clear();
        catalog.entries[component].factory = factory == QLatin1StringView(systemTrayComponentFactory)
            ? QString::fromLatin1(notificationsComponentFactory) : QString::fromLatin1(systemTrayComponentFactory);
        QVERIFY(!buildSurfacePlan(catalog, configuration));
        catalog.entries[component].factory = factory;
        catalog.entries[component].origin = QStringLiteral("user");
        QVERIFY(!buildSurfacePlan(catalog, configuration));
    }

    void buildsDefaultEffectivePlan()
    {
        const auto plan = buildSurfacePlan(
            catalogSnapshot(),
            configurationSnapshot()
        );
        QVERIFY(plan);
        QCOMPARE(plan.value->catalogDigest, digestA);
        QCOMPARE(plan.value->configurationRevision, 4ULL);
        QCOMPARE(plan.value->instances.size(), 1);
        QCOMPARE(
            plan.value->barLayouts.value(QStringLiteral("main")).start,
            QStringList{instanceId}
        );
    }

    void buildsLauncherBeforeWorkspaceFromProtectedDefault()
    {
        const auto plan = buildSurfacePlan(
            catalogSnapshotWithLauncher(),
            configurationSnapshotWithLauncher()
        );
        QVERIFY(plan);
        QCOMPARE(plan.value->instances.size(), 2);
        QCOMPARE(
            plan.value->barLayouts.value(QStringLiteral("main")).start,
            QStringList({
                QString::fromLatin1(launcherDefaultInstanceId),
                instanceId,
            })
        );
        const auto launcher = plan.value->instances.value(
            QString::fromLatin1(launcherDefaultInstanceId)
        );
        QCOMPARE(launcher.componentId, QLatin1StringView(launcherComponentId));
        QCOMPARE(
            launcher.factory,
            QLatin1StringView(launcherComponentFactory)
        );
        QVERIFY(launcher.settings.isEmpty());
    }

    void rejectsMalformedProtectedLauncherAuthority()
    {
        auto catalog = catalogSnapshotWithLauncher();
        catalog.entries[QString::fromLatin1(launcherComponentId)].factory =
            QStringLiteral("search");
        const auto plan = buildSurfacePlan(
            catalog,
            configurationSnapshotWithLauncher()
        );
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.invalid-builtin-factory")
        );
    }

    void disabledOrInertRecordsProduceAuthoritativeEmpty()
    {
        auto configuration = configurationSnapshot();
        configuration.components[workspaceId].enabled = false;
        auto plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(plan);
        QVERIFY(plan.value->instances.isEmpty());
        QVERIFY(plan.value->barLayouts.value(QStringLiteral("main")).start.isEmpty());

        configuration = configurationSnapshot();
        configuration.instances[instanceId].enabled = false;
        plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(plan);
        QVERIFY(plan.value->instances.isEmpty());

        configuration = configurationSnapshot();
        configuration.components[workspaceId].packageDigest = QString(64, u'c');
        plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(plan);
        QVERIFY(plan.value->instances.isEmpty());
    }

    void rejectsMismatchedCatalogOrBuiltInAuthority()
    {
        auto configuration = configurationSnapshot();
        configuration.catalogDigest = QString(64, u'c');
        auto plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.catalog-mismatch")
        );

        auto catalog = catalogSnapshot();
        catalog.entries[workspaceId].origin = QStringLiteral("user");
        plan = buildSurfacePlan(catalog, configurationSnapshot());
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.invalid-builtin-factory")
        );

        configuration = configurationSnapshot();
        configuration.components[workspaceId].grantedCapabilities = {
            QString::fromLatin1(workspacesReadCapability)
        };
        plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.invalid-effective-instance")
        );
    }

    void rejectsInvalidPlacementAndSettings()
    {
        auto configuration = configurationSnapshot();
        configuration.barLayouts[QStringLiteral("main")].center = {instanceId};
        auto plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.duplicate-placement")
        );

        configuration = configurationSnapshot();
        configuration.instances[instanceId].settings.insert(
            QStringLiteral("scrollMode"),
            QStringLiteral("wrap")
        );
        plan = buildSurfacePlan(catalogSnapshot(), configuration);
        QVERIFY(!plan);
        QCOMPARE(
            plan.errors.constFirst().code,
            QStringLiteral("component-runtime.invalid-effective-instance")
        );
    }

    void controllerRetainsLastKnownGood()
    {
        HyprShelld::ComponentPlanController controller;
        QSignalSpy changed(&controller, &HyprShelld::ComponentPlanController::runtimeChanged);
        QCOMPARE(controller.stateName(), QStringLiteral("hydrating"));
        QCOMPARE(controller.revision(), 0ULL);

        QVERIFY(controller.acceptSnapshots(
            catalogSnapshot(),
            configurationSnapshot()
        ));
        QCOMPARE(controller.stateName(), QStringLiteral("authoritative"));
        QVERIFY(controller.revision() != 0);
        const auto revision = controller.revision();
        const auto digest = controller.digest();

        controller.beginHydration();
        QCOMPARE(controller.stateName(), QStringLiteral("retained"));
        QCOMPARE(controller.revision(), revision);
        controller.hydrationFailed(QStringLiteral("new snapshot is invalid"));
        QCOMPARE(controller.stateName(), QStringLiteral("retained"));
        QCOMPARE(controller.digest(), digest);

        auto configuration = configurationSnapshot();
        configuration.components[workspaceId].enabled = false;
        configuration.revision += 1;
        QVERIFY(controller.acceptSnapshots(catalogSnapshot(), configuration));
        QCOMPARE(controller.stateName(), QStringLiteral("authoritative"));
        QVERIFY(controller.revision() != revision);
        QVERIFY(controller.artifact()->plan.instances.isEmpty());
        QVERIFY(changed.count() >= 4);
    }

    void coldFailureNeverInventsAPlan()
    {
        HyprShelld::ComponentPlanController controller;
        controller.sourceUnavailable(QStringLiteral("component truth unavailable"));
        QCOMPARE(controller.stateName(), QStringLiteral("unavailable"));
        QCOMPARE(controller.revision(), 0ULL);
        QVERIFY(controller.digest().isEmpty());
        QVERIFY(controller.artifact() == nullptr);
    }
};

} // namespace

QTEST_GUILESS_MAIN(ComponentPlanTest)

#include "component_plan_test.moc"
