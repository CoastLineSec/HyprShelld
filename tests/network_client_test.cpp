#include "qml/HyprShelld/Client/network_client.h"

#include "qml/HyprShelld/Client/network_portal_client.h"
#include <QDBusObjectPath>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QTest>

namespace {
const QString nm = QStringLiteral("org.freedesktop.NetworkManager");
const QString root = QStringLiteral("/org/freedesktop/NetworkManager");
const QString connection = root + QStringLiteral("/ActiveConnection/1");
const QString device = root + QStringLiteral("/Devices/1");
const QString ap = root + QStringLiteral("/AccessPoint/1");
const QString props = QStringLiteral("org.freedesktop.DBus.Properties");
const QString activeIface = nm + QStringLiteral(".Connection.Active");
const QString deviceIface = nm + QStringLiteral(".Device");
const QString wirelessIface = deviceIface + QStringLiteral(".Wireless");
const QString apIface = nm + QStringLiteral(".AccessPoint");

QVariant path(const QString &value) { return QVariant::fromValue(QDBusObjectPath(value)); }

class NetworkManagerFixture : public QDBusVirtualObject {
public:
    NetworkManagerFixture()
        : bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus,
              QStringLiteral("network-provider-%1").arg(++nextId)))
    {
        values[{root, nm}]["PrimaryConnection"] = path(connection);
        values[{root, nm}]["ActiveConnections"] = QVariant::fromValue(QList<QDBusObjectPath>{});
        auto &active = values[{connection, activeIface}];
        active["State"] = uint(2);
        active["Type"] = QStringLiteral("802-11-wireless");
        active["Id"] = QStringLiteral("My profile");
        active["Devices"] = QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(device)});
        values[{root, nm}]["ConnectivityCheckUri"] = QStringLiteral("http://probe.example.test/check");
        values[{device, deviceIface}]["Ip4Connectivity"] = 4u;
        values[{device, deviceIface}]["Ip6Connectivity"] = 1u;
        values[{device, deviceIface}]["Interface"] = QStringLiteral("wlan0");
        values[{device, wirelessIface}]["ActiveAccessPoint"] = path(ap);
        values[{ap, apIface}]["Ssid"] = QByteArray("Test Wi-Fi");
        values[{ap, apIface}]["Strength"] = QVariant::fromValue<uchar>(83);
    }
    ~NetworkManagerFixture() override
    {
        bus.unregisterService(nm);
        bus.unregisterObject(root, QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    bool start()
    {
        return bus.registerVirtualObject(root, this, QDBusConnection::SubPath) && bus.registerService(nm);
    }
    void update(const QString &object, const QString &iface, const QVariantMap &changed, const QStringList &invalidated = {})
    {
        values[{object, iface}].insert(changed);
        auto signal = QDBusMessage::createSignal(object, props, QStringLiteral("PropertiesChanged"));
        signal << iface << changed << invalidated;
        QVERIFY(bus.send(signal));
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &sender) override
    {
        if (message.interface() != props || message.member() != u"Get" || message.signature() != u"ss") {
            unexpected << message.member();
            return sender.send(message.createErrorReply(QDBusError::UnknownMethod, "Unexpected method"));
        }
        const auto args = message.arguments();
        const auto key = args.at(1).toString();
        const auto value = values.value({message.path(), args.at(0).toString()}).value(key);
        ++reads[key];
        if (!value.isValid()) {
            unexpected << key;
            return sender.send(message.createErrorReply(QDBusError::UnknownProperty, "Unexpected property"));
        }
        if (key == holdKey) {
            held = message;
            heldValue = value;
            return true;
        }
        return sendValue(message, value);
    }
    bool sendValue(const QDBusMessage &message, const QVariant &value)
    {
        return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(value))));
    }
    static inline int nextId = 0;
    QDBusConnection bus;
    QMap<QPair<QString, QString>, QVariantMap> values;
    QMap<QString, int> reads;
    QStringList unexpected;
    QString holdKey;
    QDBusMessage held;
    QVariant heldValue;
};

const QString iwd = QStringLiteral("net.connman.iwd");
const QString stationPath = QStringLiteral("/net/connman/iwd/0/1");
const QString iwdNetwork = stationPath + QStringLiteral("/network");
const QString iwdStation = iwd + QStringLiteral(".Station");
const QString iwdDevice = iwd + QStringLiteral(".Device");
const QString iwdNetworkIface = iwd + QStringLiteral(".Network");
const QString objectsInterface = QStringLiteral("org.freedesktop.DBus.ObjectManager");
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

class IwdFixture : public QDBusVirtualObject {
public:
    IwdFixture()
        : bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus,
              QStringLiteral("iwd-provider-%1").arg(++nextId)))
    {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        objects[QDBusObjectPath(stationPath)] = {
            {iwdStation, {{"State", "connected"}, {"ConnectedNetwork", path(iwdNetwork)}}},
            {iwdDevice, {{"Name", "wlan1"}}}
        };
        objects[QDBusObjectPath(iwdNetwork)] = {{iwdNetworkIface, {{"Name", "Local wireless"}}}};
        objects[QDBusObjectPath(stationPath + "/unrelated")] = {{iwdNetworkIface, {{"Name", "Other network"}}}};
    }
    ~IwdFixture() override
    {
        bus.unregisterService(iwd);
        bus.unregisterObject("/", QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    bool start()
    {
        return bus.registerVirtualObject("/", this, QDBusConnection::SubPath) && bus.registerService(iwd);
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &sender) override
    {
        if (msg.path() == u"/" && msg.member() == u"GetManagedObjects" && msg.interface() == objectsInterface) {
            ++discoveries;
            if (deny) return sender.send(msg.createErrorReply(QDBusError::AccessDenied, "Unavailable"));
            return sender.send(msg.createReply(QVariant::fromValue(objects)));
        }
        if (msg.interface() == props && msg.member() == u"Get" && msg.signature() == u"ss") {
            const auto args = msg.arguments();
            const auto value = objects.value(QDBusObjectPath(msg.path())).value(args[0].toString()).value(args[1].toString());
            if (msg.path().endsWith(u"/unrelated")) unexpected << msg.path();
            if (value.isValid()) return sender.send(msg.createReply(QVariant::fromValue(QDBusVariant(value))));
        }
        unexpected << msg.member();
        return sender.send(msg.createErrorReply(QDBusError::UnknownMethod, "Unexpected request"));
    }
    void setState(const QString &state)
    {
        objects[QDBusObjectPath(stationPath)][iwdStation]["State"] = state;
        auto signal = QDBusMessage::createSignal(stationPath, props, "PropertiesChanged");
        signal << iwdStation << QVariantMap{{"State", state}} << QStringList{};
        QVERIFY(bus.send(signal));
    }
    static inline int nextId = 0;
    QDBusConnection bus;
    Objects objects;
    bool deny = false;
    int discoveries = 0;
    QStringList unexpected;
};

class NetworkClientTest : public QObject {
    Q_OBJECT
private slots:
    void portalFollowsTheActiveLink() {
        NetworkManagerFixture provider;
        QVERIFY(provider.start());
        HyprShelld::NetworkClient client;
        HyprShelld::NetworkPortalClient portal;
        portal.setConnection(&client);
        client.setActive(true);
        QTRY_COMPARE(client.strength(), 83);
        QVERIFY(!portal.available());
        provider.update(device, deviceIface, {{"Ip4Connectivity", 2u}});
        QTRY_VERIFY(portal.available());
        provider.update(root, nm, {{"ConnectivityCheckUri", QStringLiteral("file:///path")}});
        QTRY_VERIFY(!portal.available());
        provider.update(root, nm, {{"ConnectivityCheckUri", QStringLiteral("http://probe.example.test/check")}});
        QTRY_VERIFY(portal.available());
        provider.update(device, deviceIface, {{"Ip6Connectivity", 4u}});
        QTRY_VERIFY(!portal.available());
        client.setActive(false);
        QVERIFY(!portal.available());
    }

    void initTestCase()
    {
        // Only the private test bus is reachable by the production client's systemBus().
        QVERIFY(!qgetenv("DBUS_SESSION_BUS_ADDRESS").isEmpty());
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS"));
    }
    void showsPrimaryConnectionAndTracksOnlyActiveDetails()
    {
        NetworkManagerFixture fixture;
        QVERIFY(fixture.start());
        HyprShelld::NetworkClient client;
        QCOMPARE(client.kind(), "unavailable");
        QVERIFY(fixture.reads.isEmpty());
        client.setActive(true);
        QTRY_COMPARE(client.strength(), 83);
        QTRY_COMPARE(client.connectionName(), "Test Wi-Fi");
        QCOMPARE(client.interfaceName(), "wlan0");
        QCOMPARE(client.kind(), "wifi");
        QCOMPARE(fixture.reads["Ip4Connectivity"], 1);
        QCOMPARE(fixture.reads["Ip6Connectivity"], 1);
        QVERIFY(!fixture.reads.contains("ConnectivityCheckUri"));
        QCOMPARE(fixture.reads.size(), 11);
        fixture.update(ap, apIface, {{"Strength", QVariant::fromValue<uchar>(61)}});
        QTRY_COMPARE(client.strength(), 61);
        QCOMPARE(fixture.reads["Strength"], 1);
        fixture.values[{ap, apIface}]["Strength"] = QVariant::fromValue<uchar>(59);
        fixture.update(ap, apIface, {}, {"Strength"});
        QTRY_COMPARE(client.strength(), 59);
        QCOMPARE(fixture.reads["Strength"], 2);
        fixture.update(device, wirelessIface, {{"ActiveAccessPoint", path("/")}});
        QTRY_COMPARE(client.connectionName(), "My profile");
        QCOMPARE(client.strength(), -1);
        const QString nextAp = root + "/AccessPoint/2";
        fixture.values[{nextAp, apIface}] = {{"Ssid", QByteArray("Guest\nWi-Fi")}, {"Strength", QVariant::fromValue<uchar>(72)}};
        fixture.update(device, wirelessIface, {{"ActiveAccessPoint", path(nextAp)}});
        QTRY_COMPARE(client.connectionName(), "Guest Wi-Fi");
        QTRY_COMPARE(client.strength(), 72);
        fixture.update(ap, apIface, {{"Strength", QVariant::fromValue<uchar>(99)}});
        fixture.update(connection, activeIface, {{"Type", "802-3-ethernet"}, {"Id", "Wired profile"}});
        fixture.update(device, deviceIface, {{"Interface", "enp1s0"}});
        QTRY_COMPARE(client.kind(), "ethernet");
        QTRY_COMPARE(client.interfaceName(), "enp1s0");
        QCOMPARE(client.connectionName(), "Wired profile");
        QCOMPARE(client.strength(), -1);
        fixture.update(connection, activeIface, {{"Type", "bridge"}});
        QTRY_COMPARE(client.kind(), "other");
        fixture.update(root, nm, {{"PrimaryConnection", path("/")}});
        QTRY_COMPARE(client.kind(), "disconnected");
        QVERIFY(client.connectionName().isEmpty());
        QVERIFY(client.interfaceName().isEmpty());
        QCOMPARE(client.strength(), -1);
        QVERIFY(fixture.unexpected.isEmpty());
    }
    void ownerLossInactiveAndReactivationClearStaleResults()
    {
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QCOMPARE(client.kind(), "unavailable");
        NetworkManagerFixture old;
        old.holdKey = "Ssid";
        QVERIFY(old.start());
        QTRY_VERIFY(old.heldValue.isValid());
        QCOMPARE(client.connectionName(), "My profile");
        QVERIFY(old.bus.unregisterService(nm));
        QTRY_COMPARE(client.kind(), "unavailable");
        QVERIFY(client.connectionName().isEmpty());
        NetworkManagerFixture replacement;
        replacement.values[{ap, apIface}]["Ssid"] = QByteArray("New network");
        QVERIFY(replacement.start());
        QTRY_COMPARE(client.connectionName(), "New network");
        QVERIFY(old.sendValue(old.held, old.heldValue));
        old.update(ap, apIface, {{"Ssid", QByteArray("Stale owner")}});
        replacement.update(ap, apIface, {{"Strength", QVariant::fromValue<uchar>(46)}});
        QTRY_COMPARE(client.strength(), 46);
        QCOMPARE(client.connectionName(), "New network");
        client.setActive(false);
        QCOMPARE(client.kind(), "unavailable");
        QVERIFY(client.connectionName().isEmpty());
        const auto reads = replacement.reads;
        replacement.update(root, nm, {{"PrimaryConnection", path("/")}});
        QCoreApplication::processEvents();
        QCOMPARE(replacement.reads, reads);
        client.setActive(true);
        QTRY_COMPARE(client.kind(), "disconnected");
        QVERIFY(old.unexpected.isEmpty());
        QVERIFY(replacement.unexpected.isEmpty());
    }
    void localOnlyLinkIsConnectedAndLoopbackAloneIsDisconnected()
    {
        NetworkManagerFixture fixture;
        const QString loopback = root + "/ActiveConnection/2";
        fixture.values[{loopback, activeIface}] = {{"State", uint(2)}, {"Type", "loopback"}};
        const auto paths = [&](bool withWireless) {
            QList<QDBusObjectPath> list{QDBusObjectPath(loopback)};
            if (withWireless) list.append(QDBusObjectPath(connection));
            return QVariant::fromValue(list);
        };
        fixture.values[{root, nm}] = {{"PrimaryConnection", path("/")}, {"ActiveConnections", paths(true)}};
        QVERIFY(fixture.start());
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QTRY_COMPARE(client.connectionName(), "Test Wi-Fi");
        QCOMPARE(client.kind(), "wifi");
        fixture.update(root, nm, {{"ActiveConnections", paths(false)}});
        QTRY_COMPARE(client.kind(), "disconnected");
        QCOMPARE(client.strength(), -1);
        fixture.update(root, nm, {{"PrimaryConnection", path(connection)}});
        QTRY_COMPARE(client.connectionName(), "Test Wi-Fi");
        QVERIFY(fixture.unexpected.isEmpty());
    }
    void iwdStationStateChangesAndManagerHandover()
    {
        IwdFixture wireless;
        QVERIFY(wireless.start());
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        QCOMPARE(client.kind(), "wifi");
        QCOMPARE(client.interfaceName(), "wlan1");
        QCOMPARE(client.strength(), -1);
        wireless.setState("disconnecting");
        QTRY_COMPARE(client.kind(), "disconnected");
        QVERIFY(client.connectionName().isEmpty());
        wireless.setState("roaming");
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        auto removal = QDBusMessage::createSignal("/", objectsInterface, "InterfacesRemoved");
        removal << QDBusObjectPath(stationPath) << QStringList{iwdStation};
        QVERIFY(wireless.bus.send(removal));
        QTRY_COMPARE(client.kind(), "disconnected");
        auto addition = QDBusMessage::createSignal("/", objectsInterface, "InterfacesAdded");
        addition << QDBusObjectPath(stationPath) << QVariant::fromValue(wireless.objects[QDBusObjectPath(stationPath)]);
        QVERIFY(wireless.bus.send(addition));
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        NetworkManagerFixture primary;
        QVERIFY(primary.start());
        QTRY_COMPARE(client.connectionName(), "Test Wi-Fi");
        wireless.setState("disconnected");
        primary.update(ap, apIface, {{"Strength", QVariant::fromValue<uchar>(77)}});
        QTRY_COMPARE(client.strength(), 77);
        QCOMPARE(client.connectionName(), "Test Wi-Fi");
        QVERIFY(primary.bus.unregisterService(nm));
        QTRY_COMPARE(client.kind(), "disconnected");
        QCOMPARE(wireless.discoveries, 2);
        wireless.setState("connected");
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        QVERIFY(wireless.bus.unregisterService(iwd));
        QTRY_COMPARE(client.kind(), "unavailable");
        QVERIFY(client.connectionName().isEmpty());
        QVERIFY(wireless.unexpected.isEmpty());
    }
    void standaloneNetworkWhenManagerHasNoActiveConnection()
    {
        NetworkManagerFixture manager;
        manager.values[{root, nm}]["PrimaryConnection"] = path("/");
        QVERIFY(manager.start());
        IwdFixture wireless;
        QVERIFY(wireless.start());
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        QCOMPARE(client.interfaceName(), "wlan1");
        manager.update(root, nm, {{"PrimaryConnection", path(connection)}});
        QTRY_COMPARE(client.connectionName(), "Test Wi-Fi");
        QCOMPARE(client.interfaceName(), "wlan0");
        manager.update(root, nm, {{"PrimaryConnection", path("/")}});
        QTRY_COMPARE(client.connectionName(), "Local wireless");
        wireless.setState("disconnected");
        QTRY_COMPARE(client.kind(), "disconnected");
        QVERIFY(manager.unexpected.isEmpty());
        QVERIFY(wireless.unexpected.isEmpty());
    }
    void iwdAccessDeniedIsUnavailable()
    {
        IwdFixture wireless;
        wireless.deny = true;
        QVERIFY(wireless.start());
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QTRY_COMPARE(wireless.discoveries, 1);
        QCOMPARE(client.kind(), "unavailable");
        QVERIFY(client.connectionName().isEmpty());
        QVERIFY(wireless.unexpected.isEmpty());
    }
    void signalOvertakesDelayedPropertyOnSameOwner()
    {
        NetworkManagerFixture fixture;
        fixture.holdKey = "Strength";
        QVERIFY(fixture.start());
        HyprShelld::NetworkClient client;
        client.setActive(true);
        QTRY_VERIFY(fixture.heldValue.isValid());
        fixture.update(ap, apIface, {{"Strength", QVariant::fromValue<uchar>(50)}});
        QTRY_COMPARE(client.strength(), 50);
        QVERIFY(fixture.sendValue(fixture.held, fixture.heldValue));
        fixture.update(ap, apIface, {{"Ssid", QByteArray("After reply")}});
        QTRY_COMPARE(client.connectionName(), "After reply");
        QCOMPARE(client.strength(), 50);
        fixture.update(connection, activeIface, {{"State", uint(3)}});
        QTRY_COMPARE(client.kind(), "disconnected");
        QVERIFY(client.connectionName().isEmpty());
        QVERIFY(fixture.unexpected.isEmpty());
    }
};
} // namespace

QTEST_GUILESS_MAIN(NetworkClientTest)
#include "network_client_test.moc"
