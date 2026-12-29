#include "coordinator1_interface.h"
#include "coordinator_service.h"
#include "systemd_user_manager.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QXmlStreamReader>
#include <QtTest>

#include <algorithm>
#include <memory>

namespace {

const QString shellTarget = QStringLiteral("hyprshelld.target");
const QString trayRenderer = QStringLiteral("org.hyprshelld.TrayRenderer1");
const QString coordinatorBusName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString coordinatorObjectPath = QStringLiteral("/org/hyprshelld/Coordinator1");
const QString coordinatorInterface = QStringLiteral("org.hyprshelld.Coordinator1");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");

const QString systemdBusName = QStringLiteral("org.freedesktop.systemd1");
const QString systemdManagerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString systemdManagerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");
const QString systemdUnitInterface = QStringLiteral("org.freedesktop.systemd1.Unit");

const QString configdUnit = QStringLiteral("hyprshelld-configd.service");
const QString componentdUnit = QStringLiteral("hyprshelld-componentd.service");
const QString compositordUnit = QStringLiteral("hyprshelld-compositord.service");
const QString searchdUnit = QStringLiteral("hyprshelld-searchd.service");
const QString colordUnit = QStringLiteral("hyprshelld-colord.service");
const QString barUnit = QStringLiteral("hyprshelld-bard.service");
const QString dockUnit = QStringLiteral("hyprshelld-dockd.service");
const QString trayUnit = QStringLiteral("hyprshelld-trayd.service");
const QString audioUnit = QStringLiteral("hyprshelld-audiod.service");
const QString launcherUnit = QStringLiteral("hyprshelld-launcherd.service");
const QString surfacedUnit = QStringLiteral("hyprshelld-surfaced.service");

const QString unknownComponentError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.UnknownComponent"
);
const QString componentNotFailedError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.ComponentNotFailed"
);
const QString restartFailedError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.RestartFailed"
);

struct SystemdUnitRecord {
    QString name;
    QString description;
    QString loadState;
    QString activeState;
    QString subState;
    QString following;
    QDBusObjectPath unitPath;
    quint32 jobId = 0;
    QString jobType;
    QDBusObjectPath jobPath;
};

using SystemdUnitRecordList = QList<SystemdUnitRecord>;

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitRecord &record)
{
    argument.beginStructure();
    argument << record.name
             << record.description
             << record.loadState
             << record.activeState
             << record.subState
             << record.following
             << record.unitPath
             << record.jobId
             << record.jobType
             << record.jobPath;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(
    const QDBusArgument &argument,
    SystemdUnitRecord &record
)
{
    argument.beginStructure();
    argument >> record.name
             >> record.description
             >> record.loadState
             >> record.activeState
             >> record.subState
             >> record.following
             >> record.unitPath
             >> record.jobId
             >> record.jobType
             >> record.jobPath;
    argument.endStructure();
    return argument;
}

QString unitPathForName(const QString &unitName)
{
    if (unitName == configdUnit) {
        return QStringLiteral(
            "/org/freedesktop/systemd1/unit/hyprshelld_2dconfigd_2eservice"
        );
    }

    if (unitName == surfacedUnit) {
        return QStringLiteral(
            "/org/freedesktop/systemd1/unit/hyprshelld_2dsurfaced_2eservice"
        );
    }

    if (unitName == componentdUnit) {
        return QStringLiteral(
            "/org/freedesktop/systemd1/unit/hyprshelld_2dcomponentd_2eservice"
        );
    }

    if (unitName == compositordUnit) {
        return QStringLiteral(
            "/org/freedesktop/systemd1/unit/hyprshelld_2dcompositord_2eservice"
        );
    }

    if (unitName == searchdUnit) {
        return QStringLiteral(
            "/org/freedesktop/systemd1/unit/hyprshelld_2dsearchd_2eservice"
        );
    }

    if (unitName == audioUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2daudiod_2eservice");
    if (unitName == trayUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2dtrayd_2eservice");
    if (unitName == dockUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2ddockd_2eservice");
    if (unitName == launcherUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2dlauncherd_2eservice");

    if (unitName == barUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2dbard_2eservice");

    if (unitName == colordUnit)
        return QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2dcolord_2eservice");

    return QStringLiteral("/org/freedesktop/systemd1/unit/not_2dfound");
}

QString subStateForActiveState(const QString &activeState)
{
    if (activeState == QStringLiteral("active")) {
        return QStringLiteral("running");
    }
    if (activeState == QStringLiteral("failed")) {
        return QStringLiteral("failed");
    }
    if (activeState == QStringLiteral("activating")) {
        return QStringLiteral("start");
    }
    return QStringLiteral("dead");
}

QString attribute(const QXmlStreamReader &xml, const char16_t *name)
{
    return xml.attributes().value(QStringView(name)).toString();
}

QStringList describeInterface(QXmlStreamReader &xml, QString &error)
{
    QStringList description;
    QString memberKind;
    QString memberName;
    bool insideTarget = false;

    while (!xml.atEnd()) {
        xml.readNext();

        if (xml.isStartElement()) {
            const auto element = xml.name();
            if (element == u"interface") {
                insideTarget = attribute(xml, u"name") == coordinatorInterface;
                if (insideTarget) {
                    description.append(
                        QStringLiteral("interface=") + coordinatorInterface
                    );
                }
            } else if (insideTarget && element == u"property") {
                memberKind = QStringLiteral("property");
                memberName = attribute(xml, u"name");
                description.append(
                    QStringLiteral("property=%1:%2:%3")
                        .arg(
                            memberName,
                            attribute(xml, u"type"),
                            attribute(xml, u"access")
                        )
                );
            } else if (insideTarget
                       && (element == u"method" || element == u"signal")) {
                memberKind = element.toString();
                memberName = attribute(xml, u"name");
                description.append(
                    QStringLiteral("%1=%2").arg(memberKind, memberName)
                );
            } else if (insideTarget && element == u"arg") {
                description.append(
                    QStringLiteral("arg=%1:%2:%3:%4:%5")
                        .arg(
                            memberKind,
                            memberName,
                            attribute(xml, u"name"),
                            attribute(xml, u"type"),
                            attribute(xml, u"direction")
                        )
                );
            } else if (insideTarget && element == u"annotation") {
                description.append(
                    QStringLiteral("annotation=%1:%2:%3:%4")
                        .arg(
                            memberKind,
                            memberName,
                            attribute(xml, u"name"),
                            attribute(xml, u"value")
                        )
                );
            }
        } else if (xml.isEndElement()) {
            const auto element = xml.name();
            if (insideTarget
                && (element == u"property"
                    || element == u"method"
                    || element == u"signal")) {
                memberKind.clear();
                memberName.clear();
            } else if (element == u"interface" && insideTarget) {
                insideTarget = false;
            }
        }
    }

    if (xml.hasError()) {
        error = xml.errorString();
        return {};
    }

    description.sort();
    return description;
}

QStringList describeInterface(const QString &xmlText, QString &error)
{
    QXmlStreamReader xml(xmlText);
    return describeInterface(xml, error);
}

QStringList describeInterfaceFile(const QString &path, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = file.errorString();
        return {};
    }

    QXmlStreamReader xml(&file);
    return describeInterface(xml, error);
}

QStringList sorted(QStringList values)
{
    values.sort();
    return values;
}

} // namespace

Q_DECLARE_METATYPE(SystemdUnitRecord)
Q_DECLARE_METATYPE(SystemdUnitRecordList)

class FakeSystemdManager final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Manager")

public:
    explicit FakeSystemdManager(const QDBusConnection &bus, QObject *parent = nullptr)
        : QObject(parent)
        , bus_(bus)
    {
        reset();
    }

    void reset()
    {
        activeStates_.clear();
        activeStates_.insert(shellTarget, QStringLiteral("activating"));
        activeStates_.insert(configdUnit, QStringLiteral("active"));
        activeStates_.insert(componentdUnit, QStringLiteral("active"));
        activeStates_.insert(compositordUnit, QStringLiteral("active"));
        activeStates_.insert(searchdUnit, QStringLiteral("active"));
        activeStates_.insert(colordUnit, QStringLiteral("active"));
        activeStates_.insert(audioUnit, QStringLiteral("active"));
        activeStates_.insert(barUnit, QStringLiteral("active"));
        activeStates_.insert(dockUnit, QStringLiteral("inactive"));
        activeStates_.insert(trayUnit, QStringLiteral("inactive"));
        activeStates_.insert(launcherUnit, QStringLiteral("active"));
        activeStates_.insert(surfacedUnit, QStringLiteral("active"));
        listRequests_.clear();
        callLog_.clear();
        failSubscribe = false;
        loseSnapshot = false;
        failSnapshots = 0;
        listCallCount_ = 0;
        subscribeCallCount_ = 0;
        raceUnit_.clear();
        raceState_.clear();
        lifecycleChurn_ = false;
        failReset_ = false;
        delayReset_ = false;
        pendingReset_ = {};
        conflictOnStart_ = false;
        failRestart_ = false;
        malformedRestartReply_ = false;
    }

    void armHydrationRace(const QString &unitName, const QString &activeState)
    {
        raceUnit_ = unitName;
        raceState_ = activeState;
    }

    void setLifecycleChurn(bool enabled)
    {
        lifecycleChurn_ = enabled;
    }

    void setActiveState(const QString &unitName, const QString &activeState)
    {
        Q_ASSERT(activeStates_.contains(unitName));
        activeStates_.insert(unitName, activeState);
        announceUnitChange(unitName);
    }

    void delayNextReset() { delayReset_ = true; }
    void conflictOnNextStart() { conflictOnStart_ = true; }

    bool finishReset()
    {
        return pendingReset_.type() == QDBusMessage::MethodCallMessage
            && bus_.send(pendingReset_.createReply());
    }

    void setResetFailure(bool enabled)
    {
        failReset_ = enabled;
    }

    void setRestartFailure(bool enabled)
    {
        failRestart_ = enabled;
    }

    void setMalformedRestartReply(bool enabled)
    {
        malformedRestartReply_ = enabled;
    }

    int listCallCount() const
    {
        return listCallCount_;
    }

    int subscribeCallCount() const
    {
        return subscribeCallCount_;
    }

    QList<QStringList> listRequests() const
    {
        return listRequests_;
    }

    QStringList callLog() const
    {
        return callLog_;
    }

    void clearCallLog()
    {
        callLog_.clear();
    }

    bool failSubscribe = false;
    bool loseSnapshot = false;
    int failSnapshots = 0;

public slots:
    void Subscribe()
    {
        ++subscribeCallCount_;
        if (failSubscribe) {
            failSubscribe = false;
            sendErrorReply(QDBusError::Failed, QStringLiteral("Transient subscription failure"));
        }
    }

    SystemdUnitRecordList ListUnitsByNames(const QStringList &unitNames)
    {
        ++listCallCount_;
        listRequests_.append(unitNames);
        if (loseSnapshot) {
            loseSnapshot = false;
            setDelayedReply(true);
            return {};
        }
        if (failSnapshots > 0) {
            --failSnapshots;
            sendErrorReply(QDBusError::Failed, QStringLiteral("Transient snapshot failure"));
            return {};
        }

        auto records = recordsForNames(unitNames);
        if (!raceUnit_.isEmpty()) {
            const auto unitName = raceUnit_;
            const auto activeState = raceState_;
            raceUnit_.clear();
            raceState_.clear();

            activeStates_.insert(unitName, activeState);
            announceUnitChange(unitName);
        }

        if (lifecycleChurn_) {
            for (const auto &unitName : unitNames) {
                const QDBusObjectPath path(unitPathForName(unitName));
                emit UnitNew(unitName, path);
                emit UnitRemoved(unitName, path);
            }
        }

        return records;
    }

    void ResetFailedUnit(const QString &unitName)
    {
        callLog_.append(QStringLiteral("reset:%1").arg(unitName));
        if (failReset_) {
            sendErrorReply(
                QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                QStringLiteral("Injected ResetFailedUnit failure")
            );
            return;
        }

        activeStates_.insert(unitName, QStringLiteral("inactive"));
        announceUnitChange(unitName);
        if (delayReset_) {
            delayReset_ = false;
            pendingReset_ = message();
            setDelayedReply(true);
        }
    }

    QDBusObjectPath StartUnit(const QString &unitName, const QString &mode)
    {
        callLog_.append(QStringLiteral("start:%1:%2").arg(unitName, mode));
        if (conflictOnStart_) {
            conflictOnStart_ = false;
            sendErrorReply(QStringLiteral("org.freedesktop.systemd1.TransactionIsDestructive"),
                           QStringLiteral("An earlier stop is still finishing"));
            return QDBusObjectPath(QStringLiteral("/"));
        }
        setActiveState(unitName, QStringLiteral("active"));
        return QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/2"));
    }

    QDBusObjectPath StopUnit(const QString &unitName, const QString &mode)
    {
        callLog_.append(QStringLiteral("stop:%1:%2").arg(unitName, mode));
        setActiveState(unitName, QStringLiteral("inactive"));
        return QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/3"));
    }

    QDBusObjectPath RestartUnit(const QString &unitName, const QString &mode)
    {
        callLog_.append(
            QStringLiteral("restart:%1:%2").arg(unitName, mode)
        );
        if (failRestart_) {
            sendErrorReply(
                QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                QStringLiteral("Injected RestartUnit failure")
            );
            return QDBusObjectPath(QStringLiteral("/"));
        }

        if (malformedRestartReply_) {
            return QDBusObjectPath(QStringLiteral("/"));
        }

        activeStates_.insert(unitName, QStringLiteral("activating"));
        announceUnitChange(unitName);
        return QDBusObjectPath(
            QStringLiteral("/org/freedesktop/systemd1/job/1")
        );
    }

signals:
    void UnitNew(const QString &unitName, const QDBusObjectPath &unitPath);
    void UnitRemoved(const QString &unitName, const QDBusObjectPath &unitPath);
    void JobRemoved(
        quint32 jobId,
        const QDBusObjectPath &jobPath,
        const QString &unitName,
        const QString &result
    );

private:
    SystemdUnitRecordList recordsForNames(const QStringList &unitNames) const
    {
        SystemdUnitRecordList records;
        for (auto iterator = unitNames.crbegin(); iterator != unitNames.crend(); ++iterator) {
            const auto &unitName = *iterator;
            const auto known = activeStates_.contains(unitName);
            const auto activeState = known
                ? activeStates_.value(unitName)
                : QStringLiteral("inactive");

            records.append({
                .name = unitName,
                .description = known
                    ? QStringLiteral("Test unit %1").arg(unitName)
                    : QString(),
                .loadState = known
                    ? QStringLiteral("loaded")
                    : QStringLiteral("not-found"),
                .activeState = activeState,
                .subState = subStateForActiveState(activeState),
                .following = QString(),
                .unitPath = QDBusObjectPath(unitPathForName(unitName)),
                .jobId = 0,
                .jobType = QString(),
                .jobPath = QDBusObjectPath(QStringLiteral("/")),
            });
        }
        return records;
    }

    void announceUnitChange(const QString &unitName)
    {
        const QDBusObjectPath unitPath(unitPathForName(unitName));

        QVariantMap changed;
        changed.insert(
            QStringLiteral("ActiveState"),
            activeStates_.value(unitName)
        );

        QDBusMessage propertiesChanged = QDBusMessage::createSignal(
            unitPath.path(),
            propertiesInterface,
            QStringLiteral("PropertiesChanged")
        );
        propertiesChanged.setArguments({
            QVariant::fromValue(systemdUnitInterface),
            QVariant::fromValue(changed),
            QVariant::fromValue(QStringList()),
        });
        bus_.send(propertiesChanged);
    }

    QDBusConnection bus_;
    QMap<QString, QString> activeStates_;
    QList<QStringList> listRequests_;
    QStringList callLog_;
    int listCallCount_ = 0;
    int subscribeCallCount_ = 0;
    QString raceUnit_;
    QString raceState_;
    bool lifecycleChurn_ = false;
    bool failReset_ = false;
    bool delayReset_ = false;
    QDBusMessage pendingReset_;
    bool conflictOnStart_ = false;
    bool failRestart_ = false;
    bool malformedRestartReply_ = false;
};

class CoordinatorDbusTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<SystemdUnitRecord>();
        qDBusRegisterMetaType<SystemdUnitRecordList>();

        executable_ = qEnvironmentVariable("HYPRSHELLD_COORDINATOR_EXECUTABLE");
        contractPath_ = qEnvironmentVariable("HYPRSHELLD_COORDINATOR1_XML");
        QVERIFY(!executable_.isEmpty());
        QVERIFY(!contractPath_.isEmpty());
        QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));

        QVERIFY2(
            bus_.registerObject(
                systemdManagerPath,
                &fakeSystemd_,
                QDBusConnection::ExportAllSlots
                    | QDBusConnection::ExportAllSignals
            ),
            qPrintable(bus_.lastError().message())
        );
        QVERIFY2(
            bus_.registerService(systemdBusName),
            qPrintable(bus_.lastError().message())
        );
    }

    void cleanupTestCase()
    {
        stopCoordinator();
        bus_.unregisterService(systemdBusName);
        bus_.unregisterObject(systemdManagerPath);
    }

    void cleanup()
    {
        stopCoordinator();
        testHome_.reset();
        bus_.unregisterService(trayRenderer);
        QDBusConnection::disconnectFromBus(QStringLiteral("tray-renderer-replacement"));
        fakeSystemd_.reset();
        resetSignalCapture();
    }

    void fakeSystemdManagerSurfaceIsUsable()
    {
        QDBusInterface manager(
            systemdBusName,
            systemdManagerPath,
            systemdManagerInterface,
            bus_
        );
        QVERIFY(manager.isValid());

        QDBusPendingReply<> subscribed = manager.asyncCall(
            QStringLiteral("Subscribe")
        );
        QTRY_VERIFY_WITH_TIMEOUT(subscribed.isFinished(), 1000);
        QVERIFY2(!subscribed.isError(), qPrintable(subscribed.error().message()));

        QDBusPendingReply<SystemdUnitRecordList> listed = manager.asyncCall(
            QStringLiteral("ListUnitsByNames"),
            QStringList({
                configdUnit,
                componentdUnit,
                compositordUnit,
                searchdUnit,
                surfacedUnit,
            })
        );
        QTRY_VERIFY_WITH_TIMEOUT(listed.isFinished(), 1000);
        QVERIFY2(!listed.isError(), qPrintable(listed.error().message()));
        QCOMPARE(listed.value().size(), 5);
        QCOMPARE(listed.value().at(0).name, surfacedUnit);
        QCOMPARE(listed.value().at(1).name, searchdUnit);
        QCOMPARE(listed.value().at(2).name, compositordUnit);
        QCOMPARE(listed.value().at(3).name, componentdUnit);
        QCOMPARE(listed.value().at(4).name, configdUnit);
        QCOMPARE(listed.value().at(0).activeState, QStringLiteral("active"));
    }

    void privateBusHasNoInstalledServiceActivation()
    {
        const auto names = bus_.interface()->activatableServiceNames();
        QVERIFY2(names.isValid(), qPrintable(names.error().message()));
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }

    void startupRetriesBothMonitoringCalls()
    {
        fakeSystemd_.failSubscribe = true;
        fakeSystemd_.failSnapshots = 1;
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        QCOMPARE(fakeSystemd_.subscribeCallCount(), 2);
        QVERIFY(fakeSystemd_.listCallCount() >= 2);
    }

    void systemdOwnerChangeRestoresMonitoring()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        const auto pid = process_.processId();
        QVERIFY(bus_.unregisterService(systemdBusName));
        fakeSystemd_.setActiveState(componentdUnit, QStringLiteral("failed"));
        QVERIFY(bus_.registerService(systemdBusName));
        QTRY_COMPARE_WITH_TIMEOUT(fakeSystemd_.subscribeCallCount(), 2, 2000);
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QTRY_COMPARE(proxy.failedUnits(), QStringList{componentdUnit});
        QCOMPARE(process_.processId(), pid);
    }

    void snapshotTimeoutPreservesTheCoordinatorAndRecovers()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        const auto pid = process_.processId();
        fakeSystemd_.loseSnapshot = true;
        fakeSystemd_.setActiveState(componentdUnit, QStringLiteral("failed"));
        QTRY_VERIFY(!fakeSystemd_.loseSnapshot);
        QTRY_COMPARE_WITH_TIMEOUT(proxy.failedUnits(), QStringList{componentdUnit}, 8000);
        QCOMPARE(process_.processId(), pid);
        fakeSystemd_.failSnapshots = 2;
        fakeSystemd_.setActiveState(componentdUnit, QStringLiteral("active"));
        QTRY_VERIFY(proxy.failedUnits().isEmpty());
        QCOMPARE(process_.processId(), pid);
        QVERIFY(fakeSystemd_.callLog().isEmpty());
    }

    void persistentSnapshotErrorsExhaustTheRetryBudget()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        const int calls = fakeSystemd_.listCallCount();
        fakeSystemd_.failSnapshots = 10;
        fakeSystemd_.setActiveState(componentdUnit, QStringLiteral("failed"));
        QTRY_COMPARE(process_.state(), QProcess::NotRunning);
        QCOMPARE(fakeSystemd_.listCallCount() - calls, 3);
        QCOMPARE(process_.exitStatus(), QProcess::NormalExit);
        QVERIFY(process_.exitCode() != 0);
    }

    void hydrationRacePublishesLatestSnapshotAndExactContract()
    {
        fakeSystemd_.armHydrationRace(
            componentdUnit,
            QStringLiteral("failed")
        );
        QVERIFY2(startCoordinator(), qPrintable(processError_));

        OrgHyprshelldCoordinator1Interface proxy(
            coordinatorBusName,
            coordinatorObjectPath,
            bus_
        );
        QVERIFY(proxy.isValid());

        QTRY_COMPARE_WITH_TIMEOUT(
            proxy.failedUnits(),
            QStringList({componentdUnit}),
            2000
        );
        QVERIFY(!proxy.healthy());
        QCOMPARE(
            proxy.failureSummary(),
            QStringLiteral("A HyprShelld component needs attention.")
        );
        QVERIFY(fakeSystemd_.subscribeCallCount() >= 1);
        QVERIFY(fakeSystemd_.listCallCount() >= 2);

        const auto expectedUnits = sorted({
            shellTarget,
            configdUnit,
            componentdUnit,
            compositordUnit,
            searchdUnit,
            colordUnit,
            surfacedUnit,
            barUnit,
            launcherUnit,
            dockUnit,
            trayUnit,
            audioUnit,
        });
        for (auto request : fakeSystemd_.listRequests()) {
            QCOMPARE(sorted(request), expectedUnits);
        }

        QDBusInterface introspection(
            coordinatorBusName,
            coordinatorObjectPath,
            QStringLiteral("org.freedesktop.DBus.Introspectable"),
            bus_
        );
        const QDBusReply<QString> liveXml = introspection.call(
            QStringLiteral("Introspect")
        );
        QVERIFY2(liveXml.isValid(), qPrintable(liveXml.error().message()));

        QString sourceError;
        QString liveError;
        const auto sourceDescription = describeInterfaceFile(
            contractPath_,
            sourceError
        );
        const auto liveDescription = describeInterface(
            liveXml.value(),
            liveError
        );
        QVERIFY2(sourceError.isEmpty(), qPrintable(sourceError));
        QVERIFY2(liveError.isEmpty(), qPrintable(liveError));
        QCOMPARE(liveDescription, sourceDescription);
    }

    void hydratesThroughSamePathUnitLifecycleChurn()
    {
        fakeSystemd_.setLifecycleChurn(true);
        QVERIFY2(startCoordinator(), qPrintable(processError_));

        OrgHyprshelldCoordinator1Interface proxy(
            coordinatorBusName,
            coordinatorObjectPath,
            bus_
        );
        QVERIFY(proxy.isValid());
        QVERIFY(proxy.healthy());
        QCOMPARE(proxy.failedUnits(), QStringList());
        QVERIFY(fakeSystemd_.listCallCount() <= 3);
    }

    void latchesFailuresAndEmitsAtomicPropertyChanges()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        QVERIFY(connectPropertiesSignal());

        OrgHyprshelldCoordinator1Interface proxy(
            coordinatorBusName,
            coordinatorObjectPath,
            bus_
        );
        QVERIFY(proxy.isValid());
        QVERIFY(proxy.healthy());
        QCOMPARE(proxy.failedUnits(), QStringList());
        QCOMPARE(proxy.failureSummary(), QString());

        auto beforeLists = fakeSystemd_.listCallCount();
        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("activating"));
        QTRY_VERIFY_WITH_TIMEOUT(
            fakeSystemd_.listCallCount() > beforeLists,
            1000
        );
        QTest::qWait(30);
        QCOMPARE(changedHistory_.size(), 0);
        QVERIFY(proxy.healthy());

        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 1, 1000);
        assertAtomicChange(
            changedHistory_.at(0),
            false,
            {configdUnit},
            QStringLiteral("A HyprShelld component needs attention.")
        );
        QCOMPARE(invalidatedHistory_.at(0), QStringList());
        QVERIFY(!proxy.healthy());
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));

        beforeLists = fakeSystemd_.listCallCount();
        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("inactive"));
        QTRY_VERIFY_WITH_TIMEOUT(
            fakeSystemd_.listCallCount() > beforeLists,
            1000
        );
        QTest::qWait(30);
        QCOMPARE(changedHistory_.size(), 1);
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));

        fakeSystemd_.setActiveState(surfacedUnit, QStringLiteral("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 2, 1000);
        assertAtomicChange(
            changedHistory_.at(1),
            false,
            {configdUnit, surfacedUnit},
            QStringLiteral("2 HyprShelld components need attention.")
        );

        beforeLists = fakeSystemd_.listCallCount();
        fakeSystemd_.setActiveState(surfacedUnit, QStringLiteral("failed"));
        QTRY_VERIFY_WITH_TIMEOUT(
            fakeSystemd_.listCallCount() > beforeLists,
            1000
        );
        QTest::qWait(30);
        QCOMPARE(changedHistory_.size(), 2);

        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("active"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 3, 1000);
        assertAtomicChange(
            changedHistory_.at(2),
            false,
            {surfacedUnit},
            QStringLiteral("A HyprShelld component needs attention.")
        );

        fakeSystemd_.setActiveState(surfacedUnit, QStringLiteral("active"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 4, 1000);
        assertAtomicChange(changedHistory_.at(3), true, {}, QString());
        QVERIFY(proxy.healthy());
        QCOMPARE(proxy.failedUnits(), QStringList());
        QCOMPARE(proxy.failureSummary(), QString());
    }

    void supervisedFailureIsRestartable_data()
    {
        QTest::addColumn<QString>("unit");
        for (const auto &unit : {configdUnit, componentdUnit, compositordUnit,
                                 searchdUnit, colordUnit, audioUnit, surfacedUnit, barUnit, launcherUnit})
            QTest::newRow(qPrintable(unit)) << unit;
    }

    void supervisedFailureIsRestartable()
    {
        QFETCH(QString, unit);
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        QVERIFY(connectPropertiesSignal());

        OrgHyprshelldCoordinator1Interface proxy(
            coordinatorBusName,
            coordinatorObjectPath,
            bus_
        );
        QVERIFY(proxy.isValid());

        fakeSystemd_.setActiveState(unit, QStringLiteral("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 1, 1000);
        QCOMPARE(proxy.failedUnits(), QStringList({unit}));
        fakeSystemd_.clearCallLog();

        auto restarted = proxy.RestartComponent(unit);
        QTRY_VERIFY_WITH_TIMEOUT(restarted.isFinished(), 2000);
        QVERIFY2(!restarted.isError(), qPrintable(restarted.error().message()));
        QCOMPARE(
            fakeSystemd_.callLog(),
            QStringList({
                QStringLiteral("reset:%1").arg(unit),
                QStringLiteral("restart:%1:fail").arg(unit),
            })
        );
        QCOMPARE(proxy.failedUnits(), QStringList({unit}));

        for (const auto &state : {QStringLiteral("inactive"),
                                  QStringLiteral("activating"),
                                  QStringLiteral("deactivating")}) {
            const auto beforeLists = fakeSystemd_.listCallCount();
            fakeSystemd_.setActiveState(unit, state);
            QTRY_VERIFY_WITH_TIMEOUT(fakeSystemd_.listCallCount() > beforeLists, 1000);
            QTest::qWait(30);
            QCOMPARE(proxy.failedUnits(), QStringList({unit}));
            QVERIFY(!proxy.healthy());
            QCOMPARE(changedHistory_.size(), 1);
        }

        fakeSystemd_.setActiveState(unit, QStringLiteral("active"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 2, 1000);
        QVERIFY(proxy.healthy());
        QVERIFY(proxy.failedUnits().isEmpty());
    }

    void controlsOnlyOwnedComponentsAndPublishesTheirActualStates_data()
    {
        QTest::addColumn<QString>("controlledUnit");
        QTest::addColumn<QString>("siblingUnit");
        QTest::newRow("bar") << barUnit << launcherUnit;
        QTest::newRow("launcher") << launcherUnit << searchdUnit;
        QTest::newRow("overlays") << surfacedUnit << launcherUnit;
        QTest::newRow("audio backend") << audioUnit << surfacedUnit;
        QTest::newRow("search backend") << searchdUnit << launcherUnit;
    }

    void controlsOnlyOwnedComponentsAndPublishesTheirActualStates()
    {
        QFETCH(QString, controlledUnit);
        QFETCH(QString, siblingUnit);
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        QVERIFY(connectPropertiesSignal());
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QVERIFY(proxy.isValid());
        QCOMPARE(proxy.componentStates().size(), 11);
        QCOMPARE(proxy.componentStates().value(audioUnit).toString(), QStringLiteral("active"));
        QVERIFY(!proxy.componentStates().contains(QStringLiteral("hyprshelld-lock.service")));

        auto unknown = proxy.ControlComponent(QStringLiteral("hyprshelld-lock.service"), QStringLiteral("stop"));
        QTRY_VERIFY(unknown.isFinished());
        QCOMPARE(unknown.error().name(), unknownComponentError);
        auto invalid = proxy.ControlComponent(controlledUnit, QStringLiteral("enable"));
        QTRY_VERIFY(invalid.isFinished());
        QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Coordinator1.Error.InvalidAction"));
        QVERIFY(fakeSystemd_.callLog().isEmpty());

        for (const auto &action : {QStringLiteral("start"), QStringLiteral("stop"), QStringLiteral("restart")}) {
            fakeSystemd_.clearCallLog();
            lastComponentStates_.clear();
            if (action == QStringLiteral("start")) {
                fakeSystemd_.setActiveState(controlledUnit, QStringLiteral("inactive"));
                QTRY_COMPARE(proxy.componentStates().value(controlledUnit).toString(), QStringLiteral("inactive"));
            }
            auto reply = proxy.ControlComponent(controlledUnit, action);
            QTRY_VERIFY(reply.isFinished());
            QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
            QCOMPARE(fakeSystemd_.callLog(), QStringList{action + ":" + controlledUnit + ":fail"});
            const auto expected = action == "stop" ? QStringLiteral("inactive")
                : action == "restart" ? QStringLiteral("activating") : QStringLiteral("active");
            QTRY_COMPARE(lastComponentStates_.value(controlledUnit).toString(), expected);
            QCOMPARE(proxy.componentStates().value(controlledUnit).toString(), expected);
            QCOMPARE(proxy.componentStates().value(siblingUnit).toString(), QStringLiteral("active"));
        }
        fakeSystemd_.setRestartFailure(true);
        auto failed = proxy.ControlComponent(controlledUnit, QStringLiteral("restart"));
        QTRY_VERIFY(failed.isFinished());
        QCOMPARE(failed.error().name(), QStringLiteral("org.hyprshelld.Coordinator1.Error.ControlFailed"));

        fakeSystemd_.clearCallLog();
        fakeSystemd_.setActiveState(controlledUnit, QStringLiteral("failed"));
        QTRY_VERIFY(proxy.failedUnits().contains(controlledUnit));
        auto recover = proxy.ControlComponent(controlledUnit, QStringLiteral("start"));
        QTRY_VERIFY(recover.isFinished());
        QVERIFY2(!recover.isError(), qPrintable(recover.error().message()));
        QCOMPARE(fakeSystemd_.callLog(), QStringList({QStringLiteral("reset:") + controlledUnit,
                                                     QStringLiteral("start:") + controlledUnit + ":fail"}));
        QTRY_VERIFY(proxy.failedUnits().isEmpty());
    }

    void losingCoordinatorNameIsFatalEvenWithAConnectedBus()
    {
        const auto id = QStringLiteral("coordinator-name-test");
        auto other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, id);
        HyprShelld::SystemdUserManager manager(other);
        HyprShelld::CoordinatorService service(&manager, other);
        QSignalSpy ready(&service, &HyprShelld::CoordinatorService::initialized);
        QSignalSpy fatal(&service, &HyprShelld::CoordinatorService::fatalError);
        QString error;
        QVERIFY2(service.start(error), qPrintable(error));
        QTRY_COMPARE(ready.size(), 1);
        QVERIFY(other.registerService(coordinatorBusName));
        QVERIFY(other.unregisterService(coordinatorBusName));
        QTRY_COMPARE_WITH_TIMEOUT(fatal.size(), 1, 1500);
        QVERIFY(other.isConnected());
        QDBusConnection::disconnectFromBus(id);
    }

    void coordinatorExitsOnSessionBusLoss()
    {
        QProcess broker;
        const auto config = QFINDTESTDATA("no_activation_session.conf");
        QVERIFY(!config.isEmpty());
        broker.start(QStringLiteral("dbus-daemon"), {
            QStringLiteral("--config-file=") + config, QStringLiteral("--nofork"),
            QStringLiteral("--nopidfile"), QStringLiteral("--print-address=1")});
        QVERIFY(broker.waitForReadyRead(3000));
        const auto address = QString::fromUtf8(broker.readLine()).trimmed();
        QVERIFY(!address.isEmpty());
        const auto id = QStringLiteral("coordinator-disconnect-test");
        auto isolated = QDBusConnection::connectToBus(address, id);
        QVERIFY(isolated.registerObject(systemdManagerPath, &fakeSystemd_,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(isolated.registerService(systemdBusName));
        QVERIFY2(startCoordinator(address, isolated), qPrintable(processError_));
        broker.terminate();
        QVERIFY(broker.waitForFinished(3000));
        QDBusConnection::disconnectFromBus(id);
        QTRY_COMPARE_WITH_TIMEOUT(process_.state(), QProcess::NotRunning, 2500);
        QCOMPARE(process_.exitStatus(), QProcess::NormalExit);
        QVERIFY(process_.exitCode() != 0);
    }

    void coordinatorRecoveryStartsNewlyRequestedTray()
    {
        fakeSystemd_.setActiveState(shellTarget, QStringLiteral("active"));
        QVERIFY(bus_.registerService(trayRenderer));
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QTRY_COMPARE_WITH_TIMEOUT(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("active"), 1500);
    }

    void coordinatorRecoveryPreservesManualTrayStopUntilDemandChanges_data()
    {
        QTest::addColumn<bool>("direct");
        QTest::newRow("desktop-services") << false;
        QTest::newRow("systemd") << true;
    }

    void coordinatorRecoveryPreservesManualTrayStopUntilDemandChanges()
    {
        QFETCH(bool, direct);
        QVERIFY(bus_.registerService(trayRenderer));
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        {
            OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
            QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("active"));
            if (direct) {
                fakeSystemd_.setActiveState(trayUnit, QStringLiteral("inactive"));
            } else {
                auto reply = proxy.ControlComponent(trayUnit, QStringLiteral("stop"));
                QTRY_VERIFY(reply.isFinished());
                QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
            }
            QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
        }
        stopCoordinator();
        fakeSystemd_.setActiveState(shellTarget, QStringLiteral("active"));
        fakeSystemd_.clearCallLog();
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QTest::qWait(250);
        QVERIFY(fakeSystemd_.callLog().isEmpty());
        QVERIFY(!proxy.componentStates().contains(shellTarget));
        QVERIFY(bus_.unregisterService(trayRenderer));
        QVERIFY(bus_.registerService(trayRenderer));
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("active"));
    }

    void trayIsDemandDrivenAndCannotBeStartedWithoutARenderer()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QCOMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
        const auto disabled = QStringLiteral("org.hyprshelld.Coordinator1.Error.ComponentDisabled");
        for (const auto &action : {QStringLiteral("start"), QStringLiteral("restart")}) {
            auto reply = proxy.ControlComponent(trayUnit, action);
            QTRY_VERIFY(reply.isFinished());
            QCOMPARE(reply.error().name(), disabled);
        }
        auto restart = proxy.RestartComponent(trayUnit);
        QTRY_VERIFY(restart.isFinished());
        QCOMPARE(restart.error().name(), disabled);
        QVERIFY(fakeSystemd_.callLog().isEmpty());

        QVERIFY(bus_.registerService(trayRenderer));
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("active"));
        QCOMPARE(fakeSystemd_.callLog(), QStringList{QStringLiteral("start:hyprshelld-trayd.service:fail")});
        fakeSystemd_.setActiveState(trayUnit, QStringLiteral("failed"));
        QTRY_COMPARE(proxy.failedUnits(), QStringList{trayUnit});
        auto recover = proxy.RestartComponent(trayUnit);
        QTRY_VERIFY(recover.isFinished());
        QVERIFY2(!recover.isError(), qPrintable(recover.error().message()));
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("activating"));
        QVERIFY(bus_.unregisterService(trayRenderer));
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
        QVERIFY(proxy.healthy());
        QCOMPARE(proxy.componentStates().value(barUnit).toString(), QStringLiteral("active"));
        QCOMPARE(fakeSystemd_.callLog(), QStringList({
            QStringLiteral("start:hyprshelld-trayd.service:fail"),
            QStringLiteral("reset:hyprshelld-trayd.service"),
            QStringLiteral("restart:hyprshelld-trayd.service:fail"),
            QStringLiteral("stop:hyprshelld-trayd.service:fail")
        }));
    }

    void trayDiscoversInitialRendererAndSurvivesAtomicReplacement()
    {
        using Bus = QDBusConnectionInterface;
        const auto initial = bus_.interface()->registerService(
            trayRenderer, Bus::DontQueueService, Bus::AllowReplacement);
        QCOMPARE(initial.value(), Bus::ServiceRegistered);
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("active"));

        auto other = QDBusConnection::connectToBus(
            QDBusConnection::SessionBus, QStringLiteral("tray-renderer-replacement"));
        QVERIFY(other.isConnected());
        const auto handoff = other.interface()->registerService(trayRenderer, Bus::ReplaceExistingService);
        QCOMPARE(handoff.value(), Bus::ServiceRegistered);
        QCOMPARE(bus_.interface()->serviceOwner(trayRenderer).value(), other.baseService());
        bus_.unregisterService(trayRenderer);
        QVERIFY(other.unregisterService(trayRenderer));
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
        QCOMPARE(fakeSystemd_.callLog(), QStringList({
            QStringLiteral("start:hyprshelld-trayd.service:fail"),
            QStringLiteral("stop:hyprshelld-trayd.service:fail")
        }));
    }

    void trayReconcilesAnOrphanAndCancelsPendingActivation()
    {
        fakeSystemd_.setActiveState(trayUnit, QStringLiteral("active"));
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        OrgHyprshelldCoordinator1Interface proxy(coordinatorBusName, coordinatorObjectPath, bus_);
        QTRY_COMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
        QCOMPARE(fakeSystemd_.callLog(), QStringList{QStringLiteral("stop:hyprshelld-trayd.service:fail")});
        fakeSystemd_.clearCallLog();
        fakeSystemd_.setActiveState(trayUnit, QStringLiteral("failed"));
        QTRY_COMPARE(proxy.failedUnits(), QStringList{trayUnit});

        fakeSystemd_.delayNextReset();
        QVERIFY(bus_.registerService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog(), QStringList{QStringLiteral("reset:hyprshelld-trayd.service")});
        QVERIFY(bus_.unregisterService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog().size(), 2);
        QVERIFY(fakeSystemd_.finishReset());
        // A subsequent job on the same connection fences the delayed reply.
        auto denied = proxy.ControlComponent(trayUnit, QStringLiteral("start"));
        QTRY_VERIFY(denied.isFinished());
        QCOMPARE(denied.error().name(), QStringLiteral("org.hyprshelld.Coordinator1.Error.ComponentDisabled"));
        QCOMPARE(fakeSystemd_.callLog().last(), QStringLiteral("stop:hyprshelld-trayd.service:fail"));
        QCOMPARE(proxy.componentStates().value(trayUnit).toString(), QStringLiteral("inactive"));
    }

    void trayDoesNotRetryAConflictingStartAfterRelease()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        fakeSystemd_.conflictOnNextStart();
        QVERIFY(bus_.registerService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog().size(), 1);
        QVERIFY(bus_.unregisterService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog().size(), 2);
        QTest::qWait(350);
        QCOMPARE(fakeSystemd_.callLog(), QStringList({
            QStringLiteral("start:hyprshelld-trayd.service:fail"),
            QStringLiteral("stop:hyprshelld-trayd.service:fail")
        }));

        fakeSystemd_.conflictOnNextStart();
        fakeSystemd_.clearCallLog();
        QVERIFY(bus_.registerService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog(), QStringList({
            QStringLiteral("start:hyprshelld-trayd.service:fail"),
            QStringLiteral("start:hyprshelld-trayd.service:fail")
        }));
        QVERIFY(bus_.unregisterService(trayRenderer));
        QTRY_COMPARE(fakeSystemd_.callLog().size(), 3);
    }

    void boundsRestartRequestsAndMapsSystemdErrors()
    {
        QVERIFY2(startCoordinator(), qPrintable(processError_));
        QVERIFY(connectPropertiesSignal());

        OrgHyprshelldCoordinator1Interface proxy(
            coordinatorBusName,
            coordinatorObjectPath,
            bus_
        );
        QVERIFY(proxy.isValid());

        auto unknown = proxy.RestartComponent(
            QStringLiteral("unrelated.service")
        );
        QTRY_VERIFY_WITH_TIMEOUT(unknown.isFinished(), 1000);
        QVERIFY(unknown.isError());
        QCOMPARE(unknown.error().name(), unknownComponentError);
        QCOMPARE(fakeSystemd_.callLog(), QStringList());

        auto healthy = proxy.RestartComponent(configdUnit);
        QTRY_VERIFY_WITH_TIMEOUT(healthy.isFinished(), 1000);
        QVERIFY(healthy.isError());
        QCOMPARE(healthy.error().name(), componentNotFailedError);
        QCOMPARE(fakeSystemd_.callLog(), QStringList());

        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 1, 1000);
        fakeSystemd_.clearCallLog();

        auto restarted = proxy.RestartComponent(configdUnit);
        QTRY_VERIFY_WITH_TIMEOUT(restarted.isFinished(), 2000);
        QVERIFY2(!restarted.isError(), qPrintable(restarted.error().message()));
        QCOMPARE(
            fakeSystemd_.callLog(),
            QStringList({
                QStringLiteral("reset:%1").arg(configdUnit),
                QStringLiteral("restart:%1:fail").arg(configdUnit),
            })
        );
        QTest::qWait(50);
        QCOMPARE(changedHistory_.size(), 1);
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));

        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("active"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 2, 1000);
        QVERIFY(proxy.healthy());

        fakeSystemd_.setActiveState(configdUnit, QStringLiteral("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(changedHistory_.size(), 3, 1000);
        fakeSystemd_.clearCallLog();
        fakeSystemd_.setResetFailure(true);

        auto resetFailed = proxy.RestartComponent(configdUnit);
        QTRY_VERIFY_WITH_TIMEOUT(resetFailed.isFinished(), 2000);
        QVERIFY(resetFailed.isError());
        QCOMPARE(resetFailed.error().name(), restartFailedError);
        QCOMPARE(
            fakeSystemd_.callLog(),
            QStringList({QStringLiteral("reset:%1").arg(configdUnit)})
        );
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));

        fakeSystemd_.clearCallLog();
        fakeSystemd_.setResetFailure(false);
        fakeSystemd_.setRestartFailure(true);

        auto restartFailed = proxy.RestartComponent(configdUnit);
        QTRY_VERIFY_WITH_TIMEOUT(restartFailed.isFinished(), 2000);
        QVERIFY(restartFailed.isError());
        QCOMPARE(restartFailed.error().name(), restartFailedError);
        QCOMPARE(
            fakeSystemd_.callLog(),
            QStringList({
                QStringLiteral("reset:%1").arg(configdUnit),
                QStringLiteral("restart:%1:fail").arg(configdUnit),
            })
        );
        QTest::qWait(50);
        QCOMPARE(changedHistory_.size(), 3);
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));

        fakeSystemd_.clearCallLog();
        fakeSystemd_.setRestartFailure(false);
        fakeSystemd_.setMalformedRestartReply(true);

        auto malformedRestart = proxy.RestartComponent(configdUnit);
        QTRY_VERIFY_WITH_TIMEOUT(malformedRestart.isFinished(), 2000);
        QVERIFY(malformedRestart.isError());
        QCOMPARE(malformedRestart.error().name(), restartFailedError);
        QCOMPARE(
            fakeSystemd_.callLog(),
            QStringList({
                QStringLiteral("reset:%1").arg(configdUnit),
                QStringLiteral("restart:%1:fail").arg(configdUnit),
            })
        );
        QCOMPARE(proxy.failedUnits(), QStringList({configdUnit}));
    }

    void propertiesChanged(
        const QString &changedInterface,
        const QVariantMap &changed,
        const QStringList &invalidated
    )
    {
        if (changedInterface != coordinatorInterface) {
            return;
        }

        if (changed.contains(QStringLiteral("ComponentStates")))
            lastComponentStates_ = qdbus_cast<QVariantMap>(changed.value(QStringLiteral("ComponentStates")));
        if (!changed.contains(QStringLiteral("Healthy"))) return;
        auto health = changed;
        health.remove(QStringLiteral("ComponentStates"));
        changedHistory_.append(health);
        invalidatedHistory_.append(invalidated);
    }

private:
    QVariantMap lastComponentStates_;
    void assertAtomicChange(
        const QVariantMap &changed,
        bool healthy,
        const QStringList &failedUnits,
        const QString &summary
    )
    {
        QCOMPARE(
            sorted(changed.keys()),
            sorted({
                QStringLiteral("FailedUnits"),
                QStringLiteral("FailureSummary"),
                QStringLiteral("Healthy"),
            })
        );
        QCOMPARE(changed.value(QStringLiteral("Healthy")).toBool(), healthy);
        QCOMPARE(
            changed.value(QStringLiteral("FailedUnits")).toStringList(),
            failedUnits
        );
        QCOMPARE(
            changed.value(QStringLiteral("FailureSummary")).toString(),
            summary
        );
    }

    bool startCoordinator() { return startCoordinator({}, bus_); }

    bool startCoordinator(const QString &address, const QDBusConnection &bus)
    {
        stopCoordinator();
        resetSignalCapture();
        processError_.clear();

        if (!testHome_) {
            testHome_ = std::make_unique<QTemporaryDir>(
                QDir::tempPath() + QStringLiteral("/hyprshelld-coordinator-test-XXXXXX")
            );
        }
        if (!testHome_->isValid()) {
            processError_ = QStringLiteral("Cannot create isolated coordinator state");
            return false;
        }
        auto environment = QProcessEnvironment::systemEnvironment();
        const QMap<QString, QString> directories{
            {QStringLiteral("HOME"), QStringLiteral("home")},
            {QStringLiteral("XDG_CONFIG_HOME"), QStringLiteral("config")},
            {QStringLiteral("XDG_STATE_HOME"), QStringLiteral("state")},
            {QStringLiteral("XDG_DATA_HOME"), QStringLiteral("data")},
            {QStringLiteral("XDG_CACHE_HOME"), QStringLiteral("cache")},
            {QStringLiteral("XDG_RUNTIME_DIR"), QStringLiteral("runtime")},
            {QStringLiteral("XDG_CONFIG_DIRS"), QStringLiteral("system-config")},
            {QStringLiteral("XDG_DATA_DIRS"), QStringLiteral("system-data")},
        };
        for (auto iterator = directories.cbegin(); iterator != directories.cend();
             ++iterator) {
            const auto path = testHome_->filePath(iterator.value());
            if (!QDir().mkpath(path) || !QFile::setPermissions(
                    path,
                    QFileDevice::ReadOwner | QFileDevice::WriteOwner
                        | QFileDevice::ExeOwner
                )) {
                processError_ = QStringLiteral("Cannot protect isolated coordinator state");
                return false;
            }
            environment.insert(iterator.key(), path);
        }
        if (!address.isEmpty()) environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), address);
        process_.setProcessEnvironment(environment);
        process_.setProgram(executable_);
        process_.setProcessChannelMode(QProcess::MergedChannels);
        process_.start();
        if (!process_.waitForStarted(3000)) {
            processError_ = process_.errorString();
            return false;
        }

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            if (process_.state() == QProcess::NotRunning) {
                processError_ = QString::fromUtf8(process_.readAll());
                return false;
            }

            const auto registered = bus.interface()->isServiceRegistered(
                coordinatorBusName
            );
            if (registered.isValid() && registered.value()) {
                return true;
            }
            QTest::qWait(10);
        }

        processError_ = QStringLiteral(
            "Timed out waiting for Coordinator1 service. Output: %1"
        ).arg(QString::fromUtf8(process_.readAll()));
        return false;
    }

    void stopCoordinator()
    {
        bus_.disconnect(
            coordinatorBusName,
            coordinatorObjectPath,
            propertiesInterface,
            QStringLiteral("PropertiesChanged"),
            this,
            SLOT(propertiesChanged(QString,QVariantMap,QStringList))
        );

        if (process_.state() != QProcess::NotRunning) {
            process_.terminate();
            if (!process_.waitForFinished(3000)) {
                process_.kill();
                process_.waitForFinished(3000);
            }
        }

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 1000) {
            const auto registered = bus_.interface()->isServiceRegistered(
                coordinatorBusName
            );
            if (!registered.isValid() || !registered.value()) {
                break;
            }
            QTest::qWait(10);
        }
    }

    bool connectPropertiesSignal()
    {
        return bus_.connect(
            coordinatorBusName,
            coordinatorObjectPath,
            propertiesInterface,
            QStringLiteral("PropertiesChanged"),
            this,
            SLOT(propertiesChanged(QString,QVariantMap,QStringList))
        );
    }

    void resetSignalCapture()
    {
        changedHistory_.clear();
        invalidatedHistory_.clear();
    }

    QString executable_;
    QString contractPath_;
    QString processError_;
    std::unique_ptr<QTemporaryDir> testHome_;
    QProcess process_;
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    FakeSystemdManager fakeSystemd_{bus_};
    QList<QVariantMap> changedHistory_;
    QList<QStringList> invalidatedHistory_;
};

QTEST_GUILESS_MAIN(CoordinatorDbusTest)

#include "coordinator_dbus_test.moc"
