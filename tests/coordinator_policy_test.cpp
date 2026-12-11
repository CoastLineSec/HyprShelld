#include "coordinator_policy.h"

#include <QHash>
#include <QtTest>

using HyprShelld::CoordinatorPolicy;

namespace {

const QString configUnit = QStringLiteral("hyprshelld-configd.service");
const QString componentUnit = QStringLiteral("hyprshelld-componentd.service");
const QString compositorUnit = QStringLiteral("hyprshelld-compositord.service");
const QString searchUnit = QStringLiteral("hyprshelld-searchd.service");
const QString colorUnit = QStringLiteral("hyprshelld-colord.service");
const QString barUnit = QStringLiteral("hyprshelld-bard.service");
const QString dockUnit = QStringLiteral("hyprshelld-dockd.service");
const QString trayUnit = QStringLiteral("hyprshelld-trayd.service");
const QString audioUnit = QStringLiteral("hyprshelld-audiod.service");
const QString launcherUnit = QStringLiteral("hyprshelld-launcherd.service");
const QString surfaceUnit = QStringLiteral("hyprshelld-surfaced.service");

} // namespace

class CoordinatorPolicyTest final : public QObject {
    Q_OBJECT

private slots:
    void exposesExactAllowlist()
    {
        QCOMPARE(
            CoordinatorPolicy::allowedUnits(),
            QStringList({
                configUnit,
                componentUnit,
                compositorUnit,
                searchUnit,
                colorUnit,
                surfaceUnit,
                barUnit,
                launcherUnit,
                dockUnit,
                trayUnit,
                audioUnit,
            })
        );
        QVERIFY(CoordinatorPolicy::isKnown(configUnit));
        QVERIFY(CoordinatorPolicy::isKnown(componentUnit));
        QVERIFY(CoordinatorPolicy::isKnown(compositorUnit));
        QVERIFY(CoordinatorPolicy::isKnown(searchUnit));
        QVERIFY(CoordinatorPolicy::isKnown(colorUnit));
        QVERIFY(CoordinatorPolicy::isKnown(surfaceUnit));
        QVERIFY(CoordinatorPolicy::isKnown(barUnit));
        QVERIFY(CoordinatorPolicy::isKnown(trayUnit));
        QVERIFY(CoordinatorPolicy::isKnown(audioUnit));
        QVERIFY(CoordinatorPolicy::isKnown(launcherUnit));
        QVERIFY(!CoordinatorPolicy::isKnown(QStringLiteral("hyprshelld-launchd.service")));
        QVERIFY(!CoordinatorPolicy::isKnown(QStringLiteral("hyprshelld.service")));
        QVERIFY(!CoordinatorPolicy::isKnown(configUnit + QLatin1Char(' ')));
    }

    void ignoresNonfailureStatesBeforeFailure()
    {
        CoordinatorPolicy policy;

        for (const auto &state : {
                 QStringLiteral("inactive"),
                 QStringLiteral("activating"),
                 QStringLiteral("deactivating"),
                 QStringLiteral("reloading"),
                 QStringLiteral("unknown"),
             }) {
            QVERIFY(!policy.applySnapshot({{configUnit, state}}));
            QVERIFY(policy.healthy());
            QVERIFY(policy.failedUnits().isEmpty());
            QVERIFY(policy.failureSummary().isEmpty());
        }
    }

    void latchesFailuresUntilActiveRecovery()
    {
        CoordinatorPolicy policy;

        QVERIFY(policy.applySnapshot({
            {configUnit, QStringLiteral("failed")},
            {componentUnit, QStringLiteral("active")},
            {compositorUnit, QStringLiteral("active")},
            {searchUnit, QStringLiteral("active")},
            {surfaceUnit, QStringLiteral("active")},
        }));
        QVERIFY(!policy.healthy());
        QVERIFY(policy.isFailed(configUnit));
        QCOMPARE(policy.failedUnits(), QStringList({configUnit}));
        QCOMPARE(
            policy.failureSummary(),
            QStringLiteral("A HyprShelld component needs attention.")
        );

        for (const auto &state : {
                 QStringLiteral("inactive"),
                 QStringLiteral("activating"),
                 QStringLiteral("deactivating"),
                 QStringLiteral("failed"),
             }) {
            QVERIFY(!policy.applySnapshot({{configUnit, state}}));
            QVERIFY(policy.isFailed(configUnit));
        }

        QVERIFY(policy.applySnapshot({{componentUnit, QStringLiteral("failed")}}));
        QCOMPARE(policy.failedUnits(), QStringList({componentUnit, configUnit}));
        QCOMPARE(
            policy.failureSummary(),
            QStringLiteral("2 HyprShelld components need attention.")
        );

        QVERIFY(policy.applySnapshot({{surfaceUnit, QStringLiteral("failed")}}));
        QCOMPARE(
            policy.failedUnits(),
            QStringList({componentUnit, configUnit, surfaceUnit})
        );
        QCOMPARE(
            policy.failureSummary(),
            QStringLiteral("3 HyprShelld components need attention.")
        );

        QVERIFY(policy.applySnapshot({{compositorUnit, QStringLiteral("failed")}}));
        QCOMPARE(
            policy.failedUnits(),
            QStringList({
                componentUnit,
                compositorUnit,
                configUnit,
                surfaceUnit,
            })
        );
        QCOMPARE(
            policy.failureSummary(),
            QStringLiteral("4 HyprShelld components need attention.")
        );

        QVERIFY(policy.applySnapshot({{searchUnit, QStringLiteral("failed")}}));
        QCOMPARE(
            policy.failedUnits(),
            QStringList({
                componentUnit,
                compositorUnit,
                configUnit,
                searchUnit,
                surfaceUnit,
            })
        );
        QCOMPARE(
            policy.failureSummary(),
            QStringLiteral("5 HyprShelld components need attention.")
        );

        QVERIFY(policy.applySnapshot({{configUnit, QStringLiteral("active")}}));
        QCOMPARE(
            policy.failedUnits(),
            QStringList({componentUnit, compositorUnit, searchUnit, surfaceUnit})
        );
        QVERIFY(policy.applySnapshot({{componentUnit, QStringLiteral("active")}}));
        QCOMPARE(
            policy.failedUnits(),
            QStringList({compositorUnit, searchUnit, surfaceUnit})
        );
        QVERIFY(policy.applySnapshot({{compositorUnit, QStringLiteral("active")}}));
        QCOMPARE(policy.failedUnits(), QStringList({searchUnit, surfaceUnit}));
        QVERIFY(policy.applySnapshot({{searchUnit, QStringLiteral("active")}}));
        QCOMPARE(policy.failedUnits(), QStringList({surfaceUnit}));
        QVERIFY(policy.applySnapshot({{surfaceUnit, QStringLiteral("active")}}));
        QVERIFY(policy.healthy());
        QVERIFY(policy.failedUnits().isEmpty());
        QVERIFY(policy.failureSummary().isEmpty());
    }

    void optionalComponentsClearFailuresWhenStopped()
    {
        for (const auto &unit : {dockUnit, trayUnit}) {
            CoordinatorPolicy policy;
            QVERIFY(policy.applySnapshot({{unit, QStringLiteral("failed")}}));
            QVERIFY(!policy.applySnapshot({{unit, QStringLiteral("deactivating")}}));
            QVERIFY(policy.isFailed(unit));
            QVERIFY(policy.applySnapshot({{unit, QStringLiteral("inactive")}}));
            QVERIFY(policy.healthy());
        }
    }

    void ignoresMissingAndUnknownSnapshotEntries()
    {
        CoordinatorPolicy policy;
        QVERIFY(policy.applySnapshot({{configUnit, QStringLiteral("failed")}}));

        QVERIFY(!policy.applySnapshot({
            {QStringLiteral("unrelated.service"), QStringLiteral("active")},
        }));
        QVERIFY(policy.isFailed(configUnit));
    }
};

QTEST_APPLESS_MAIN(CoordinatorPolicyTest)

#include "coordinator_policy_test.moc"
