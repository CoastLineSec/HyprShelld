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
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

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

    bool presence(const QDBusConnection &bus, const QDBusObjectPath &path, bool added)
    {
        auto message = QDBusMessage::createSignal("/", manager, added ? "InterfacesAdded" : "InterfacesRemoved");
        message << path;
        if (added) message << QVariant::fromValue(objects.value(path));
        else message << QStringList{adapter};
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
