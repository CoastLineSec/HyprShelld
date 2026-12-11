#include "component/builtin_component_defaults.h"
#include "component/component_contract.h"
#include "component/surface_plan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

namespace {

constexpr auto instanceId =
    HyprShelld::Components::workspaceSwitcherDefaultInstanceId;

HyprShelld::Components::SurfacePlan defaultPlan()
{
    using namespace HyprShelld::Components;

    SurfacePlan plan;
    plan.catalogDigest = QString(64, QLatin1Char('a'));
    plan.configurationRevision = 18;
    plan.instances.insert(QString::fromLatin1(instanceId), {
        .componentId = QString::fromLatin1(workspaceSwitcherId),
        .componentType = QStringLiteral("bar-widget"),
        .packageDigest = QString(64, QLatin1Char('b')),
        .runtimeKind = QStringLiteral("builtin-v1"),
        .factory = QString::fromLatin1(workspaceSwitcherFactory),
        .settings = workspaceSwitcherDefaultSettings(),
    });
    plan.barLayouts.insert(QStringLiteral("main"), {
        .outputMode = QStringLiteral("all"),
        .start = {QString::fromLatin1(instanceId)},
    });
    return plan;
}

HyprShelld::Components::SurfacePlan launcherPlan()
{
    using namespace HyprShelld::Components;

    auto plan = defaultPlan();
    const auto launcherInstanceId = QString::fromLatin1(
        launcherDefaultInstanceId
    );
    plan.instances.insert(launcherInstanceId, {
        .componentId = QString::fromLatin1(launcherComponentId),
        .componentType = QStringLiteral("bar-widget"),
        .packageDigest = QString(64, QLatin1Char('c')),
        .runtimeKind = QStringLiteral("builtin-v1"),
        .factory = QString::fromLatin1(launcherComponentFactory),
        .settings = {},
    });
    plan.barLayouts[QStringLiteral("main")].start.prepend(
        launcherInstanceId
    );
    return plan;
}

class SurfacePlanTest final : public QObject {
    Q_OBJECT

private slots:
    void timeAcceptsFaceOptionsAndRejectsSharedClockSettings()
    {
        using namespace HyprShelld::Components;
        auto plan = defaultPlan();
        const auto id = QString::fromLatin1(timeDefaultInstanceId);
        plan.instances.insert(id, {
            .componentId = QString::fromLatin1(timeComponentId),
            .componentType = QStringLiteral("bar-widget"),
            .packageDigest = QString(64, QLatin1Char('c')),
            .runtimeKind = QStringLiteral("builtin-v1"),
            .factory = QString::fromLatin1(timeComponentFactory),
            .settings = timeDefaultSettings(),
        });
        plan.barLayouts[QStringLiteral("main")].center = {id};
        QCOMPARE(timeDefaultSettings().value(QStringLiteral("displayMode")).toString(), QStringLiteral("date-time"));
        auto &actionSettings = plan.instances[id].settings;
        QCOMPARE(actionSettings.value(QStringLiteral("clickAction")).toString(), QStringLiteral("calendar"));
        actionSettings.insert(QStringLiteral("clickAction"), QStringLiteral("time-settings"));
        QVERIFY(makeSurfacePlanArtifact(plan));
        actionSettings.insert(QStringLiteral("order"), QStringLiteral("date-first"));
        actionSettings.insert(QStringLiteral("layout"), QStringLiteral("stacked"));
        for (const auto &emphasis : {QStringLiteral("equal"), QStringLiteral("time"), QStringLiteral("date")}) {
            actionSettings.insert(QStringLiteral("emphasis"), emphasis);
            QVERIFY(makeSurfacePlanArtifact(plan));
        }
        for (const auto &alignment : {QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")}) {
            actionSettings.insert(QStringLiteral("stackAlignment"), alignment);
            QVERIFY(makeSurfacePlanArtifact(plan));
        }
        actionSettings.insert(QStringLiteral("stackAlignment"), QStringLiteral("diagonal"));
        QVERIFY(!makeSurfacePlanArtifact(plan));
        actionSettings.remove(QStringLiteral("stackAlignment"));  // Prior shared-calendar face.
        actionSettings.insert(QStringLiteral("showLocalEvents"), false);
        const auto source = QStringLiteral("bccb07d3-c379-42e1-b082-cb7770aa968e");
        actionSettings.insert(QStringLiteral("sharedCalendars"), QJsonArray{source});
        QVERIFY(makeSurfacePlanArtifact(plan));
        actionSettings.insert(QStringLiteral("sharedCalendars"), QJsonArray{source, source});
        QVERIFY(!makeSurfacePlanArtifact(plan));
        actionSettings.remove(QStringLiteral("sharedCalendars"));
        QVERIFY(makeSurfacePlanArtifact(plan)); // Clock before online selections.
        actionSettings.insert(QStringLiteral("showLocalEvents"), QStringLiteral("true"));
        QVERIFY(!makeSurfacePlanArtifact(plan));
        actionSettings.remove(QStringLiteral("showLocalEvents"));
        QVERIFY(makeSurfacePlanArtifact(plan));  // Clock layout before local agendas.
        const auto configured = actionSettings;
        for (const auto &key : {QStringLiteral("layout"), QStringLiteral("order"),
                                QStringLiteral("emphasis"), QStringLiteral("clickAction")}) {
            actionSettings.remove(key);
            QVERIFY(!makeSurfacePlanArtifact(plan));
            actionSettings.insert(key, QStringLiteral("unsupported"));
            QVERIFY(!makeSurfacePlanArtifact(plan));
            actionSettings = configured;
        }
        for (const auto &key : {QStringLiteral("layout"), QStringLiteral("order"), QStringLiteral("emphasis")})
            actionSettings.remove(key);
        QVERIFY(makeSurfacePlanArtifact(plan));  // Historical face with a saved click action.
        actionSettings.insert(QStringLiteral("clickAction"), QStringLiteral("launch"));
        QVERIFY(!makeSurfacePlanArtifact(plan));
        actionSettings.remove(QStringLiteral("clickAction"));  // Previous three-field activation.

        QVERIFY(makeSurfacePlanArtifact(plan));
        auto &settings = plan.instances[id].settings;
        settings.insert(QStringLiteral("displayMode"), QStringLiteral("date"));
        settings.insert(QStringLiteral("dateStyle"), QStringLiteral("custom"));
        settings.insert(QStringLiteral("customDateFormat"), QStringLiteral("ddd, d MMM"));
        QVERIFY(makeSurfacePlanArtifact(plan));
        for (const auto &invalid : {QString(), QString(65, QLatin1Char('d')), QStringLiteral("d\nM")}) {
            settings.insert(QStringLiteral("customDateFormat"), invalid);
            QVERIFY(!makeSurfacePlanArtifact(plan));
        }
        for (const auto seconds : {false, true}) {
            plan.instances[id].settings = {
                {QStringLiteral("showSeconds"), seconds},
            };
            QVERIFY(!makeSurfacePlanArtifact(plan));
        }
        plan.instances[id].settings.insert(QStringLiteral("showSeconds"), 1);
        QVERIFY(!makeSurfacePlanArtifact(plan));
        plan.instances[id].settings = {};
        QVERIFY(makeSurfacePlanArtifact(plan));
        for (const auto &key : {QStringLiteral("leadingZero"), QStringLiteral("showPeriod")}) {
            plan.instances[id].settings = timeDefaultSettings();
            plan.instances[id].settings.insert(key, true);
            QVERIFY(!makeSurfacePlanArtifact(plan));
        }
        plan.instances[id].settings = timeDefaultSettings();
        plan.instances[id].settings.insert(QStringLiteral("hourCycle"), QStringLiteral("24h"));
        QVERIFY(!makeSurfacePlanArtifact(plan));
    }
    void roundTripsDeterministically()
    {
        const auto plan = defaultPlan();
        const auto first = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY2(first, qPrintable(first.errors.value(0).message));
        QCOMPARE(first.value->plan, plan);
        QCOMPARE(first.value->digest.size(), 64);
        QVERIFY(first.value->revision != 0);
        QCOMPARE(
            HyprShelld::Components::surfacePlanDigest(first.value->bytes),
            first.value->digest
        );
        QCOMPARE(
            HyprShelld::Components::surfacePlanRevision(first.value->digest),
            first.value->revision
        );

        const auto second = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(second);
        QCOMPARE(second.value->bytes, first.value->bytes);
        QCOMPARE(second.value->digest, first.value->digest);

        auto changed = plan;
        auto instance = changed.instances.value(QString::fromLatin1(instanceId));
        instance.settings.insert(QStringLiteral("showNames"), true);
        changed.instances.insert(QString::fromLatin1(instanceId), instance);
        const auto third = HyprShelld::Components::makeSurfacePlanArtifact(changed);
        QVERIFY(third);
        QVERIFY(third.value->digest != first.value->digest);
        QVERIFY(third.value->revision != first.value->revision);
    }

    void acceptsAuthoritativeEmptyPlan()
    {
        auto plan = defaultPlan();
        plan.instances.clear();
        plan.barLayouts[QStringLiteral("main")].start.clear();

        const auto artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(artifact);
        QVERIFY(artifact.value->revision != 0);
        QVERIFY(artifact.value->plan.instances.isEmpty());
        QCOMPARE(artifact.value->plan.barLayouts.size(), 1);
    }

    void acceptsOnlyTheClosedLauncherFactoryTuple()
    {
        const auto plan = launcherPlan();
        const auto artifact =
            HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(artifact);
        QCOMPARE(artifact.value->plan, plan);
        QCOMPARE(
            artifact.value->plan.barLayouts.value(
                QStringLiteral("main")
            ).start.constFirst(),
            QLatin1StringView(
                HyprShelld::Components::launcherDefaultInstanceId
            )
        );

        auto invalid = plan;
        auto launcher = invalid.instances.value(QString::fromLatin1(
            HyprShelld::Components::launcherDefaultInstanceId
        ));
        launcher.settings.insert(QStringLiteral("unknown"), true);
        invalid.instances.insert(
            QString::fromLatin1(
                HyprShelld::Components::launcherDefaultInstanceId
            ),
            launcher
        );
        const auto rejected =
            HyprShelld::Components::makeSurfacePlanArtifact(invalid);
        QVERIFY(!rejected);
        QCOMPARE(
            rejected.errors.constFirst().code,
            QStringLiteral("surface-plan.unsupported-factory-instance")
        );
    }

    void rejectsDuplicateJsonKeys()
    {
        const QByteArray bytes = R"JSON({
          "formatVersion":1,
          "formatVersion":1,
          "catalogDigest":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
          "configurationRevision":"0",
          "instances":{},
          "layouts":{"bars":{}}
        })JSON";
        const auto parsed = HyprShelld::Components::parseSurfacePlan(bytes);
        QVERIFY(!parsed);
        QCOMPARE(parsed.errors.constFirst().code, QStringLiteral("json.duplicate-key"));
    }

    void rejectsUnsupportedOrUnclosedValues()
    {
        auto document = QJsonDocument::fromJson(
            HyprShelld::Components::makeSurfacePlanArtifact(defaultPlan())
                .value->bytes
        );
        auto root = document.object();
        root.insert(QStringLiteral("unknown"), true);
        auto parsed = HyprShelld::Components::parseSurfacePlan(
            QJsonDocument(root).toJson(QJsonDocument::Compact)
        );
        QVERIFY(!parsed);
        QCOMPARE(
            parsed.errors.constFirst().code,
            QStringLiteral("surface-plan.closed-object")
        );

        root.remove(QStringLiteral("unknown"));
        auto layouts = root.value(QStringLiteral("layouts")).toObject();
        auto bars = layouts.value(QStringLiteral("bars")).toObject();
        auto main = bars.value(QStringLiteral("main")).toObject();
        auto outputs = main.value(QStringLiteral("outputs")).toObject();
        outputs.insert(QStringLiteral("mode"), QStringLiteral("named"));
        main.insert(QStringLiteral("outputs"), outputs);
        bars.insert(QStringLiteral("main"), main);
        layouts.insert(QStringLiteral("bars"), bars);
        root.insert(QStringLiteral("layouts"), layouts);
        parsed = HyprShelld::Components::parseSurfacePlan(
            QJsonDocument(root).toJson(QJsonDocument::Compact)
        );
        QVERIFY(!parsed);
        QCOMPARE(
            parsed.errors.constFirst().code,
            QStringLiteral("surface-plan.unsupported-output-selector")
        );
    }

    void rejectsDanglingDuplicateAndUnplacedInstances()
    {
        auto plan = defaultPlan();
        plan.barLayouts[QStringLiteral("main")].start = {
            QStringLiteral("11111111-1111-4111-8111-111111111111")
        };
        auto artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(!artifact);
        QCOMPARE(
            artifact.errors.constFirst().code,
            QStringLiteral("surface-plan.dangling-instance")
        );

        plan = defaultPlan();
        plan.barLayouts[QStringLiteral("main")].center = {
            QString::fromLatin1(instanceId)
        };
        artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(!artifact);
        QCOMPARE(
            artifact.errors.constFirst().code,
            QStringLiteral("surface-plan.duplicate-placement")
        );

        plan = defaultPlan();
        plan.barLayouts[QStringLiteral("main")].start.clear();
        artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(!artifact);
        QCOMPARE(
            artifact.errors.constFirst().code,
            QStringLiteral("surface-plan.unplaced-instance")
        );
    }

    void rejectsWrongFactoryAndSettings()
    {
        auto plan = defaultPlan();
        auto instance = plan.instances.value(QString::fromLatin1(instanceId));
        instance.factory = QStringLiteral("other");
        plan.instances.insert(QString::fromLatin1(instanceId), instance);
        auto artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(!artifact);
        QCOMPARE(
            artifact.errors.constFirst().code,
            QStringLiteral("surface-plan.unsupported-factory-instance")
        );

        plan = defaultPlan();
        instance = plan.instances.value(QString::fromLatin1(instanceId));
        instance.settings.insert(QStringLiteral("maximumApplications"), 6);
        plan.instances.insert(QString::fromLatin1(instanceId), instance);
        artifact = HyprShelld::Components::makeSurfacePlanArtifact(plan);
        QVERIFY(!artifact);
        QCOMPARE(
            artifact.errors.constFirst().code,
            QStringLiteral("surface-plan.unsupported-factory-instance")
        );
    }
};

} // namespace

QTEST_GUILESS_MAIN(SurfacePlanTest)

#include "surface_plan_test.moc"
