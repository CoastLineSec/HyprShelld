#include "lock_login/lock_request.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QSignalSpy>
#include <QtTest>

namespace {
const auto managerPath = QStringLiteral("/org/freedesktop/systemd1");
const auto unitPath = QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2dlock_2eservice");
const auto busName = QStringLiteral("org.freedesktop.systemd1");

class FakeUnit final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Unit")
    Q_PROPERTY(QString Id MEMBER id)
    Q_PROPERTY(QString LoadState MEMBER loadState)
    Q_PROPERTY(QString ActiveState MEMBER activeState)
public:
    QString id = QStringLiteral("hyprshelld-lock.service");
    QString loadState = QStringLiteral("loaded");
    QString activeState = QStringLiteral("inactive");
};

class FakeManager final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Manager")
public:
    int starts = 0;
    int loads = 0;
    QString requestedUnit;
    QString requestedMode;
    bool reject = false;
    bool hold = false;
    QDBusMessage held;

public slots:
    QDBusObjectPath LoadUnit(const QString &unit)
    {
        ++loads;
        if (unit != QStringLiteral("hyprshelld-lock.service")) {
            sendErrorReply(QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"), QStringLiteral("Unexpected unit"));
            return QDBusObjectPath(QStringLiteral("/"));
        }
        return QDBusObjectPath(unitPath);
    }
    QDBusObjectPath StartUnit(const QString &unit, const QString &mode)
    {
        ++starts;
        requestedUnit = unit;
        requestedMode = mode;
        if (reject) {
            sendErrorReply(QStringLiteral("org.freedesktop.systemd1.UnitMasked"), QStringLiteral("PRIVATE SENTINEL"));
            return QDBusObjectPath(QStringLiteral("/"));
        }
        if (hold) {
            setDelayedReply(true);
            held = message();
            return QDBusObjectPath(QStringLiteral("/"));
        }
        return QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/42"));
    }
};
}

class LockRequestTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(server_.isConnected());
        QVERIFY(server_.registerService(busName));
        QVERIFY(server_.registerObject(managerPath, &manager_, QDBusConnection::ExportAllSlots));
        QVERIFY(server_.registerObject(unitPath, &unit_, QDBusConnection::ExportAllProperties));
    }
    void init()
    {
        manager_.starts = manager_.loads = 0;
        manager_.reject = manager_.hold = false;
        manager_.held = {};
        unit_.id = QStringLiteral("hyprshelld-lock.service");
        unit_.loadState = QStringLiteral("loaded");
        unit_.activeState = QStringLiteral("inactive");
    }
    void passiveConstruction()
    {
        HyprShelld::LockRequest request(client_);
        QTest::qWait(30);
        QCOMPARE(manager_.starts, 0);
        QCOMPARE(manager_.loads, 0);
        QCOMPARE(request.runtimeStatus(), QStringLiteral("unavailable"));
    }
    void inspectNeverStarts()
    {
        HyprShelld::LockRequest request(client_);
        request.refresh();
        QTRY_COMPARE(request.runtimeStatus(), QStringLiteral("idle"));
        QCOMPARE(manager_.starts, 0);
        QVERIFY(request.statusText().contains(QStringLiteral("Another lock screen")));
    }
    void fixedRequestAndCoalescing()
    {
        HyprShelld::LockRequest request(client_);
        QSignalSpy completed(&request, &HyprShelld::LockRequest::requestFinished);
        manager_.hold = true;
        request.requestLock();
        request.requestLock();
        request.requestLock();
        QTRY_COMPARE(manager_.starts, 1);
        QCOMPARE(manager_.requestedUnit, QStringLiteral("hyprshelld-lock.service"));
        QCOMPARE(manager_.requestedMode, QStringLiteral("fail"));
        QVERIFY(request.requestPending());
        unit_.activeState = QStringLiteral("active");
        QVERIFY(server_.send(manager_.held.createReply({QVariant::fromValue(
            QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/42")))})));
        QTRY_COMPARE(completed.size(), 1);
        QVERIFY(completed[0][0].toBool());
        QTRY_COMPARE(request.runtimeStatus(), QStringLiteral("running"));
        QVERIFY(request.statusText().contains(QStringLiteral("does not confirm")));
    }
    void states_data()
    {
        QTest::addColumn<QString>("state");
        QTest::addColumn<QString>("expected");
        QTest::newRow("active") << QStringLiteral("active") << QStringLiteral("running");
        QTest::newRow("starting") << QStringLiteral("activating") << QStringLiteral("starting");
        QTest::newRow("failed") << QStringLiteral("failed") << QStringLiteral("failed");
        QTest::newRow("inactive") << QStringLiteral("inactive") << QStringLiteral("idle");
        QTest::newRow("stopping") << QStringLiteral("deactivating") << QStringLiteral("unavailable");
        QTest::newRow("unknown") << QStringLiteral("nonsense") << QStringLiteral("unavailable");
    }
    void states()
    {
        QFETCH(QString, state);
        QFETCH(QString, expected);
        HyprShelld::LockRequest request(client_);
        unit_.activeState = state;
        QSignalSpy changes(&request, &HyprShelld::LockRequest::changed);
        request.refresh();
        QTRY_VERIFY(!changes.isEmpty());
        QCOMPARE(request.runtimeStatus(), expected);
        QVERIFY(request.runtimeStatus() != QStringLiteral("locked"));
        QVERIFY(request.runtimeStatus() != QStringLiteral("unlocked"));
    }
    void malformedUnitUnavailable()
    {
        HyprShelld::LockRequest request(client_);
        unit_.id = QStringLiteral("foreign.service");
        QSignalSpy changes(&request, &HyprShelld::LockRequest::changed);
        request.refresh();
        QTRY_VERIFY(!changes.isEmpty());
        QCOMPARE(request.runtimeStatus(), QStringLiteral("unavailable"));
    }
    void missingUnitUnavailable()
    {
        HyprShelld::LockRequest request(client_);
        unit_.loadState = QStringLiteral("not-found");
        QSignalSpy changes(&request, &HyprShelld::LockRequest::changed);
        request.refresh();
        QTRY_VERIFY(!changes.isEmpty());
        QCOMPARE(request.runtimeStatus(), QStringLiteral("unavailable"));
    }
    void rejectedRequestIsSafeAndRetryable()
    {
        HyprShelld::LockRequest request(client_);
        QSignalSpy completed(&request, &HyprShelld::LockRequest::requestFinished);
        manager_.reject = true;
        request.requestLock();
        QTRY_COMPARE(completed.size(), 1);
        QVERIFY(!completed[0][0].toBool());
        QVERIFY(!request.errorText().isEmpty());
        QVERIFY(!request.errorText().contains(QStringLiteral("PRIVATE")));
        manager_.reject = false;
        request.requestLock();
        QTRY_COMPARE(completed.size(), 2);
        QVERIFY(completed[1][0].toBool());
        QVERIFY(request.errorText().isEmpty());
        QCOMPARE(manager_.starts, 2);
    }
    void timeoutNeverRetries()
    {
        HyprShelld::LockRequest request(client_);
        QSignalSpy completed(&request, &HyprShelld::LockRequest::requestFinished);
        manager_.hold = true;
        request.requestLock();
        QTRY_COMPARE_WITH_TIMEOUT(completed.size(), 1, 2500);
        QVERIFY(!completed[0][0].toBool());
        QCOMPARE(manager_.starts, 1);
        QVERIFY(!request.requestPending());
    }
    void cleanupTestCase()
    {
        server_.unregisterObject(unitPath);
        server_.unregisterObject(managerPath);
        server_.unregisterService(busName);
    }
private:
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("lock-test-server"));
    QDBusConnection client_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("lock-test-client"));
    FakeManager manager_;
    FakeUnit unit_;
};

QTEST_GUILESS_MAIN(LockRequestTest)
#include "lock_request_test.moc"
