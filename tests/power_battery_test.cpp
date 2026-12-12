#include "power_battery.h"

#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QtTest>
#include <limits>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.UPower");
const QString path = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString device = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

class DisplayDevice final : public QDBusVirtualObject {
public:
    QVariantMap values;
    int reads = 0;
    bool holdNext = false;
    QDBusMessage heldReply;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.interface() != properties || message.member() != "GetAll"
            || message.path() != path || message.arguments() != QVariantList{device})
            return false;
        ++reads;
        auto reply = message.createReply(QVariant::fromValue(values));
        if (holdNext) {
            holdNext = false;
            heldReply = reply;
            return true;
        }
        return bus.send(reply);
    }

    bool change(const QDBusConnection &bus, const QVariantMap &changed, const QStringList &invalid = {})
    {
        values.insert(changed);
        for (const auto &key : invalid)
            values.remove(key);
        auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        signal << device << changed << invalid;
        return bus.send(signal);
    }
};
}

class PowerBatteryTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(firstBus.registerVirtualObject(path, &first));
        QVERIFY(secondBus.registerVirtualObject(path, &second));
    }

    void init()
    {
        first.reads = second.reads = 0;
        first.holdNext = false;
        first.heldReply = {};
        first.values = {{"IsPresent", true}, {"Type", 2u}, {"State", 2u},
                        {"Percentage", 67.0}, {"TimeToEmpty", qlonglong(4500)},
                        {"TimeToFull", qlonglong(1500)}};
        second.values = first.values;
        second.values["Percentage"] = 14.0;
    }

    void cleanup()
    {
        firstBus.unregisterService(service);
        secondBus.unregisterService(service);
    }

    void followsDemandAndDeviceChanges()
    {
        QVERIFY(firstBus.registerService(service));
        PowerBattery reader(clientBus);
        QVERIFY(!reader.active());
        QVERIFY(reader.battery().isEmpty());
        QCOMPARE(first.reads, 0);
        reader.setActive(true);
        QTRY_COMPARE(reader.battery().value("state").toString(), "discharging");
        QCOMPARE(reader.battery().value("kind").toString(), "battery");
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 4500);
        QCOMPARE(reader.battery().value("percentage").toDouble(), 67.0);

        QVERIFY(first.change(firstBus, {{"State", 1u}, {"Percentage", 0.0}}));
        QTRY_COMPARE(reader.battery().value("state").toString(), "charging");
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 1500);
        QCOMPARE(reader.battery().value("percentage").toDouble(), 0.0);

        QVERIFY(first.change(firstBus, {}, {"TimeToFull"}));
        QTRY_COMPARE(reader.battery().value("secondsRemaining").toLongLong(), 0);
        QVERIFY(first.change(firstBus, {{"Type", 3u}, {"State", 4u}, {"Percentage", 80.0}}));
        QTRY_COMPARE(reader.battery().value("kind").toString(), "ups");
        QCOMPARE(reader.battery().value("state").toString(), "fully-charged");
        QCOMPARE(reader.battery().value("percentage").toDouble(), 80.0);
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 0);

        QVERIFY(first.change(firstBus, {{"IsPresent", false}}));
        QTRY_VERIFY(reader.battery().isEmpty());
        QVERIFY(first.change(firstBus, {{"IsPresent", true}, {"Type", 5u}, {"Percentage", 99.0}}));
        QVERIFY(first.change(firstBus, {{"Type", 2u}, {"State", 5u}}));
        QTRY_COMPARE(reader.battery().value("state").toString(), "pending-charge");
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 0);
        reader.setActive(false);
        QVERIFY(reader.battery().isEmpty());
        first.values["Percentage"] = 25.0;
        reader.setActive(true);
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 25.0);
    }

    void unsupportedDevice_data()
    {
        QTest::addColumn<QVariant>("type");
        QTest::addColumn<QVariant>("present");
        QTest::newRow("mouse") << QVariant(5u) << QVariant(true);
        QTest::newRow("absent-system-battery") << QVariant(2u) << QVariant(false);
        QTest::newRow("line-power") << QVariant(1u) << QVariant(true);
        QTest::newRow("malformed-type") << QVariant(QStringLiteral("2")) << QVariant(true);
        QTest::newRow("malformed-present") << QVariant(2u) << QVariant(QStringLiteral("true"));
    }

    void unsupportedDevice()
    {
        QFETCH(QVariant, type);
        QFETCH(QVariant, present);
        QVERIFY(firstBus.registerService(service));
        PowerBattery reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(!reader.battery().isEmpty());
        QVERIFY(first.change(firstBus, {{"Type", type}, {"IsPresent", present}}));
        QTRY_VERIFY(reader.battery().isEmpty());
    }

    void missingOrMalformedMeasurements()
    {
        QVERIFY(firstBus.registerService(service));
        PowerBattery reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 67.0);
        QVERIFY(first.change(firstBus, {}, {"Percentage", "State"}));
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), -1.0);
        QCOMPARE(reader.battery().value("state").toString(), "unknown");
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 0);
        QVERIFY(first.change(firstBus, {{"Percentage", std::numeric_limits<double>::quiet_NaN()},
                                       {"State", 2u}, {"TimeToEmpty", qlonglong(-1)}}));
        QTRY_COMPARE(reader.battery().value("state").toString(), "discharging");
        QCOMPARE(reader.battery().value("percentage").toDouble(), -1.0);
        QCOMPARE(reader.battery().value("secondsRemaining").toLongLong(), 0);
    }

    void lateServiceAndReplacedOwner()
    {
        PowerBattery reader(clientBus);
        reader.setActive(true);
        QVERIFY(reader.battery().isEmpty());
        first.holdNext = true;
        QVERIFY(firstBus.registerService(service));
        QTRY_COMPARE(first.heldReply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(firstBus.unregisterService(service));
        QVERIFY(secondBus.registerService(service));
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 14.0);
        QSignalSpy changes(&reader, &PowerBattery::batteryChanged);
        QVERIFY(firstBus.send(first.heldReply));
        QVERIFY(first.change(firstBus, {{"Percentage", 91.0}}));
        QTest::qWait(40);
        QCOMPARE(reader.battery().value("percentage").toDouble(), 14.0);
        QCOMPARE(changes.size(), 0);
        QVERIFY(secondBus.unregisterService(service));
        QTRY_VERIFY(reader.battery().isEmpty());
        QVERIFY(firstBus.registerService(service));
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 91.0);
    }

    void ownerDisappearsDuringInitialRead()
    {
        first.holdNext = true;
        QVERIFY(firstBus.registerService(service));
        PowerBattery reader(clientBus);
        QSignalSpy changes(&reader, &PowerBattery::batteryChanged);
        reader.setActive(true);
        QTRY_COMPARE(first.heldReply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(firstBus.unregisterService(service));
        QVERIFY(firstBus.send(first.heldReply));
        QTest::qWait(40);
        QVERIFY(reader.battery().isEmpty());
        QVERIFY(changes.isEmpty());
        QVERIFY(secondBus.registerService(service));
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 14.0);
        // The old owner's snapshot must never flash on screen.
        QCOMPARE(changes.size(), 1);
    }

    void updateDuringInitialRead()
    {
        first.holdNext = true;
        QVERIFY(firstBus.registerService(service));
        PowerBattery reader(clientBus);
        QSignalSpy changes(&reader, &PowerBattery::batteryChanged);
        reader.setActive(true);
        QTRY_COMPARE(first.heldReply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(first.change(firstBus, {{"Percentage", 53.5}}));
        QVERIFY(firstBus.send(first.heldReply));
        QTRY_COMPARE(reader.battery().value("percentage").toDouble(), 53.5);
        QCOMPARE(changes.size(), 1);
    }

private:
    DisplayDevice first, second;
    QDBusConnection firstBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "battery-first");
    QDBusConnection secondBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "battery-second");
    QDBusConnection clientBus = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(PowerBatteryTest)
#include "power_battery_test.moc"
