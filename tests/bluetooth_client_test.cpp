#include "bluetooth_client.h"

#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString bluez = QStringLiteral("org.bluez");
const QString adapter = QStringLiteral("org.bluez.Adapter1");
const QString device = QStringLiteral("org.bluez.Device1");
const QString manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QDBusObjectPath first("/org/bluez/hci0"), second("/org/bluez/hci1");
const QString firstAddress = QStringLiteral("02:00:00:00:00:A0"), secondAddress = QStringLiteral("02:00:00:00:00:B1");
const QString headsetAddress = QStringLiteral("AA:BB:CC:DD:EE:FF");
const QDBusObjectPath headset("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF");
const QDBusObjectPath otherHeadset("/org/bluez/hci1/dev_AA_BB_CC_DD_EE_FF");
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QVariantMap pairedDevice(const QDBusObjectPath &radio, const QString &name)
{
    return {{"Adapter", QVariant::fromValue(radio)}, {"Address", headsetAddress},
            {"Alias", name}, {"Connected", false}, {"Paired", true}};
}

class Bluez final : public QDBusVirtualObject {
public:
    Objects objects;
    QString writeError;
    QStringList writes;
    bool ignoreWrite = false, holdWrite = false, holdRead = false;
    bool readError = false, interactive = false;
    int reads = 0;
    QDBusMessage heldWrite, heldRead;

    void reset()
    {
        objects = {{first, {{adapter, {{"Address", firstAddress.toLower()}, {"Alias", "Built-in"}, {"Powered", true}}}}},
                   {second, {{adapter, {{"Address", secondAddress}, {"Name", "USB"}, {"Powered", false}}}}},
                   {QDBusObjectPath("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF"),
                    {{device, {{"Address", "AA:BB:CC:DD:EE:FF"}, {"Alias", "Headphones"}}}}}};
        reads = 0;
        writes.clear();
        writeError.clear();
        holdWrite = holdRead = ignoreWrite = readError = interactive = false;
        heldWrite = heldRead = {};
    }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.path() == u"/" && message.interface() == manager && message.member() == u"GetManagedObjects") {
            ++reads;
            if (readError) return bus.send(message.createErrorReply(QDBusError::Failed, "test inventory unavailable"));
            const auto reply = message.createReply(QVariant::fromValue(objects));
            if (holdRead) { heldRead = reply; holdRead = false; return true; }
            return bus.send(reply);
        }
        if (message.interface() == device && (message.member() == u"Connect" || message.member() == u"Disconnect")
            && message.arguments().isEmpty()) {
            const auto path = QDBusObjectPath(message.path());
            writes.append(message.member() + " " + path.path());
            if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
            if (!objects.value(path).contains(device))
                return bus.send(message.createErrorReply(QDBusError::UnknownObject, "test device removed"));
            if (!ignoreWrite) {
                const auto connected = message.member() == u"Connect";
                objects[path][device]["Connected"] = connected;
                announce(bus, path, device, {{"Connected", connected}});
            }
            if (holdWrite) { heldWrite = message.createReply(); return true; }
            return bus.send(message.createReply());
        }
        if (message.interface() != properties || message.member() != u"Set" || message.signature() != u"ssv")
            return false;
        const auto args = message.arguments();
        const auto value = args[2].value<QDBusVariant>().variant();
        auto path = QDBusObjectPath(message.path());
        if (args[0] != adapter || args[1] != "Powered" || value.metaType() != QMetaType::fromType<bool>()
            || !objects.value(path).contains(adapter)) return false;
        interactive = message.isInteractiveAuthorizationAllowed();
        writes.append(path.path());
        if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
        if (!ignoreWrite) objects[path][adapter].insert("Powered", value);
        if (holdWrite) { heldWrite = message.createReply(); return true; }
        return bus.send(message.createReply());
    }

    bool announce(const QDBusConnection &bus, const QDBusObjectPath &path, const QString &interface,
                  const QVariantMap &changed = {}, const QStringList &invalidated = {})
    {
        auto message = QDBusMessage::createSignal(path.path(), properties, "PropertiesChanged");
        message << interface << changed << invalidated;
        return bus.send(message);
    }

    bool presence(const QDBusConnection &bus, const QDBusObjectPath &path, bool added, const QString &interface = adapter)
    {
        auto message = QDBusMessage::createSignal("/", manager, added ? "InterfacesAdded" : "InterfacesRemoved");
        message << path;
        if (added) message << QVariant::fromValue(objects.value(path));
        else message << QStringList{interface};
        return bus.send(message);
    }
};
}

class BluetoothClientTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        QVERIFY(providerBus.registerVirtualObject("/", &provider, QDBusConnection::SubPath));
        QVERIFY(replacementBus.registerVirtualObject("/", &replacement, QDBusConnection::SubPath));
    }

    void init()
    {
        provider.reset();
        replacement.reset();
    }

    void cleanup()
    {
        providerBus.unregisterService(bluez);
        replacementBus.unregisterService(bluez);
    }

    void inventoryAndPower()
    {
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(!reader.loading());
        QVERIFY(!reader.available());
        QVERIFY(providerBus.registerService(bluez));
        QTRY_COMPARE(reader.adapters().size(), 2);
        QCOMPARE(reader.adapters()[0].toMap().value("address"), firstAddress);
        QCOMPARE(reader.adapters()[0].toMap().value("name"), "Built-in");
        QCOMPARE(reader.adapters()[1].toMap().value("name"), "USB");
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(!reader.setPowered("/org/bluez/hci1", true));
        QVERIFY(!reader.setPowered(firstAddress, true));
        QVERIFY(reader.setPowered(secondAddress, true));
        QVERIFY(reader.busy());
        QVERIFY(!reader.setPowered(firstAddress, false));
        QTRY_VERIFY(!reader.busy());
        QVERIFY(reader.error().isEmpty());
        QVERIFY(reader.adapters()[1].toMap().value("powered").toBool());
        QCOMPARE(provider.writes, QStringList{second.path()});
        QVERIFY(provider.interactive);
        QVERIFY(reader.setPowered(secondAddress, false));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.adapters()[1].toMap().value("powered").toBool());
        QVERIFY(reader.adapters()[0].toMap().value("powered").toBool());
        QCOMPARE(provider.writes, QStringList({second.path(), second.path()}));

        provider.objects[first][adapter]["Powered"] = false;
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Powered", false}}));
        QTRY_VERIFY(!reader.adapters()[0].toMap().value("powered").toBool());
        provider.objects[first][adapter]["PowerState"] = "off-blocked";
        QVERIFY(provider.announce(providerBus, first, adapter, {}, {"PowerState"}));
        QTRY_VERIFY(reader.adapters()[0].toMap().value("blocked").toBool());
        QVERIFY(!reader.setPowered(firstAddress, true));
        QVERIFY(!reader.error().isEmpty());
        QCOMPARE(provider.writes.size(), 2);
        const auto reads = provider.reads;
        QVERIFY(provider.announce(providerBus, first, device, {{"Name", "Remote"}}));
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Discovering", true}}));
        QTest::qWait(30);
        QCOMPARE(provider.reads, reads);
        reader.setActive(false);
        QVERIFY(!reader.available());
        QVERIFY(reader.adapters().isEmpty());
        QVERIFY(!reader.setPowered(secondAddress, false));
    }

    void deniedAndUnconfirmed()
    {
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        provider.writeError = QStringLiteral("org.bluez.Error.NotAuthorized");
        QVERIFY(reader.setPowered(secondAddress, true));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(reader.error().contains("denied"));
        QVERIFY(!reader.adapters()[1].toMap().value("powered").toBool());
        provider.writeError.clear();
        provider.ignoreWrite = true;
        QVERIFY(reader.setPowered(secondAddress, true));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(reader.error().contains("confirm"));
        QVERIFY(!reader.adapters()[1].toMap().value("powered").toBool());
    }

    void hotplugAndInvalidation()
    {
        provider.objects[second][adapter].remove("Powered");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(!reader.adapters()[1].toMap().value("powerKnown").toBool());
        QVERIFY(!reader.setPowered(secondAddress, true));
        auto original = provider.objects.take(second);
        QVERIFY(provider.presence(providerBus, second, false));
        QTRY_COMPARE(reader.adapters().size(), 1);
        provider.objects.insert(second, original);
        provider.objects[second][adapter]["Powered"] = false;
        QVERIFY(provider.presence(providerBus, second, true));
        QTRY_COMPARE(reader.adapters().size(), 2);

        provider.holdWrite = true;
        QVERIFY(reader.setPowered(secondAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        provider.objects.remove(second);
        QVERIFY(provider.presence(providerBus, second, false));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        provider.objects[second] = original;
        provider.objects[second][adapter].insert("Address", "02:00:00:00:00:CC");
        QVERIFY(provider.presence(providerBus, second, true));
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(providerBus.send(provider.heldWrite));
        QTest::qWait(30);
        QVERIFY(!reader.setPowered(secondAddress, true));
        QCOMPARE(provider.writes, QStringList{second.path()});
    }

    void concurrentInventoryAndOwnerChange()
    {
        provider.holdRead = true;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(provider.heldRead.type(), QDBusMessage::ReplyMessage);
        provider.objects[first][adapter]["Alias"] = "New name";
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Alias", "New name"}}));
        QVERIFY(providerBus.send(provider.heldRead));
        QTRY_VERIFY(reader.adapters().size() == 2 && reader.adapters()[0].toMap().value("name") == "New name");

        provider.holdWrite = true;
        QVERIFY(reader.setPowered(secondAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        QVERIFY(providerBus.unregisterService(bluez));
        replacement.objects.remove(second);
        QVERIFY(replacementBus.registerService(bluez));
        QTRY_COMPARE(reader.adapters().size(), 1);
        QVERIFY(providerBus.send(provider.heldWrite));
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Powered", false}}));
        QTest::qWait(30);
        QVERIFY(reader.available() && !reader.busy() && !reader.loading());
        QCOMPARE(reader.adapters()[0].toMap().value("name"), "Built-in");
        QVERIFY(!reader.error().isEmpty());
        QVERIFY(replacement.writes.isEmpty());
    }

    void pairedListsAndActionsStayWithTheSelectedRadio()
    {
        provider.objects[headset][device] = pairedDevice(first, "Desk headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "Travel headphones");
        provider.objects[second][adapter]["Powered"] = true;
        const QDBusObjectPath visitor("/org/bluez/hci0/dev_00_01_02_03_04_05");
        auto nearby = pairedDevice(first, "Nearby");
        nearby.insert("Address", "00:01:02:03:04:05");
        nearby.insert("Paired", false);
        nearby.insert("Trusted", true);
        provider.objects[visitor][device] = nearby;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient settings(clientBus), widget(clientBus);
        settings.setActive(true);
        widget.setActive(true);
        QTRY_COMPARE(settings.adapters().size(), 2);
        QTRY_COMPARE(widget.adapters().size(), 2);
        QVERIFY(settings.pairedDevices().isEmpty());
        settings.setDeviceAdapter(firstAddress);
        widget.setDeviceAdapter(firstAddress);
        QTRY_COMPARE(settings.pairedDevices().size(), 1);
        QTRY_COMPARE(widget.pairedDevices().size(), 1);
        QCOMPARE(settings.pairedDevices()[0].toMap().value("name"), "Desk headphones");
        QVERIFY(!settings.setDeviceConnected(secondAddress, headsetAddress, true));
        QVERIFY(!settings.setDeviceConnected(firstAddress, nearby.value("Address").toString(), true));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(settings.setDeviceConnected(firstAddress, headsetAddress, true));
        QCOMPARE(settings.deviceBusyAddress(), headsetAddress);
        QVERIFY(settings.deviceConnecting());
        QVERIFY(!settings.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(settings.deviceBusyAddress().isEmpty() && !settings.loading());
        QTRY_VERIFY(widget.pairedDevices()[0].toMap().value("connected").toBool() && !widget.loading());
        QVERIFY(!provider.objects[otherHeadset][device].value("Connected").toBool());
        QVERIFY(widget.setDeviceConnected(firstAddress, headsetAddress, false));
        QVERIFY(!widget.deviceConnecting());
        QTRY_VERIFY(widget.deviceBusyAddress().isEmpty() && !widget.loading());
        QTRY_VERIFY(!settings.pairedDevices()[0].toMap().value("connected").toBool());
        QCOMPARE(provider.writes, QStringList({"Connect " + headset.path(), "Disconnect " + headset.path()}));
        settings.setDeviceAdapter(secondAddress);
        QVERIFY(settings.pairedDevices().isEmpty());
        QTRY_COMPARE(settings.pairedDevices().size(), 1);
        QCOMPARE(settings.pairedDevices()[0].toMap().value("name"), "Travel headphones");
        QVERIFY(settings.setDeviceConnected(secondAddress, headsetAddress, true));
        QTRY_VERIFY(settings.deviceBusyAddress().isEmpty());
        QCOMPARE(provider.writes.last(), "Connect " + otherHeadset.path());
    }

    void pairedDeviceUpdatesOnlyWhenRequested()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        const int reads = provider.reads;
        QVERIFY(provider.announce(providerBus, headset, device, {{"RSSI", -61}}, {"ManufacturerData"}));
        QTest::qWait(40);
        QCOMPARE(provider.reads, reads);
        provider.objects[headset][device].insert("Blocked", true);
        QVERIFY(provider.announce(providerBus, headset, device, {{"Blocked", true}}));
        QTRY_VERIFY(reader.pairedDevices()[0].toMap().value("blocked").toBool());
        QVERIFY(!reader.setDeviceConnected(firstAddress, headsetAddress, true));
        provider.objects[headset][device].remove("Connected");
        QVERIFY(provider.announce(providerBus, headset, device, {}, {"Connected"}));
        QTRY_VERIFY(!reader.pairedDevices()[0].toMap().value("connectionKnown").toBool());
        QVERIFY(!reader.setDeviceConnected(firstAddress, headsetAddress, false));
        provider.objects[headset][device].insert("Paired", false);
        QVERIFY(provider.announce(providerBus, headset, device, {{"Paired", false}}));
        QTRY_VERIFY(reader.pairedDevices().isEmpty());
        provider.objects[headset][device] = pairedDevice(first, "Paired again");
        QVERIFY(provider.announce(providerBus, headset, device, {{"Paired", true}}));
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.objects[first][adapter]["Powered"] = false;
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Powered", false}}));
        QTRY_VERIFY(!reader.adapters()[0].toMap().value("powered").toBool());
        QCOMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(!reader.setDeviceConnected(firstAddress, headsetAddress, true));
        reader.setDeviceAdapter({});
        const int hiddenReads = provider.reads;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Paired", true}}));
        QVERIFY(provider.presence(providerBus, headset, true));
        QTest::qWait(40);
        QCOMPARE(provider.reads, hiddenReads);
        QVERIFY(reader.pairedDevices().isEmpty());
        QVERIFY(provider.writes.isEmpty());
    }

    void deviceActionRequiresConfirmedState()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(!reader.loading() && reader.deviceBusyAddress().isEmpty());
        QVERIFY(reader.deviceError().contains("Headphones") && reader.deviceError().contains("denied"));
        QVERIFY(!reader.pairedDevices()[0].toMap().value("connected").toBool());
        provider.writeError.clear();
        provider.ignoreWrite = true;
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty());
        QVERIFY(reader.deviceError().contains("confirm"));
        QVERIFY(!reader.pairedDevices()[0].toMap().value("connected").toBool());
        // The reply is allowed to arrive before Connected changes.
        const auto reads = provider.reads;
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(provider.reads > reads && !reader.loading());
        QCOMPARE(reader.deviceBusyAddress(), headsetAddress);
        provider.objects[headset][device]["Connected"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Connected", true}}));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty());
        QVERIFY(reader.deviceError().isEmpty());
        // An overlapping client may have already completed the same operation.
        provider.objects[headset][device]["Connected"] = false;
        provider.writeError = "org.bluez.Error.NotConnected";
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, false));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty());
        QVERIFY(reader.deviceError().isEmpty());
        provider.objects[headset][device]["Connected"] = true;
        provider.writeError = "org.bluez.Error.AlreadyConnected";
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty());
        QVERIFY(reader.deviceError().isEmpty());
    }

    void staleDeviceActionsCannotRetarget()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "USB headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.holdWrite = true;
        provider.ignoreWrite = true;
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        reader.setDeviceAdapter(secondAddress);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(providerBus.send(provider.heldWrite));
        QTest::qWait(30);
        QVERIFY(!reader.pairedDevices()[0].toMap().value("connected").toBool());
        QVERIFY(reader.deviceError().isEmpty() && reader.deviceBusyAddress().isEmpty());

        reader.setDeviceAdapter(firstAddress);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.heldWrite = {};
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        provider.objects.remove(headset);
        QVERIFY(provider.presence(providerBus, headset, false, device));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && reader.pairedDevices().isEmpty());
        QVERIFY(!reader.deviceError().isEmpty());
        provider.objects[headset][device] = pairedDevice(first, "Returned headphones");
        QVERIFY(provider.presence(providerBus, headset, true));
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(providerBus.send(provider.heldWrite));
        QTest::qWait(30);
        QVERIFY(!reader.pairedDevices()[0].toMap().value("connected").toBool());
        provider.heldWrite = {};
        QVERIFY(reader.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        QVERIFY(providerBus.unregisterService(bluez));
        replacement.objects[headset][device] = pairedDevice(first, "Replacement owner");
        QVERIFY(replacementBus.registerService(bluez));
        QTRY_VERIFY(!reader.pairedDevices().isEmpty() && reader.pairedDevices()[0].toMap().value("name") == "Replacement owner");
        QVERIFY(providerBus.send(provider.heldWrite));
        QTest::qWait(30);
        QVERIFY(reader.deviceBusyAddress().isEmpty() && !reader.deviceError().isEmpty());
        QVERIFY(replacement.writes.isEmpty());
        QCOMPARE(provider.writes, QStringList(3, "Connect " + headset.path()));
    }

    void inventoryFailureRecovers()
    {
        provider.readError = true;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_VERIFY(reader.available() && !reader.loading() && !reader.error().isEmpty());
        QVERIFY(reader.adapters().isEmpty());
        provider.readError = false;
        QVERIFY(provider.presence(providerBus, first, true));
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(reader.error().isEmpty());
    }

private:
    Bluez provider, replacement;
    QDBusConnection providerBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "bt-provider");
    QDBusConnection replacementBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "bt-replacement");
    QDBusConnection clientBus = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(BluetoothClientTest)
#include "bluetooth_client_test.moc"
