#include "power/battery_warnings.h"

#include <QDBusVirtualObject>
#include <QTemporaryDir>
#include "shared_runtime_fixture.h"
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString upower = QStringLiteral("org.freedesktop.UPower");
const QString batteryPath = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString device = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString shellService = QStringLiteral("org.hyprshelld.Notifications1");
const QString manager = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString notifications = QStringLiteral("org.freedesktop.Notifications");
const QString notificationPath = QStringLiteral("/org/freedesktop/Notifications");

class Battery final : public QDBusVirtualObject {
public:
    QVariantMap values;
    int reads = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        if (call.interface() != properties || call.member() != "GetAll" || call.arguments() != QVariantList{device})
            return false;
        ++reads;
        return bus.send(call.createReply(QVariant::fromValue(values)));
    }
    bool change(const QDBusConnection &bus, const QVariantMap &changed)
    {
        values.insert(changed);
        auto update = QDBusMessage::createSignal(batteryPath, properties, "PropertiesChanged");
        update << device << changed << QStringList{};
        return bus.send(update);
    }
};

class Provider final : public QDBusVirtualObject {
public:
    QList<QDBusMessage> calls;
    QList<uint> closed;
    bool expired = false;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        if (call.interface() == notifications && call.member() == "CloseNotification") {
            closed.append(call.arguments().first().toUInt());
            return bus.send(expired ? call.createErrorReply(QDBusError::InvalidArgs, "Expired")
                                    : call.createReply());
        }
        if (call.interface() != notifications || call.member() != "Notify")
            return false;
        calls.append(call);
        return true;
    }
};
}

class Starter final : public QDBusVirtualObject {
public:
    QList<QVariantList> starts;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        if (call.member() != "StartUnit" || call.interface() != "org.freedesktop.systemd1.Manager")
            return false;
        starts.append(call.arguments());
        return bus.send(call.createErrorReply(QDBusError::AccessDenied, "Not ready"));
    }
};

class BatteryWarningsTest final : public QObject {
    Q_OBJECT
private slots:
    void sharedRuntimePrivacy_data() { sharedRuntimePrivacyData(); }

    void sharedRuntimePrivacy()
    {
        checkSharedRuntimePrivacy([&](const QTemporaryDir &runtime) {
            const auto file = BatteryWarnings::runtimeFile(client);
            QCOMPARE(QFileInfo(file).absolutePath(), runtime.filePath("hyprshelld"));
            supply.values["WarningLevel"] = 4u;
            BatteryWarnings warnings(client, client, file);
            warnings.setEnabled(true);
            QTRY_COMPARE(first.calls.size(), 1);
            QVERIFY(firstBus.send(first.calls.first().createReply(0u)));
            QTRY_VERIFY(QFileInfo::exists(file));
        });
    }

    void initTestCase()
    {
        QVERIFY(dir.isValid());
        QVERIFY(deviceBus.registerVirtualObject(batteryPath, &supply));
        QVERIFY(firstBus.registerVirtualObject(notificationPath, &first));
        QVERIFY(secondBus.registerVirtualObject(notificationPath, &second));
        QVERIFY(deviceBus.registerService(upower));
        QVERIFY(deviceBus.registerVirtualObject(managerPath, &starter));
        QVERIFY(deviceBus.registerService(manager));
    }
    void init()
    {
        supply.values = {{"Type", 2u}, {"IsPresent", true}, {"State", 2u}, {"WarningLevel", 3u}};
        supply.reads = 0;
        starter.starts.clear();
        first.closed.clear();
        second.closed.clear();
        second.expired = false;
        first.calls.clear();
        second.calls.clear();
        QVERIFY(firstBus.registerService(notifications));
    }
    void cleanup()
    {
        firstBus.unregisterService(notifications);
        secondBus.unregisterService(notifications);
        secondBus.unregisterService(shellService);
    }

    void privateDelivery_data()
    {
        QTest::addColumn<bool>("alsoPublic");
        QTest::addColumn<bool>("expired");
        QTest::newRow("private") << false << false;
        QTest::newRow("private-and-public") << true << false;
        QTest::newRow("expired-low") << true << true;
    }

    void privateDelivery()
    {
        QFETCH(bool, alsoPublic);
        QFETCH(bool, expired);
        if (!alsoPublic)
            QVERIFY(firstBus.unregisterService(notifications));
        QVERIFY(secondBus.registerService(shellService));
        const auto file = dir.filePath(QTest::currentDataTag());
        BatteryWarnings warnings(client, client, file, [](const QString &) { return true; });
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(second.calls.size(), 1, 1000);
        QCOMPARE(second.calls.first().arguments().last(), 15000);
        QVERIFY(secondBus.send(second.calls.first().createReply(7u)));
        QTRY_VERIFY(QFileInfo::exists(file));
        second.expired = expired;
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 4u}}));
        QTRY_COMPARE(second.calls.size(), 2);
        QCOMPARE(second.calls.last().arguments().at(1), 0u);
        QCOMPARE(second.calls.last().arguments().last(), 0);
        QVERIFY(secondBus.send(second.calls.last().createReply(9u)));
        QTRY_COMPARE(second.closed, QList<uint>{7u});
        second.expired = false;
        QVERIFY(supply.change(deviceBus, {{"State", 1u}}));
        QTRY_COMPARE(second.closed, QList<uint>({7u, 9u}));
        QTRY_VERIFY(!QFileInfo::exists(file));
        QVERIFY(first.calls.isEmpty());
    }

    void anotherProviderKeepsDelivery()
    {
        QVERIFY(secondBus.registerService(shellService));
        BatteryWarnings warnings(client, client, dir.filePath("external"),
                                 [&](const QString &owner) { return owner == secondBus.baseService(); });
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QCOMPARE(first.calls.first().arguments().last(), -1);
        QVERIFY(firstBus.send(first.calls.first().createReply(1u)));
        QTest::qWait(100);
        QVERIFY(second.calls.isEmpty());
        QVERIFY(starter.starts.isEmpty());
    }

    void zeroIdStillConfirmsExternalDelivery()
    {
        const auto file = dir.filePath("accepted");
        supply.values["WarningLevel"] = 4u;
        BatteryWarnings warnings(client, client, file);
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QVERIFY(firstBus.send(first.calls.first().createReply(0u)));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(file), 1000);
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 5u}}));
        QTest::qWait(2100);
        QCOMPARE(first.calls.size(), 1);
        QVERIFY(supply.change(deviceBus, {{"State", 1u}}));
        QTRY_VERIFY(!QFileInfo::exists(file));
        QVERIFY(first.closed.isEmpty());
    }

    void privateRefusalFallsBackOnce()
    {
        QVERIFY(secondBus.registerService(shellService));
        const auto file = dir.filePath("fallback");
        BatteryWarnings warnings(client, client, file, [](const QString &) { return true; });
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(second.calls.size(), 1, 1000);
        QVERIFY(secondBus.send(second.calls.first().createErrorReply(QDBusError::AccessDenied, "Denied")));
        QTRY_COMPARE(first.calls.size(), 1);
        QCOMPARE(first.calls.first().arguments().last(), 15000);
        QVERIFY(firstBus.send(first.calls.first().createReply(8u)));
        QTRY_VERIFY(QFileInfo::exists(file));
        QVERIFY(secondBus.unregisterService(shellService));
        QVERIFY(secondBus.registerService(shellService));
        QVERIFY(supply.change(deviceBus, {{"Percentage", 16.0}}));
        QTest::qWait(120);
        QCOMPARE(second.calls.size(), 1);
        QCOMPARE(first.calls.size(), 1);
    }

    void retryStartAndStop()
    {
        QVERIFY(firstBus.unregisterService(notifications));
        BatteryWarnings warnings(client, client, dir.filePath("start"), [](const QString &) { return true; });
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(starter.starts.size(), 1, 1000);
        QCOMPARE(starter.starts.first(), QVariantList({"hyprshelld-notificationd.service", "fail"}));
        QTest::qWait(1300);
        QCOMPARE(starter.starts.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(starter.starts.size(), 2, 1800);
        QTest::qWait(2400);
        QCOMPARE(starter.starts.size(), 2);
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 4u}}));
        QTRY_COMPARE_WITH_TIMEOUT(starter.starts.size(), 3, 1000);
        QVERIFY(supply.change(deviceBus, {{"State", 1u}}));
        QTest::qWait(2250);
        QCOMPARE(starter.starts.size(), 3);
        QVERIFY(supply.change(deviceBus, {{"State", 2u}}));
        QTRY_COMPARE(starter.starts.size(), 4);
        warnings.setEnabled(false);
        QTest::qWait(2250);
        QCOMPARE(starter.starts.size(), 4);
    }

    void serviceAppearsWithoutNewReading()
    {
        QVERIFY(firstBus.unregisterService(notifications));
        BatteryWarnings warnings(client, client, dir.filePath("appearance"), [](const QString &) { return true; });
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(starter.starts.size(), 1, 1000);
        QVERIFY(secondBus.registerService(shellService));
        QTRY_COMPARE_WITH_TIMEOUT(second.calls.size(), 1, 1000);
        QVERIFY(secondBus.send(second.calls.first().createReply(1u)));
    }

    void unansweredPrivateDoesNotFallBack()
    {
        QVERIFY(secondBus.registerService(shellService));
        BatteryWarnings warnings(client, client, dir.filePath("unknown"), [](const QString &) { return true; });
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(second.calls.size(), 1, 1000);
        QTest::qWait(5400);
        QVERIFY(firstBus.unregisterService(notifications));
        QVERIFY(firstBus.registerService(notifications));
        QVERIFY(supply.change(deviceBus, {{"Percentage", 13.0}}));
        QTest::qWait(150);
        QCOMPARE(second.calls.size(), 1);
        QVERIFY(first.calls.isEmpty());
        QVERIFY(secondBus.unregisterService(shellService));
        QTRY_COMPARE_WITH_TIMEOUT(first.calls.size(), 1, 1000);
        QVERIFY(firstBus.send(first.calls.first().createReply(1u)));
    }

    void unansweredAndOptOutStillRearmOnCharging()
    {
        BatteryWarnings warnings(client, client, dir.filePath("unanswered-opt-out"));
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QVERIFY(firstBus.send(first.calls.first().createErrorReply(QDBusError::NoReply, "No answer")));
        QTest::qWait(100);
        warnings.setEnabled(false);
        QVERIFY(supply.change(deviceBus, {{"State", 1u}, {"WarningLevel", 1u}}));
        QVERIFY(supply.change(deviceBus, {{"State", 2u}, {"WarningLevel", 3u}}));
        QTest::qWait(120);
        QCOMPARE(first.calls.size(), 1);
        warnings.setEnabled(true);
        QTRY_COMPARE_WITH_TIMEOUT(first.calls.size(), 2, 1000);
        QVERIFY(firstBus.send(first.calls.last().createReply(3u)));
    }

    void lateAckCannotSuppressNextDischarge()
    {
        const auto file = dir.filePath("late-ack");
        BatteryWarnings warnings(client, client, file);
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QVERIFY(supply.change(deviceBus, {{"State", 1u}, {"WarningLevel", 1u}}));
        QVERIFY(supply.change(deviceBus, {{"State", 2u}, {"WarningLevel", 3u}}));
        QVERIFY(firstBus.send(first.calls.first().createReply(1u)));
        QTRY_COMPARE(first.calls.size(), 2);
        QCOMPARE(first.calls.last().arguments().at(3), "Low battery");
        QVERIFY(firstBus.send(first.calls.last().createReply(2u)));
        QTRY_VERIFY(QFileInfo::exists(file));
    }

    void retryRejectedFullQueue()
    {
        BatteryWarnings warnings(client, client, dir.filePath("retry"));
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QVERIFY(firstBus.send(first.calls.first().createErrorReply(QDBusError::LimitsExceeded, "Full")));
        for (int percentage = 20; percentage > 10; --percentage)
            QVERIFY(supply.change(deviceBus, {{"Percentage", double(percentage)}}));
        QTest::qWait(150);
        QCOMPARE(first.calls.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(first.calls.size(), 2, 4000);
        QVERIFY(firstBus.send(first.calls.last().createReply(2u)));
    }

    void failedOldProviderCannotSuppressReplacement()
    {
        BatteryWarnings warnings(client, client, dir.filePath("replacement"));
        warnings.setEnabled(true);
        QTRY_COMPARE(first.calls.size(), 1);
        QVERIFY(firstBus.unregisterService(notifications));
        QVERIFY(secondBus.registerService(notifications));
        QVERIFY(firstBus.send(first.calls.first().createErrorReply(QDBusError::AccessDenied, "Refused")));
        QTRY_COMPARE(second.calls.size(), 1);
        QVERIFY(secondBus.send(second.calls.first().createReply(1u)));
    }

    void ignoresUnconfirmedAndUnrelatedReadings()
    {
        const auto file = dir.filePath("unconfirmed");
        supply.values["WarningLevel"] = QStringLiteral("4");
        BatteryWarnings warnings(client, client, file);
        warnings.setEnabled(true);
        QTRY_VERIFY(supply.reads > 0);
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 2u}, {"Type", 3u}}));
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 4u}, {"Type", 5u}}));
        QVERIFY(supply.change(deviceBus, {{"Type", 3u}, {"State", 0u}}));
        QVERIFY(supply.change(deviceBus, {{"Type", 3u}, {"State", 2u}, {"WarningLevel", 9u}}));
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 4u}, {"IsPresent", false}}));
        QTest::qWait(100);
        QVERIFY(first.calls.isEmpty());
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 5u}, {"IsPresent", true}}));
        QTRY_COMPARE(first.calls.size(), 1);
        QCOMPARE(first.calls.first().arguments().at(3), "Critically low UPS battery");
        QVERIFY(firstBus.send(first.calls.first().createReply(2u)));
        QTRY_VERIFY(QFileInfo::exists(file));
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 3u}}));
        QVERIFY(supply.change(deviceBus, {{"WarningLevel", 4u}}));
        QTest::qWait(100);
        QCOMPARE(first.calls.size(), 1);
    }

private:
    QTemporaryDir dir;
    Battery supply;
    Starter starter;
    Provider first, second;
    QDBusConnection deviceBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-supply");
    QDBusConnection firstBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-provider");
    QDBusConnection secondBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-replacement");
    QDBusConnection client = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(BatteryWarningsTest)
#include "battery_warnings_test.moc"
