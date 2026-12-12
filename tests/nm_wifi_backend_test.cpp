#include "qml/HyprShelld/Client/nm_wifi_backend.h"

#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QTest>
#include <QUuid>

namespace {
const QString nm = QStringLiteral("org.freedesktop.NetworkManager");
const QString base = QStringLiteral("/org/freedesktop");
const QString root = base + QStringLiteral("/NetworkManager");
const QString device = root + QStringLiteral("/Devices/1");
const QString ap = root + QStringLiteral("/AccessPoint/1");
const QString activation = root + QStringLiteral("/ActiveConnection/12");
const QString profile = root + QStringLiteral("/Settings/7");
const QString deviceIface = nm + QStringLiteral(".Device");
const QString wireless = deviceIface + QStringLiteral(".Wireless");
const QString apIface = nm + QStringLiteral(".AccessPoint");
const QString profileIface = nm + QStringLiteral(".Settings.Connection");
const QString activeIface = nm + QStringLiteral(".Connection.Active");
const QString wlan = QStringLiteral("802-11-wireless");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString objectManager = QStringLiteral("org.freedesktop.DBus.ObjectManager");

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;
QVariant path(const QString &p) { return QVariant::fromValue(QDBusObjectPath(p)); }
QVariant list(const QList<QString> &p) {
    QList<QDBusObjectPath> paths;
    for (const auto &s : p) paths.append(QDBusObjectPath(s));
    return QVariant::fromValue(paths);
}

// All traffic is confined to the bus supplied by dbus-run-session.
class Provider final : public QDBusVirtualObject {
public:
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QUuid::createUuid().toString());
    Objects objects;
    Interfaces savedProfile;
    QStringList methods;
    Interfaces newSettings;
    QVariantMap options;
    QDBusMessage heldActivation;
    quint64 version = 7;
    bool refuseVersion = false;
    bool expectHidden = false;
    bool hold = false;
    bool deny = false;
    bool valid = true;
    Provider() {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        objects[QDBusObjectPath(root)] = {{nm, {{"Devices", list({device})}, {"WirelessEnabled", true}}}};
        objects[QDBusObjectPath(device)] = {{deviceIface, {{"DeviceType", uint(2)}, {"Managed", true},
            {"Interface", "wlan0"}, {"State", uint(30)}, {"AvailableConnections", list({})}}},
            {wireless, {{"AccessPoints", list({ap})}, {"ActiveAccessPoint", path("/")}, {"LastScan", qint64(1)}}}};
        objects[QDBusObjectPath(ap)] = {{apIface, {{"Ssid", QByteArray("Example")}, {"Flags", uint(1)},
            {"WpaFlags", uint(0)}, {"RsnFlags", uint(0x100)}, {"Mode", uint(2)}, {"Strength", uchar(90)}}}};
    }
    ~Provider() override {
        bus.unregisterService(nm);
        bus.unregisterObject(base, QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    bool start() {
        return bus.registerVirtualObject(base, this, QDBusConnection::SubPath) && bus.registerService(nm);
    }
    void update(const QString &object, const QString &interface, const QVariantMap &values) {
        objects[QDBusObjectPath(object)][interface].insert(values);
        auto message = QDBusMessage::createSignal(object, properties, "PropertiesChanged");
        message << interface << values << QStringList{};
        QVERIFY(bus.send(message));
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &sender) override {
        const auto m = msg.member();
        const auto args = msg.arguments();
        methods << m;
        if (m == u"GetManagedObjects") return sender.send(msg.createReply(QVariant::fromValue(objects)));
        if (m == u"GetSettings") return sender.send(msg.createReply(QVariant::fromValue(savedProfile)));
        if (deny) return sender.send(msg.createErrorReply(QDBusError::AccessDenied, "denied"));
        if (m == u"Set") {
            valid &= msg.path() == root && args[0].toString() == nm && args[1].toString() == "WirelessEnabled";
            update(root, nm, {{"WirelessEnabled", args[2].value<QDBusVariant>().variant().toBool()}});
            return sender.send(msg.createReply());
        }
        if (m == u"Get") {
            valid &= msg.path() == profile && args[1].toString() == "VersionId";
            return sender.send(msg.createReply(QVariant::fromValue(QDBusVariant(version))));
        }
        if (m == u"Delete") {
            valid &= msg.path() == profile;
            objects.remove(QDBusObjectPath(profile));
            auto removed = QDBusMessage::createSignal(base, objectManager, "InterfacesRemoved");
            removed << QDBusObjectPath(profile) << QStringList{profileIface};
            bus.send(removed);
            return sender.send(msg.createReply());
        }
        if (m == u"RequestScan" || m == u"Disconnect") return sender.send(msg.createReply());
        if (m == u"AddAndActivateConnection2") {
            valid &= msg.signature() == u"a{sa{sv}}ooa{sv}" && args.at(1).value<QDBusObjectPath>().path() == device
                && args.at(2).value<QDBusObjectPath>().path() == (expectHidden ? QStringLiteral("/") : ap);
            newSettings = qdbus_cast<Interfaces>(args.at(0));
            options = qdbus_cast<QVariantMap>(args.at(3));
            if (hold) { heldActivation = msg; return true; }
            return sender.send(msg.createReply(QVariantList{path(profile), path(activation), QVariantMap{}}));
        }
        if (m == u"ActivateConnection") {
            valid &= args.at(0).value<QDBusObjectPath>().path() == profile;
            return sender.send(msg.createReply(path(activation)));
        }
        if (m == u"DeactivateConnection") {
            valid &= args.at(0).value<QDBusObjectPath>().path() == activation;
            return sender.send(msg.createReply());
        }
        if (m == u"Update2") {
            valid &= msg.path() == profile && args.at(1).toUInt() == 1;
            const auto replacement = qdbus_cast<Interfaces>(args[0]);
            if (!replacement.isEmpty()) {
                if (refuseVersion || qdbus_cast<QVariantMap>(args[2]).value("version-id").toULongLong() != version)
                    return sender.send(msg.createErrorReply(nm + ".Settings.VersionIdMismatch", "stale"));
                savedProfile = replacement;
                ++version;
                bus.send(QDBusMessage::createSignal(profile, profileIface, "Updated"));
            }
            return sender.send(msg.createReply(QVariantMap{}));
        }
        valid = false;
        return sender.send(msg.createErrorReply(QDBusError::UnknownMethod, "unexpected"));
    }
    void complete() {
        update(device, deviceIface, {{"State", uint(70)}, {"ActiveConnection", path(activation)}});
        update(activation, activeIface, {{"State", uint(2)}});
        update(device, deviceIface, {{"State", uint(100)}});
        update(device, wireless, {{"ActiveAccessPoint", path(ap)}});
    }
};

class NmWifiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(!qgetenv("DBUS_SESSION_BUS_ADDRESS").isEmpty()); }
    void personalJoinsAndSavesOnlyOnSuccess() {
        Provider provider;
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.networks.size(), 1);
        QCOMPARE(backend.claimedInterfaces, QStringList{"wlan0"});
        const auto row = backend.networks.first().toMap();
        QCOMPARE(row.value("name"), "Example");
        QCOMPARE(row.value("security"), "personal");
        backend.join(device, row.value("id").toString(), "test-fixture-only");
        QTRY_VERIFY(provider.methods.contains("AddAndActivateConnection2"));
        QCOMPARE(provider.options.value("persist"), "volatile");
        QCOMPARE(provider.newSettings.value(wlan + "-security").value("psk"), "test-fixture-only");
        QVERIFY(!provider.newSettings.value("connection").value("permissions").toStringList().isEmpty());
        QVERIFY(backend.busy);
        provider.update(device, deviceIface, {{"State", uint(70)}, {"ActiveConnection", path(activation)}});
        QTRY_COMPARE(backend.status, QStringLiteral("Obtaining an address"));
        QVERIFY(!provider.methods.contains("Update2"));
        provider.complete();
        QTRY_VERIFY(!backend.busy);
        QTRY_VERIFY(backend.networks.first().toMap().value("connected").toBool());
        QVERIFY(provider.methods.contains("Update2"));
        QVERIFY(backend.error.isEmpty());
        backend.disconnectWifi(device);
        QTRY_VERIFY(provider.methods.contains("Disconnect"));
        provider.update(device, deviceIface, {{"State", uint(30)}});
        QTRY_VERIFY(!backend.busy);
        QVERIFY(provider.valid);
    }
    void openAndFailure() {
        Provider provider;
        provider.objects[QDBusObjectPath(ap)][apIface].insert({{"Flags", uint(0)}, {"RsnFlags", uint(0)}});
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.networks.size(), 1);
        const auto row = backend.networks.first().toMap();
        QCOMPARE(row.value("security"), "open");
        backend.join(device, row.value("id").toString(), {});
        QTRY_VERIFY(provider.methods.contains("AddAndActivateConnection2"));
        QVERIFY(!provider.newSettings.contains(wlan + "-security"));
        provider.update(activation, activeIface, {{"State", uint(4)}});
        QTRY_VERIFY(!backend.busy);
        QVERIFY(!backend.error.isEmpty());
        QVERIFY(!provider.methods.contains("Update2"));
    }
    void savedJoinAndOwnershipLoss() {
        Provider provider;
        provider.objects[QDBusObjectPath(device)][deviceIface]["AvailableConnections"] = list({profile});
        provider.savedProfile = {{wlan, {{"ssid", QByteArray("Example")}}}, {wlan + "-security", {{"key-mgmt", "wpa-psk"}}}};
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_VERIFY(!backend.networks.isEmpty() && backend.networks.first().toMap().value("saved").toBool());
        backend.join(device, backend.networks.first().toMap().value("id").toString(), {});
        QTRY_VERIFY(provider.methods.contains("ActivateConnection"));
        provider.complete();
        QTRY_VERIFY(!backend.busy);
        QVERIFY(!provider.methods.contains("Update2"));
        provider.update(device, deviceIface, {{"Managed", false}});
        QTRY_VERIFY(backend.claimedInterfaces.isEmpty());
        QVERIFY(backend.adapters.isEmpty());
        backend.disconnectWifi(device);
        QVERIFY(!backend.error.isEmpty());
        QVERIFY(!provider.methods.contains("Disconnect"));
        QVERIFY(provider.valid);
    }
    void cancellationTargetsOnlyOurActivation() {
        Provider provider;
        provider.hold = true;
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.networks.size(), 1);
        backend.join(device, backend.networks.first().toMap().value("id").toString(), "fixture-only");
        QTRY_VERIFY(provider.methods.contains("AddAndActivateConnection2"));
        backend.cancel();
        QVERIFY(backend.busy);
        QVERIFY(provider.bus.send(provider.heldActivation.createReply(QVariantList{path(profile), path(activation), QVariantMap{}})));
        QTRY_VERIFY(!backend.busy);
        QVERIFY(provider.methods.contains("DeactivateConnection"));
        QVERIFY(!provider.methods.contains("Disconnect"));
        QVERIFY(!provider.methods.contains("Update2"));
        QVERIFY(provider.valid);
    }
    void dismissalWhileActivationReplyIsPending() {
        Provider provider;
        provider.hold = true;
        QVERIFY(provider.start());
        {
            HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
            QTRY_COMPARE(backend.networks.size(), 1);
            backend.join(device, backend.networks.first().toMap().value("id").toString(), "fixture-only");
            QTRY_VERIFY(provider.methods.contains("AddAndActivateConnection2"));
        }
        QVERIFY(provider.bus.send(provider.heldActivation.createReply(QVariantList{path(profile), path(activation), QVariantMap{}})));
        QTRY_VERIFY(provider.methods.contains("DeactivateConnection"));
        QVERIFY(!provider.methods.contains("Disconnect"));
        QVERIFY(provider.valid);
    }
    void standaloneWhenNmIsAbsent() {
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QVERIFY(backend.ownershipKnown);
        QVERIFY(backend.claimedInterfaces.isEmpty());
    }
    void scanCompletesOnLastScanAndReportsDenial() {
        Provider provider;
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.networks.size(), 1);
        backend.scan(device);
        QTRY_VERIFY(provider.methods.contains("RequestScan"));
        QVERIFY(backend.busy);
        provider.update(device, wireless, {{"LastScan", qint64(1002)}});
        QTRY_VERIFY(!backend.busy);
        QVERIFY(backend.error.isEmpty());
        provider.deny = true;
        backend.scan(device);
        QTRY_VERIFY(!backend.busy);
        QVERIFY(backend.error.contains("denied"));
    }
    void multipleOwnersAndRadioToggle() {
        Provider provider;
        const auto wired = root + "/Devices/2", other = root + "/Devices/3";
        provider.objects[QDBusObjectPath(wired)] = {{deviceIface, {{"DeviceType",uint(1)}, {"Managed",true},
            {"Interface","eth0"}, {"State",uint(30)}}}, {deviceIface + ".Wired", {{"Carrier",true}}}};
        provider.objects[QDBusObjectPath(other)] = {{deviceIface, {{"DeviceType",uint(2)}, {"Managed",false}, {"Interface","wlan9"}}}};
        provider.objects[QDBusObjectPath(root)][nm]["Devices"] = list({device,wired,other});
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.radios.size(),1);
        QVERIFY(!backend.radios.first().toMap().value("canToggle").toBool());
        backend.setRadioEnabled(root,false);
        QVERIFY(!provider.methods.contains("Set"));
        QVERIFY(backend.claimedInterfaces.contains("eth0"));
        QCOMPARE(backend.wired.size(),1);
        provider.update(root,nm,{{"Devices",list({device,wired})}});
        QTRY_VERIFY(backend.radios.first().toMap().value("canToggle").toBool());
        backend.setRadioEnabled(root,false);
        QTRY_VERIFY(!backend.busy && !backend.radios.first().toMap().value("enabled").toBool());
        backend.setRadioEnabled(root,true);
        QTRY_VERIFY(!backend.busy && backend.radios.first().toMap().value("enabled").toBool());
        provider.update(root,nm,{{"WirelessHardwareEnabled",false}});
        QTRY_VERIFY(!backend.radios.first().toMap().value("canToggle").toBool());
        QVERIFY(provider.valid);
    }
    void offlineProfileEdits() {
        Provider provider;
        provider.objects[QDBusObjectPath(profile)] = {{profileIface, {{"VersionId",quint64(7)}}}};
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        provider.savedProfile = {{"connection", {{"uuid",id},{"type",wlan},{"id","Offline SSID"},{"zone","work"}}},
            {wlan, {{"ssid",QByteArray("Offline SSID")}}},{wlan+"-security",{{"key-mgmt","wpa-psk"}}}};
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.savedNetworks.size(),1);
        QCOMPARE(backend.savedNetworks.first().toMap().value("id"),id);
        backend.setAutoConnect(id,false);
        QTRY_VERIFY(!backend.busy && backend.savedNetworks.size()==1 && !backend.savedNetworks.first().toMap().value("autoConnect").toBool());
        QCOMPARE(provider.savedProfile["connection"].value("zone"),"work");
        QVERIFY(!provider.methods.contains("GetSecrets"));
        provider.refuseVersion = true;
        backend.setAutoConnect(id,true);
        QTRY_VERIFY(!backend.busy && !backend.error.isEmpty());
        QCOMPARE(provider.savedProfile["connection"].value("autoconnect"),false);
        backend.forgetNetwork("other");
        QVERIFY(!provider.methods.contains("Delete"));
        backend.forgetNetwork(id);
        QTRY_VERIFY(!backend.busy && backend.savedNetworks.isEmpty());
        QVERIFY(provider.valid);
    }
    void hiddenProfileWaitsForSuccessfulConnection() {
        Provider provider;
        provider.expectHidden = true;
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_COMPARE(backend.adapters.size(),1);
        backend.joinHidden(device,"Private","personal",{});
        QVERIFY(!backend.error.isEmpty());
        QVERIFY(!provider.methods.contains("AddAndActivateConnection2"));
        backend.joinHidden(device,"Private","personal","fixture-pass");
        QTRY_VERIFY(provider.methods.contains("AddAndActivateConnection2"));
        QVERIFY(provider.newSettings[wlan].value("hidden").toBool());
        QCOMPARE(provider.newSettings[wlan].value("ssid"),QByteArray("Private"));
        QCOMPARE(provider.options.value("persist"),"volatile");
        provider.update(activation,activeIface,{{"State",uint(4)}});
        QTRY_VERIFY(!backend.busy);
        QVERIFY(!provider.methods.contains("Update2"));
        QVERIFY(provider.valid);
    }
    void deniedInventoryCannotAuthorizeIwd() {
        Provider provider;
        provider.objects.clear();
        QVERIFY(provider.start());
        HyprShelld::NmWifiBackend backend(QDBusConnection::sessionBus());
        QTRY_VERIFY(provider.methods.contains("GetManagedObjects"));
        QVERIFY(!backend.ownershipKnown);
    }
};
} // namespace
QTEST_GUILESS_MAIN(NmWifiTest)
#include "nm_wifi_backend_test.moc"
