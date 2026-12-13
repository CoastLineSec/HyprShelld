#include "bluetooth_client.h"

#include <QDBusMetaType>
#include <QDBusPendingReply>
#include <QDBusVirtualObject>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString bluez = QStringLiteral("org.bluez");
const QString adapter = QStringLiteral("org.bluez.Adapter1");
const QString device = QStringLiteral("org.bluez.Device1");
const QString battery = QStringLiteral("org.bluez.Battery1");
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
            {"Alias", name}, {"Connected", false}, {"Paired", true}, {"Trusted", false}, {"Blocked", false}};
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
    QString agentOwner, agentPath;
    QDBusMessage pairingRequest;

    void reset()
    {
        objects = {{first, {{adapter, {{"Address", firstAddress.toLower()}, {"Alias", "Built-in"}, {"Powered", true},
                                      {"Discoverable", false}, {"DiscoverableTimeout", 12u}, {"Pairable", false}}}}},
                   {second, {{adapter, {{"Address", secondAddress}, {"Name", "USB"}, {"Powered", false},
                                       {"Discoverable", false}, {"DiscoverableTimeout", 0u}}}}},
                   {QDBusObjectPath("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF"),
                    {{device, {{"Address", "AA:BB:CC:DD:EE:FF"}, {"Alias", "Headphones"}}}}}};
        reads = 0;
        writes.clear();
        writeError.clear();
        holdWrite = holdRead = ignoreWrite = readError = interactive = false;
        heldWrite = heldRead = {};
        agentOwner.clear();
        agentPath.clear();
        pairingRequest = {};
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
        if (message.interface() == adapter && (message.member() == u"StartDiscovery" || message.member() == u"StopDiscovery")) {
            writes.append(message.member() + " " + message.path());
            if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
            if (holdWrite) { heldWrite = message.createReply(); holdWrite = false; return true; }
            return bus.send(message.createReply());
        }
        if (message.interface() == u"org.bluez.AgentManager1" && message.path() == u"/org/bluez") {
            const auto path = message.arguments().first().value<QDBusObjectPath>().path();
            if (message.member() == u"RegisterAgent" && message.signature() == u"os") {
                agentOwner = message.service();
                agentPath = path;
            } else if (message.member() == u"UnregisterAgent" && agentPath == path && agentOwner == message.service()) {
                agentPath.clear();
            } else {
                return false;
            }
            writes.append(message.member());
            return bus.send(message.createReply());
        }
        if (message.interface() == device && message.member() == u"Pair" && !agentPath.isEmpty()
            && message.service() == agentOwner) {
            writes.append("Pair " + message.path());
            pairingRequest = message;
            return true;
        }
        if (message.interface() == device && message.member() == u"CancelPairing") {
            writes.append("CancelPairing " + message.path());
            return bus.send(message.createReply());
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
        if (message.interface() == adapter && message.member() == u"RemoveDevice" && message.signature() == u"o") {
            const auto path = message.arguments().first().value<QDBusObjectPath>();
            writes.append("RemoveDevice " + message.path() + " " + path.path());
            const auto owner = objects.value(path).value(device).value("Adapter").value<QDBusObjectPath>();
            if (owner.path() != message.path())
                return bus.send(message.createErrorReply("org.bluez.Error.DoesNotExist", "wrong adapter"));
            if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
            if (!ignoreWrite) {
                objects.remove(path);
                presence(bus, path, false, device);
            }
            if (holdWrite) { heldWrite = message.createReply(); return true; }
            return bus.send(message.createReply());
        }
        if (message.interface() != properties || message.member() != u"Set" || message.signature() != u"ssv")
            return false;
        const auto args = message.arguments();
        const auto value = args[2].value<QDBusVariant>().variant();
        auto path = QDBusObjectPath(message.path());
        if (args[0] == device && objects.value(path).contains(device)) {
            const auto key = args[1].toString();
            const bool alias = key == "Alias" && value.metaType() == QMetaType::fromType<QString>();
            const bool flag = (key == "Trusted" || key == "Blocked") && value.metaType() == QMetaType::fromType<bool>();
            if (!alias && !flag) return false;
            writes.append(key + " " + path.path());
            if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
            if (!ignoreWrite) {
                objects[path][device][key] = value;
                announce(bus, path, device, {{key, value}});
            }
            if (holdWrite) { heldWrite = message.createReply(); return true; }
            return bus.send(message.createReply());
        }
        if (args[0] != adapter || !objects.value(path).contains(adapter)) return false;
        const auto key = args[1].toString();
        const bool flag = (key == "Powered" || key == "Discoverable" || key == "Pairable")
                       && value.metaType() == QMetaType::fromType<bool>();
        const bool timeout = key == "DiscoverableTimeout" && value.metaType() == QMetaType::fromType<uint>();
        const bool alias = key == "Alias" && value.metaType() == QMetaType::fromType<QString>();
        if (!flag && !timeout && !alias) return false;
        interactive = message.isInteractiveAuthorizationAllowed();
        writes.append(key == "Powered" ? path.path() : key + " " + path.path());
        if (!writeError.isEmpty()) return bus.send(message.createErrorReply(writeError, "test rejection"));
        if (!ignoreWrite) {
            objects[path][adapter].insert(key, value);
            if (key != "Powered") announce(bus, path, adapter, {{key, value}});
        }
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

    QDBusPendingReply<> compareCode(const QDBusConnection &bus)
    {
        auto call = QDBusMessage::createMethodCall(agentOwner, agentPath, "org.bluez.Agent1", "RequestConfirmation");
        call << QDBusObjectPath(pairingRequest.path()) << 41u;
        return bus.asyncCall(call);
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

    void discoverabilityFollowsTheSelectedAdapter()
    {
        const auto other = provider.objects.value(second);
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient settings(clientBus);
        settings.setDeviceAdapter(firstAddress);
        settings.setActive(true);
        QTRY_COMPARE(settings.adapters().size(), 2);
        QCOMPARE(settings.adapters()[0].toMap().value("discoverable"), QVariant(false));
        QCOMPARE(settings.adapters()[0].toMap().value("discoverableTimeout"), QVariant(12u));
        QVERIFY(!settings.setDiscoverable(secondAddress, true));
        QVERIFY(!settings.setDiscoverable(firstAddress, false));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(settings.setDiscoverable(firstAddress, true));
        QCOMPARE(settings.adapterAction(), "show");
        QVERIFY(!settings.setPowered(firstAddress, false));
        QTRY_VERIFY(!settings.busy() && !settings.loading());
        QVERIFY(settings.error().isEmpty());
        QVERIFY(settings.discoverableSeconds() > 0 && settings.discoverableSeconds() <= 12);
        QTRY_VERIFY(settings.discoverableSeconds() > 0 && settings.discoverableSeconds() < 12);

        BluetoothClient widget(clientBus);
        widget.setDeviceAdapter(firstAddress);
        widget.setActive(true);
        QTRY_COMPARE(widget.adapters().value(0).toMap().value("discoverable"), QVariant(true));
        QVERIFY(widget.discoverableSeconds() > 0 && widget.discoverableSeconds() < 12);
        QCOMPARE(provider.writes, QStringList{"Discoverable " + first.path()});
        QVERIFY(widget.setDiscoverable(firstAddress, false));
        QCOMPARE(widget.adapterAction(), "hide");
        QTRY_VERIFY(!widget.busy() && !widget.loading());
        QTRY_COMPARE(settings.adapters().value(0).toMap().value("discoverable"), QVariant(false));
        QVERIFY(settings.discoverableSeconds() <= 0 && widget.discoverableSeconds() <= 0);
        QCOMPARE(provider.writes, QStringList(2, "Discoverable " + first.path()));
        QCOMPARE(provider.objects.value(second), other);
        QCOMPARE(provider.objects.value(first).value(adapter).value("Pairable"), QVariant(false));
    }

    void visibilityNeedsConfirmedTimeout()
    {
        provider.objects[first][adapter]["DiscoverableTimeout"] = 0u;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.error().isEmpty());
        provider.writeError.clear();
        provider.ignoreWrite = true;
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.error().isEmpty());
        QCOMPARE(provider.writes, QStringList(2, "DiscoverableTimeout " + first.path()));
        provider.ignoreWrite = false;
        provider.holdRead = true;
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_COMPARE(provider.heldRead.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(provider.objects.value(first).value(adapter).value("DiscoverableTimeout"), QVariant(180u));
        QCOMPARE(provider.writes, QStringList(3, "DiscoverableTimeout " + first.path()));
        QVERIFY(providerBus.send(provider.heldRead));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(reader.error().isEmpty());
        QCOMPARE(provider.writes.size(), 4);
        QCOMPARE(provider.writes.last(), "Discoverable " + first.path());
        QCOMPARE(reader.adapters()[0].toMap().value("discoverable"), QVariant(true));
    }

    void pendingVisibilityCannotFollowAdapterSwitch()
    {
        provider.objects[first][adapter]["DiscoverableTimeout"] = 3600u;
        provider.holdWrite = true;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(provider.writes, QStringList{"DiscoverableTimeout " + first.path()});
        reader.setDeviceAdapter(secondAddress);
        provider.holdWrite = false;
        QVERIFY(providerBus.send(provider.heldWrite));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.setDiscoverable(secondAddress, true));
        QTest::qWait(30);
        QCOMPARE(provider.writes, QStringList{"DiscoverableTimeout " + first.path()});
    }

    void unknownVisibilityCannotStartButCanStop()
    {
        auto &radio = provider.objects[first][adapter];
        radio["DiscoverableTimeout"] = "12";
        radio["Discoverable"] = "false";
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        const auto row = [&] { return reader.adapters().value(0).toMap(); };
        QVERIFY(!row().contains("discoverable") && !row().contains("discoverableTimeout"));
        QVERIFY(!reader.setDiscoverable(firstAddress, true));
        radio["Discoverable"] = false;
        radio.remove("DiscoverableTimeout");
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Discoverable", false}}, {"DiscoverableTimeout"}));
        QTRY_COMPARE(row().value("discoverable"), QVariant(false));
        QVERIFY(!reader.setDiscoverable(firstAddress, true));
        radio["Discoverable"] = true;
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Discoverable", true}}));
        QTRY_COMPARE(row().value("discoverable"), QVariant(true));
        QCOMPARE(reader.discoverableSeconds(), -1);
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(reader.setDiscoverable(firstAddress, false));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QCOMPARE(row().value("discoverable"), QVariant(false));
        QCOMPARE(provider.writes, QStringList{"Discoverable " + first.path()});
    }

    void unsafeTimeoutDuringStartStopsVisibility()
    {
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        provider.holdWrite = true;
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        provider.objects[first][adapter]["DiscoverableTimeout"] = 0u;
        provider.holdWrite = false;
        QVERIFY(providerBus.send(provider.heldWrite));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.error().isEmpty());
        QCOMPARE(provider.writes, QStringList(2, "Discoverable " + first.path()));
        QCOMPARE(reader.adapters()[0].toMap().value("discoverable"), QVariant(false));
        QCOMPARE(reader.discoverableSeconds(), -1);
    }

    void countdownDoesNotOverrideBlueZ()
    {
        provider.objects[first][adapter]["DiscoverableTimeout"] = 1u;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(reader.setDiscoverable(firstAddress, true));
        QTRY_COMPARE(reader.discoverableSeconds(), 1);
        QTRY_COMPARE(reader.discoverableSeconds(), 0);
        QTRY_VERIFY(!reader.loading());
        QCOMPARE(reader.adapters()[0].toMap().value("discoverable"), QVariant(true));
        QCOMPARE(provider.writes, QStringList{"Discoverable " + first.path()});
        provider.objects[first][adapter]["Discoverable"] = false;
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Discoverable", false}}));
        QTRY_COMPARE(reader.discoverableSeconds(), -1);
        QCOMPARE(reader.adapters()[0].toMap().value("discoverable"), QVariant(false));
        QCOMPARE(provider.writes.size(), 1);
    }

    void advertisedNameRequiresValidationAndReadback()
    {
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(!reader.renameAdapter(secondAddress, "Wrong adapter"));
        QVERIFY(reader.validAdapterName(QString(123, u'é') + u'x'));
        QVERIFY(reader.validDeviceName(QString(124, u'é')));
        for (const auto &name : {QString("Built-in"), QString("  "), QString("Desk\nPC"), QString(124, u'é')})
            QVERIFY(!reader.renameAdapter(firstAddress, name));
        QVERIFY(provider.writes.isEmpty());
        provider.ignoreWrite = true;
        QVERIFY(reader.renameAdapter(firstAddress, "Desk"));
        QCOMPARE(reader.adapterAction(), "name");
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(!reader.error().isEmpty());
        QCOMPARE(reader.adapters()[0].toMap().value("name"), "Built-in");
        provider.ignoreWrite = false;
        QVERIFY(reader.renameAdapter(firstAddress, "  Café PC  "));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(reader.error().isEmpty());
        QCOMPARE(reader.adapters()[0].toMap().value("name"), "Café PC");
        QCOMPARE(provider.objects.value(first).value(adapter).value("Alias"), "Café PC");
        QCOMPARE(provider.writes, QStringList(2, "Alias " + first.path()));
    }

    void delayedAdapterNameConfirmation()
    {
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        const auto reads = provider.reads;
        provider.ignoreWrite = true;
        QVERIFY(reader.renameAdapter(firstAddress, "Studio"));
        QTRY_VERIFY(provider.reads > reads && !reader.loading());
        QVERIFY(reader.busy() && reader.error().isEmpty());
        provider.objects[first][adapter]["Alias"] = "Studio";
        QVERIFY(provider.announce(providerBus, first, adapter, {{"Alias", "Studio"}}));
        QTRY_VERIFY(!reader.busy() && !reader.loading());
        QVERIFY(reader.error().isEmpty());
        QCOMPARE(reader.adapters()[0].toMap().value("name"), "Studio");
        QCOMPARE(provider.writes, QStringList{"Alias " + first.path()});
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
        QVERIFY(!settings.setDeviceTrusted(firstAddress, nearby.value("Address").toString(), false));
        QVERIFY(!settings.setDeviceBlocked(firstAddress, nearby.value("Address").toString(), true));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(settings.setDeviceConnected(firstAddress, headsetAddress, true));
        QCOMPARE(settings.deviceBusyAddress(), headsetAddress);
        QCOMPARE(settings.deviceAction(), "connect");
        QVERIFY(settings.deviceConnecting());
        QVERIFY(!settings.setDeviceConnected(firstAddress, headsetAddress, true));
        QTRY_VERIFY(settings.deviceBusyAddress().isEmpty() && !settings.loading());
        QTRY_VERIFY(widget.pairedDevices()[0].toMap().value("connected").toBool() && !widget.loading());
        QVERIFY(!provider.objects[otherHeadset][device].value("Connected").toBool());
        QVERIFY(widget.setDeviceConnected(firstAddress, headsetAddress, false));
        QCOMPARE(widget.deviceAction(), "disconnect");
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

    void readoutTracksOnlyLiveConnectionsWithoutPanelAccess()
    {
        auto &accessory = provider.objects[headset][device];
        accessory = pairedDevice(first, "Headphones");
        accessory["Paired"] = false;
        accessory["Connected"] = "true"; // Invalid BlueZ type.
        provider.objects[otherHeadset][device] = pairedDevice(second, "USB headphones");
        provider.objects[otherHeadset][device]["Connected"] = true;
        provider.objects[second][adapter]["Powered"] = true;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setReadoutAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(reader.connectedDevices().isEmpty());
        accessory["Connected"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Connected", true}}));
        QTRY_COMPARE(reader.connectedDevices().size(), 1);
        const auto row = [&] { return reader.connectedDevices().value(0).toMap(); };
        QCOMPARE(row().value("name"), "Headphones");
        QVERIFY(!row().contains("batteryPercentage"));
        QVERIFY(reader.deviceAdapter().isEmpty() && reader.pairedDevices().isEmpty());
        QVERIFY(!reader.startDiscovery(firstAddress));
        QVERIFY(!reader.setDeviceConnected(firstAddress, headsetAddress, false));
        const auto reads = provider.reads;
        provider.objects[headset][battery]["Percentage"] = QVariant::fromValue(uchar(0));
        QVERIFY(provider.announce(providerBus, headset, battery, provider.objects[headset][battery]));
        QTRY_COMPARE(row().value("batteryPercentage"), QVariant(0));
        QCOMPARE(provider.reads, reads);
        provider.objects[headset].remove(battery);
        QVERIFY(provider.presence(providerBus, headset, false, battery));
        QTRY_VERIFY(!row().contains("batteryPercentage"));
        reader.setReadoutAdapter(secondAddress);
        QVERIFY(reader.connectedDevices().isEmpty());
        QTRY_COMPARE(row().value("name"), "USB headphones");
        provider.objects[otherHeadset][device]["Connected"] = false;
        QVERIFY(provider.announce(providerBus, otherHeadset, device, {{"Connected", false}}));
        QTRY_VERIFY(reader.connectedDevices().isEmpty());
        reader.setReadoutAdapter({});
        const auto idleReads = provider.reads;
        QVERIFY(provider.announce(providerBus, otherHeadset, device, {{"Connected", true}}));
        QTest::qWait(40);
        QCOMPARE(provider.reads, idleReads);
        QVERIFY(provider.writes.isEmpty());
    }

    void readoutOutlivesPanelButNotLock()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[headset][device]["Connected"] = true;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        reader.setReadoutAdapter(firstAddress);
        QTRY_COMPARE(reader.connectedDevices().size(), 1);
        reader.setDeviceAdapter(firstAddress);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.objects[headset][battery]["Percentage"] = QVariant::fromValue(uchar(86));
        QVERIFY(provider.announce(providerBus, headset, battery, provider.objects[headset][battery]));
        QTRY_COMPARE(reader.connectedDevices()[0].toMap().value("batteryPercentage"), QVariant(86));
        QCOMPARE(reader.pairedDevices()[0].toMap().value("batteryPercentage"), QVariant(86));
        QVERIFY(reader.startDiscovery(firstAddress));
        QTRY_VERIFY(reader.scanning() && !reader.loading());
        reader.setDeviceAdapter({});
        QVERIFY(!reader.discoveryOpen() && reader.pairedDevices().isEmpty());
        QTRY_COMPARE(provider.writes, QStringList({"StartDiscovery " + first.path(), "StopDiscovery " + first.path()}));
        QCOMPARE(reader.connectedDevices().size(), 1);
        provider.objects.remove(headset);
        QVERIFY(provider.presence(providerBus, headset, false, device));
        QTRY_VERIFY(reader.connectedDevices().isEmpty());
        provider.objects[headset][device] = pairedDevice(first, "Returned");
        provider.objects[headset][device]["Connected"] = true;
        QVERIFY(provider.presence(providerBus, headset, true, device));
        QTRY_COMPARE(reader.connectedDevices().size(), 1);
        reader.setActive(false);
        QVERIFY(reader.connectedDevices().isEmpty());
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

    void batteryFollowsThePairedDevice()
    {
        provider.objects[headset][device] = pairedDevice(first, "Desk headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "Travel headphones");
        provider.objects[otherHeadset][battery] = {{"Percentage", QVariant::fromValue(uchar(83))}};
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        const auto level = [&] { return reader.pairedDevices().value(0).toMap().value("batteryPercentage"); };
        QVERIFY(!level().isValid());

        provider.objects[headset][battery] = {{"Percentage", QVariant::fromValue(uchar(0))}};
        auto added = QDBusMessage::createSignal("/", manager, "InterfacesAdded");
        added << headset << QVariant::fromValue(Interfaces{{battery, provider.objects[headset][battery]}});
        QVERIFY(providerBus.send(added));
        QTRY_COMPARE(level(), QVariant(0));
        const auto report = [&](const QVariant &percentage) {
            provider.objects[headset][battery]["Percentage"] = percentage;
            return provider.announce(providerBus, headset, battery, {{"Percentage", percentage}});
        };
        QVERIFY(report(QVariant::fromValue(uchar(100))));
        QTRY_COMPARE(level(), QVariant(100));
        QVERIFY(report(QVariant::fromValue(uchar(101))));
        QTRY_VERIFY(!level().isValid());
        QVERIFY(report(QVariant::fromValue(uchar(57))));
        QTRY_COMPARE(level(), QVariant(57));
        provider.objects[headset][battery].remove("Percentage");
        QVERIFY(provider.announce(providerBus, headset, battery, {}, {"Percentage"}));
        QTRY_VERIFY(!level().isValid());
        QVERIFY(report(QVariant::fromValue(uchar(48))));
        QTRY_COMPARE(level(), QVariant(48));
        provider.objects[headset].remove(battery);
        QVERIFY(provider.presence(providerBus, headset, false, battery));
        QTRY_VERIFY(!level().isValid());
        QCOMPARE(reader.pairedDevices().size(), 1);
        reader.setDeviceAdapter(secondAddress);
        QTRY_COMPARE(level(), QVariant(83));
        QVERIFY(provider.writes.isEmpty());
    }

    void trustFollowsTheSelectedPairing()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "Headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient settings(clientBus), widget(clientBus);
        for (auto *reader : {&settings, &widget}) {
            reader->setDeviceAdapter(firstAddress);
            reader->setActive(true);
            QTRY_COMPARE(reader->pairedDevices().value(0).toMap().value("trusted"), QVariant(false));
        }
        QVERIFY(!settings.setDeviceTrusted(secondAddress, headsetAddress, true));
        QVERIFY(!settings.setDeviceTrusted(firstAddress, headsetAddress, false));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(settings.setDeviceTrusted(firstAddress, headsetAddress, true));
        QCOMPARE(settings.deviceAction(), "trust");
        QCOMPARE(settings.deviceBusyAddress(), headsetAddress);
        QVERIFY(!settings.setDeviceTrusted(firstAddress, headsetAddress, true));
        QVERIFY(!settings.forgetDevice(firstAddress, headsetAddress));
        QTRY_VERIFY(settings.deviceBusyAddress().isEmpty() && !settings.loading());
        QVERIFY(settings.deviceError().isEmpty());
        QCOMPARE(settings.pairedDevices().first().toMap().value("trusted"), QVariant(true));
        QTRY_COMPARE(widget.pairedDevices().value(0).toMap().value("trusted"), QVariant(true));
        QCOMPARE(provider.objects.value(otherHeadset).value(device), pairedDevice(second, "Headphones"));
        QVERIFY(widget.setDeviceTrusted(firstAddress, headsetAddress, false));
        QCOMPARE(widget.deviceAction(), "untrust");
        QTRY_VERIFY(widget.deviceBusyAddress().isEmpty() && !widget.loading());
        QVERIFY(widget.deviceError().isEmpty());
        QTRY_COMPARE(settings.pairedDevices().value(0).toMap().value("trusted"), QVariant(false));
        QCOMPARE(provider.objects.value(headset).value(device), pairedDevice(first, "Headphones"));

        provider.holdWrite = true;
        QVERIFY(settings.setDeviceTrusted(firstAddress, headsetAddress, true));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        settings.setDeviceAdapter(secondAddress);
        QVERIFY(providerBus.send(provider.heldWrite));
        QTRY_COMPARE(settings.pairedDevices().value(0).toMap().value("trusted"), QVariant(false));
        QTRY_COMPARE(widget.pairedDevices().value(0).toMap().value("trusted"), QVariant(true));
        QVERIFY(settings.deviceBusyAddress().isEmpty() && settings.deviceError().isEmpty());
        QCOMPARE(provider.writes, QStringList(3, "Trusted " + headset.path()));
    }

    void trustNeedsKnownAndConfirmedState()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[headset][device]["Trusted"] = "false";
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        const auto trusted = [&] { return reader.pairedDevices().value(0).toMap().value("trusted"); };
        QVERIFY(!trusted().isValid());
        QVERIFY(!reader.setDeviceTrusted(firstAddress, headsetAddress, true));
        provider.objects[headset][device]["Trusted"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Trusted", true}}));
        QTRY_COMPARE(trusted(), QVariant(true));
        QVERIFY(provider.writes.isEmpty());

        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.setDeviceTrusted(firstAddress, headsetAddress, false));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("denied"));
        QCOMPARE(trusted(), QVariant(true));
        provider.writeError.clear();
        provider.ignoreWrite = true;
        QVERIFY(reader.setDeviceTrusted(firstAddress, headsetAddress, false));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("confirm"));
        QCOMPARE(trusted(), QVariant(true));
        provider.objects[headset][device].remove("Trusted");
        QVERIFY(provider.announce(providerBus, headset, device, {}, {"Trusted"}));
        QTRY_VERIFY(!trusted().isValid());
        QVERIFY(!reader.setDeviceTrusted(firstAddress, headsetAddress, true));
        QCOMPARE(provider.writes, QStringList(2, "Trusted " + headset.path()));
    }

    void blockingPreservesTrustAndTheOtherPairing()
    {
        auto original = pairedDevice(first, "Headphones");
        original["Trusted"] = true;
        provider.objects[headset][device] = original;
        provider.objects[otherHeadset][device] = pairedDevice(second, "Headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient settings(clientBus), widget(clientBus);
        for (auto *reader : {&settings, &widget}) {
            reader->setDeviceAdapter(firstAddress);
            reader->setActive(true);
            QTRY_COMPARE(reader->pairedDevices().value(0).toMap().value("blocked"), QVariant(false));
        }
        QVERIFY(!settings.setDeviceBlocked(secondAddress, headsetAddress, true));
        QVERIFY(!settings.setDeviceBlocked(firstAddress, headsetAddress, false));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(settings.setDeviceBlocked(firstAddress, headsetAddress, true));
        QCOMPARE(settings.deviceAction(), "block");
        QCOMPARE(settings.deviceBusyAddress(), headsetAddress);
        QVERIFY(!settings.setDeviceBlocked(firstAddress, headsetAddress, true));
        QVERIFY(!settings.forgetDevice(firstAddress, headsetAddress));
        QTRY_VERIFY(settings.deviceBusyAddress().isEmpty() && !settings.loading());
        QVERIFY(settings.deviceError().isEmpty());
        QTRY_COMPARE(widget.pairedDevices().value(0).toMap().value("blocked"), QVariant(true));
        QVERIFY(!widget.setDeviceConnected(firstAddress, headsetAddress, true));
        QVERIFY(widget.pairedDevices().first().toMap().value("trusted").toBool());
        QCOMPARE(provider.objects.value(otherHeadset).value(device), pairedDevice(second, "Headphones"));
        QVERIFY(widget.setDeviceBlocked(firstAddress, headsetAddress, false));
        QCOMPARE(widget.deviceAction(), "unblock");
        QTRY_VERIFY(widget.deviceBusyAddress().isEmpty() && !widget.loading());
        QVERIFY(widget.deviceError().isEmpty());
        QTRY_COMPARE(settings.pairedDevices().value(0).toMap().value("blocked"), QVariant(false));
        QCOMPARE(provider.objects.value(headset).value(device), original);
        QCOMPARE(provider.writes, QStringList(2, "Blocked " + headset.path()));
    }

    void blockingRequiresKnownAndConfirmedState()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[headset][device]["Blocked"] = "false";
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        const auto blocked = [&] { return reader.pairedDevices().value(0).toMap().value("blocked"); };
        QVERIFY(!blocked().isValid());
        QVERIFY(!reader.setDeviceBlocked(firstAddress, headsetAddress, true));
        provider.objects[headset][device]["Blocked"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Blocked", true}}));
        QTRY_COMPARE(blocked(), QVariant(true));
        QVERIFY(provider.writes.isEmpty());

        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.setDeviceBlocked(firstAddress, headsetAddress, false));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("denied"));
        QCOMPARE(blocked(), QVariant(true));
        provider.writeError.clear();
        provider.ignoreWrite = true;
        QVERIFY(reader.setDeviceBlocked(firstAddress, headsetAddress, false));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("confirm"));
        QCOMPARE(blocked(), QVariant(true));
        provider.objects[headset][device].remove("Blocked");
        QVERIFY(provider.announce(providerBus, headset, device, {}, {"Blocked"}));
        QTRY_VERIFY(!blocked().isValid());
        QVERIFY(!reader.setDeviceBlocked(firstAddress, headsetAddress, false));
        QCOMPARE(provider.writes, QStringList(2, "Blocked " + headset.path()));
    }

    void inputKindFollowsDeviceMetadata()
    {
        auto &values = provider.objects[headset][device];
        values = pairedDevice(first, "Desk speaker");
        values["Connected"] = true;
        values["Icon"] = "input-keyboard";
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        const auto kind = [&] { return reader.pairedDevices().value(0).toMap().value("inputKind").toString(); };
        QTRY_COMPARE(kind(), "keyboard");
        const auto report = [&](const QString &field, const QVariant &value) {
            values[field] = value;
            return provider.announce(providerBus, headset, device, {{field, value}});
        };
        QVERIFY(report("Icon", "input-mouse"));
        QTRY_COMPARE(kind(), "mouse");
        values.remove("Icon");
        QVERIFY(report("Class", 0x0540u));
        QTRY_COMPARE(kind(), "keyboard");
        QVERIFY(report("Class", 0x0580u));
        QTRY_COMPARE(kind(), "mouse");
        values.remove("Class");
        QVERIFY(report("Appearance", QVariant::fromValue(quint16(0x03c1))));
        QTRY_COMPARE(kind(), "keyboard");
        QVERIFY(report("Appearance", QVariant::fromValue(quint16(0x03c2))));
        QTRY_COMPARE(kind(), "mouse");
        values.remove("Appearance");
        QVERIFY(report("UUIDs", QStringList{"00001812-0000-1000-8000-00805f9b34fb"}));
        QTRY_COMPARE(kind(), "input");
        values.remove("UUIDs");
        QVERIFY(provider.announce(providerBus, headset, device, {}, {"UUIDs"}));
        QTRY_COMPARE(kind(), "unknown");
        QVERIFY(report("Icon", "audio-headphones"));
        QTRY_VERIFY(kind().isEmpty());
        QVERIFY(provider.writes.isEmpty());
    }

    void manageOnlyTheSelectedPairing()
    {
        provider.objects[headset][device] = pairedDevice(first, "Desk headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "Travel headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(secondAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(!reader.adapters()[1].toMap().value("powered").toBool());
        QVERIFY(!reader.renameDevice(firstAddress, headsetAddress, "Wrong radio"));
        QVERIFY(!reader.forgetDevice(firstAddress, headsetAddress));
        QVERIFY(!reader.forgetDevice(secondAddress, "00:00:00:00:00:00"));
        const QString maxName(124, u'é');
        QVERIFY(reader.validDeviceName(maxName));
        for (const auto &name : {QString("   "), QString("Desk\nspeaker"), maxName + "x"}) {
            QVERIFY(!reader.validDeviceName(name));
            QVERIFY(!reader.renameDevice(secondAddress, headsetAddress, name));
        }
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(reader.renameDevice(secondAddress, headsetAddress, "  Café buds  "));
        QCOMPARE(reader.deviceAction(), "rename");
        QCOMPARE(reader.deviceBusyAddress(), headsetAddress);
        QVERIFY(!reader.forgetDevice(secondAddress, headsetAddress));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().isEmpty());
        QCOMPARE(reader.pairedDevices().first().toMap().value("name"), "Café buds");
        QCOMPARE(provider.objects[otherHeadset][device].value("Alias"), "Café buds");
        QVERIFY(reader.forgetDevice(secondAddress, headsetAddress));
        QCOMPARE(reader.deviceAction(), "forget");
        QVERIFY(!reader.forgetDevice(secondAddress, headsetAddress));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().isEmpty() && reader.deviceAction().isEmpty());
        QVERIFY(reader.pairedDevices().isEmpty());
        QVERIFY(!provider.objects.contains(otherHeadset));
        QCOMPARE(provider.objects.value(headset).value(device), pairedDevice(first, "Desk headphones"));
        QCOMPARE(provider.writes, QStringList({"Alias " + otherHeadset.path(),
                                               "RemoveDevice " + second.path() + " " + otherHeadset.path()}));
    }

    void deviceManagementRequiresConfirmation()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.renameDevice(firstAddress, headsetAddress, "Desk"));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("denied"));
        QVERIFY(reader.forgetDevice(firstAddress, headsetAddress));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("denied"));
        QCOMPARE(reader.pairedDevices().first().toMap().value("name"), "Headphones");
        provider.writeError.clear();
        provider.ignoreWrite = true;
        const auto initialReads = provider.reads;
        QVERIFY(reader.renameDevice(firstAddress, headsetAddress, "Desk"));
        QTRY_VERIFY(provider.reads > initialReads && !reader.loading());
        QCOMPARE(reader.deviceAction(), "rename");
        QCOMPARE(reader.pairedDevices().first().toMap().value("name"), "Headphones");
        provider.objects[headset][device]["Alias"] = "Desk";
        QVERIFY(provider.announce(providerBus, headset, device, {{"Alias", "Desk"}}));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().isEmpty());
        QCOMPARE(reader.pairedDevices().first().toMap().value("name"), "Desk");
        QVERIFY(reader.forgetDevice(firstAddress, headsetAddress));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && !reader.loading());
        QVERIFY(reader.deviceError().contains("confirm"));
        QCOMPARE(reader.pairedDevices().size(), 1);
        const auto reads = provider.reads;
        QVERIFY(reader.forgetDevice(firstAddress, headsetAddress));
        QTRY_VERIFY(provider.reads > reads && !reader.loading());
        QCOMPARE(reader.deviceAction(), "forget");
        provider.objects.remove(headset);
        QVERIFY(provider.presence(providerBus, headset, false, device));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && reader.pairedDevices().isEmpty());
        QVERIFY(reader.deviceError().isEmpty());
    }

    void staleRenameCannotFollowADevice()
    {
        provider.objects[headset][device] = pairedDevice(first, "Headphones");
        provider.objects[otherHeadset][device] = pairedDevice(second, "Travel headphones");
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        provider.holdWrite = provider.ignoreWrite = true;
        QVERIFY(reader.renameDevice(firstAddress, headsetAddress, "Desk"));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        reader.setDeviceAdapter(secondAddress);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(providerBus.send(provider.heldWrite));
        provider.objects[otherHeadset][device]["Alias"] = "USB headphones";
        QVERIFY(provider.announce(providerBus, otherHeadset, device, {{"Alias", "USB headphones"}}));
        QTRY_COMPARE(reader.pairedDevices().value(0).toMap().value("name"), "USB headphones");
        QVERIFY(reader.deviceBusyAddress().isEmpty() && reader.deviceError().isEmpty());
        reader.setDeviceAdapter(firstAddress);
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(reader.deviceBusyAddress().isEmpty() && reader.deviceError().isEmpty());
        provider.heldWrite = {};
        QVERIFY(reader.renameDevice(firstAddress, headsetAddress, "Desk"));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        provider.objects.remove(headset);
        QVERIFY(provider.presence(providerBus, headset, false, device));
        QTRY_VERIFY(reader.deviceBusyAddress().isEmpty() && reader.pairedDevices().isEmpty());
        QVERIFY(!reader.deviceError().isEmpty());
        QVERIFY(providerBus.send(provider.heldWrite));
        provider.objects[headset][device] = pairedDevice(first, "Re-paired");
        QVERIFY(provider.presence(providerBus, headset, true, device));
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QCOMPARE(reader.pairedDevices().first().toMap().value("name"), "Re-paired");
        QCOMPARE(provider.writes, QStringList(2, "Alias " + headset.path()));
    }

    void scanOnlyOnDemand()
    {
        auto visitor = pairedDevice(second, "Other radio");
        visitor["Paired"] = false;
        provider.objects[otherHeadset][device] = visitor;
        auto cached = visitor;
        cached["Adapter"] = QVariant::fromValue(first);
        cached["Address"] = "22:33:44:55:66:77";
        const QDBusObjectPath stale("/org/bluez/hci0/dev_22_33_44_55_66_77");
        provider.objects[stale][device] = cached;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(!reader.discoveryOpen() && reader.nearbyDevices().isEmpty());
        QVERIFY(!reader.startDiscovery(secondAddress));
        QVERIFY(!reader.pairDevice(firstAddress, headsetAddress));
        QVERIFY(provider.writes.isEmpty());
        QVERIFY(reader.startDiscovery(firstAddress));
        QVERIFY(!reader.startDiscovery(firstAddress));
        QTRY_COMPARE(provider.writes, QStringList{"StartDiscovery " + first.path()});
        QTRY_VERIFY(!reader.loading());
        QVERIFY(reader.nearbyDevices().isEmpty());
        visitor["Adapter"] = QVariant::fromValue(first);
        visitor["Alias"] = "Nearby keyboard";
        provider.objects[headset][device] = visitor;
        QVERIFY(provider.presence(providerBus, headset, true, device));
        QTRY_COMPARE(reader.nearbyDevices().size(), 1);
        QCOMPARE(reader.nearbyDevices().first().toMap().value("name"), "Nearby keyboard");
        QVERIFY(provider.announce(providerBus, stale, device, {{"RSSI", -60}}));
        QTRY_COMPARE(reader.nearbyDevices().size(), 2);
        provider.objects.remove(stale);
        QVERIFY(provider.presence(providerBus, stale, false, device));
        QTRY_COMPARE(reader.nearbyDevices().size(), 1);
        reader.stopDiscovery();
        reader.stopDiscovery();
        QTRY_COMPARE(provider.writes, QStringList({"StartDiscovery " + first.path(), "StopDiscovery " + first.path()}));
        QCOMPARE(provider.objects.value(first).value(adapter).value("Discoverable"), QVariant(false));
        QVERIFY(!reader.scanning() && reader.discoveryOpen());
        QVERIFY(!reader.pairDevice(secondAddress, headsetAddress));
        QVERIFY(!reader.setPowered(firstAddress, false));
        QCOMPARE(reader.nearbyDevices().size(), 1);
        provider.objects[headset][device]["Blocked"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Blocked", true}}));
        QTRY_VERIFY(reader.nearbyDevices().isEmpty());
        QVERIFY(!reader.pairDevice(firstAddress, headsetAddress));
        reader.closeDiscovery();
        QVERIFY(!reader.discoveryOpen());
    }

    void pairingNeedsConsentAndReadback()
    {
        auto visitor = pairedDevice(first, "Keyboard");
        visitor["Paired"] = false;
        visitor["RSSI"] = -47;
        provider.objects[headset][device] = visitor;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        QVERIFY(reader.startDiscovery(firstAddress));
        QTRY_COMPARE(reader.nearbyDevices().size(), 1);
        QVERIFY(reader.pairDevice(firstAddress, headsetAddress));
        QVERIFY(!reader.scanning());
        QVERIFY(!reader.pairDevice(firstAddress, headsetAddress));
        QTRY_COMPARE(provider.pairingRequest.path(), headset.path());
        QCOMPARE(provider.writes, QStringList({"StartDiscovery " + first.path(), "StopDiscovery " + first.path(),
                                               "RegisterAgent", "Pair " + headset.path()}));
        auto comparison = provider.compareCode(providerBus);
        QTRY_COMPARE(reader.pairingPrompt(), "confirm");
        QCOMPARE(reader.pairingCode(), "000041");
        QVERIFY(!comparison.isFinished());
        QVERIFY(reader.answerPairing(false, {}));
        QTRY_VERIFY(comparison.isFinished() && provider.agentPath.isEmpty());
        QCOMPARE(comparison.error().name(), "org.bluez.Error.Rejected");
        QVERIFY(reader.pairingCode().isEmpty() && !reader.discoveryError().isEmpty());
        QVERIFY(reader.pairedDevices().isEmpty());
        const auto oldRequest = provider.pairingRequest;
        provider.pairingRequest = {};
        QVERIFY(reader.pairDevice(firstAddress, headsetAddress));
        QTRY_COMPARE(provider.pairingRequest.path(), headset.path());
        QVERIFY(providerBus.send(oldRequest.createErrorReply("org.bluez.Error.AuthenticationRejected", "declined")));
        auto retry = provider.compareCode(providerBus);
        QTRY_COMPARE(reader.pairingPrompt(), "confirm");
        QVERIFY(reader.answerPairing(true, {}));
        QTRY_VERIFY(retry.isFinished());
        QVERIFY(!retry.isError());
        QVERIFY(providerBus.send(provider.pairingRequest.createReply()));
        QTRY_VERIFY(provider.agentPath.isEmpty() && !reader.loading());
        QVERIFY(reader.pairedDevices().isEmpty() && reader.discoveryOpen());
        provider.objects[headset][device]["Paired"] = true;
        QVERIFY(provider.announce(providerBus, headset, device, {{"Paired", true}}));
        QTRY_COMPARE(reader.pairedDevices().size(), 1);
        QVERIFY(!reader.discoveryOpen() && reader.nearbyDevices().isEmpty());
        QVERIFY(reader.pairingAddress().isEmpty() && reader.discoveryError().isEmpty());
        QCOMPARE(reader.pairedDevices().first().toMap().value("trusted"), QVariant(false));
        QVERIFY(!provider.writes.contains("Trusted " + headset.path()));
    }

    void discoveryAndPairingInterruption()
    {
        auto visitor = pairedDevice(first, "Keyboard");
        visitor["Paired"] = false;
        visitor["RSSI"] = -47;
        provider.objects[headset][device] = visitor;
        QVERIFY(providerBus.registerService(bluez));
        BluetoothClient reader(clientBus);
        reader.setDeviceAdapter(firstAddress);
        reader.setActive(true);
        QTRY_COMPARE(reader.adapters().size(), 2);
        provider.writeError = "org.bluez.Error.NotAuthorized";
        QVERIFY(reader.startDiscovery(firstAddress));
        QTRY_VERIFY(!reader.scanning());
        QVERIFY(!reader.discoveryError().isEmpty());
        reader.closeDiscovery();
        QCOMPARE(provider.writes.size(), 1);
        provider.writeError.clear();
        provider.holdWrite = true;
        QVERIFY(reader.startDiscovery(firstAddress));
        QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        reader.setDeviceAdapter(secondAddress);
        QVERIFY(reader.loading());
        QCOMPARE(provider.writes.last(), "StartDiscovery " + first.path());
        QVERIFY(providerBus.send(provider.heldWrite));
        QTRY_COMPARE(provider.writes.last(), "StopDiscovery " + first.path());
        QTRY_VERIFY(!reader.loading());
        QVERIFY(!reader.scanning() && !reader.discoveryOpen());
        QVERIFY(!reader.startDiscovery(secondAddress));
        reader.setDeviceAdapter(firstAddress);
        QTRY_VERIFY(!reader.loading());
        QVERIFY(reader.startDiscovery(firstAddress));
        QTRY_COMPARE(reader.nearbyDevices().size(), 1);
        QVERIFY(reader.pairDevice(firstAddress, headsetAddress));
        QTRY_COMPARE(provider.pairingRequest.path(), headset.path());
        auto comparison = provider.compareCode(providerBus);
        QTRY_COMPARE(reader.pairingPrompt(), "confirm");
        reader.setActive(false);
        QTRY_VERIFY(provider.agentPath.isEmpty() && comparison.isFinished());
        QVERIFY(comparison.isError());
        QVERIFY(provider.writes.contains("CancelPairing " + headset.path()));
        QVERIFY(reader.pairingCode().isEmpty() && reader.nearbyDevices().isEmpty());
        QVERIFY(!reader.answerPairing(true, {}));
    }

    void delayedScanOutlivesSettingsPage()
    {
        QVERIFY(providerBus.registerService(bluez));
        provider.holdWrite = true;
        {
            BluetoothClient settings(clientBus);
            settings.setDeviceAdapter(firstAddress);
            settings.setActive(true);
            QTRY_COMPARE(settings.adapters().size(), 2);
            QVERIFY(settings.startDiscovery(firstAddress));
            QTRY_COMPARE(provider.heldWrite.type(), QDBusMessage::ReplyMessage);
        }
        QCOMPARE(provider.writes, QStringList{"StartDiscovery " + first.path()});
        QVERIFY(providerBus.send(provider.heldWrite));
        QTRY_COMPARE(provider.writes, QStringList({"StartDiscovery " + first.path(), "StopDiscovery " + first.path()}));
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
