#include "power/battery_warnings.h"

#include <QDBusVirtualObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString upower = QStringLiteral("org.freedesktop.UPower");
const QString batteryPath = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString device = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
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
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &) override
    {
        if (call.interface() != notifications || call.member() != "Notify")
            return false;
        calls.append(call);
        return true;
    }
};
}

class BatteryWarningsTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(dir.isValid());
        QVERIFY(deviceBus.registerVirtualObject(batteryPath, &supply));
        QVERIFY(firstBus.registerVirtualObject(notificationPath, &first));
        QVERIFY(secondBus.registerVirtualObject(notificationPath, &second));
        QVERIFY(deviceBus.registerService(upower));
    }
    void init()
    {
        supply.values = {{"Type", 2u}, {"IsPresent", true}, {"State", 2u}, {"WarningLevel", 3u}};
        supply.reads = 0;
        first.calls.clear();
        second.calls.clear();
        QVERIFY(firstBus.registerService(notifications));
    }
    void cleanup()
    {
        firstBus.unregisterService(notifications);
        secondBus.unregisterService(notifications);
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
    Provider first, second;
    QDBusConnection deviceBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-supply");
    QDBusConnection firstBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-provider");
    QDBusConnection secondBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "warning-replacement");
    QDBusConnection client = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(BatteryWarningsTest)
#include "battery_warnings_test.moc"
