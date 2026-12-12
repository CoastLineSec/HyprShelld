#include "qml/HyprShelld/Client/iwd_wifi_backend.h"
#include "qml/HyprShelld/Client/wifi_client.h"

#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDir>
#include <QDBusPendingCallWatcher>
#include <QDBusVirtualObject>
#include <QTest>
#include <QTemporaryDir>
#include <algorithm>

namespace {
const QString iwd = QStringLiteral("net.connman.iwd");
const QString station = QStringLiteral("/net/connman/iwd/0/6");
const QString personal = station + QStringLiteral("/test_psk");
const QString open = station + QStringLiteral("/test_open");
const QString manager = QStringLiteral("/net/connman/iwd");
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;
QVariant path(const QString &id) { return QVariant::fromValue(QDBusObjectPath(id)); }

struct Measurement { QDBusObjectPath object; qint16 strength; };
QDBusArgument &operator<<(QDBusArgument &arg, const Measurement &value)
{
    arg.beginStructure();
    arg << value.object << value.strength;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, Measurement &value)
{
    arg.beginStructure();
    arg >> value.object >> value.strength;
    arg.endStructure();
    return arg;
}
}

class IwdFixture final : public QDBusVirtualObject {
public:
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("iwd-test-provider"));
    Objects objects;
    int scans = 0, disconnects = 0, unregisters = 0;
    bool registrationConflict = false;
    QString administrativeState = QStringLiteral("configuring");
    QString addressState = QStringLiteral("off");
    QString agentOwner, agentPath, connected;
    bool defer = false, deferCancelQuery = false;
    QDBusMessage pending, cancelQuery;
    IwdFixture()
    {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        qDBusRegisterMetaType<Measurement>();
        qDBusRegisterMetaType<QList<Measurement>>();
        objects[QDBusObjectPath(station)] = {{iwd + ".Station", {{"State","disconnected"}}},
                                            {iwd + ".Device", {{"Name","wlan-test"},{"Powered",true}}}};
        for (const auto &id : {personal, open})
            objects[QDBusObjectPath(id)] = {{iwd + ".Network", {{"Device",path(station)}, {"Name","Test"},
                                                            {"Type",id == personal ? "psk" : "open"}}}};
    }
    ~IwdFixture() override
    {
        bus.unregisterService("org.freedesktop.network1");
        bus.unregisterService(iwd);
        bus.unregisterObject("/", QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    bool start() { return bus.registerVirtualObject("/", this, QDBusConnection::SubPath) && bus.registerService(iwd); }
    QString introspect(const QString &) const override { return {}; }

    void setConnection(const QString &id, bool connecting = false)
    {
        connected = id;
        auto &props = objects[QDBusObjectPath(station)][iwd + ".Station"];
        if (id.isEmpty()) {
            props.remove("ConnectedNetwork");
            props["State"] = "disconnected";
        } else {
            props["ConnectedNetwork"] = path(id);
            props["State"] = connecting ? "connecting" : "connected";
        }
        auto signal = QDBusMessage::createSignal(station, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        signal << iwd + ".Station" << props << QStringList{};
        QVERIFY(bus.send(signal));
    }

    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &sender) override
    {
        if (msg.member() == u"GetLinkByName")
            return sender.send(msg.createReply({6, path("/org/freedesktop/network1/link/_6")}));
        if (msg.member() == u"GetAll" && msg.path() == u"/org/freedesktop/network1/link/_6") {
            const QVariantMap props{{"AdministrativeState",administrativeState}, {"AddressState",addressState}};
            return sender.send(msg.createReply(props));
        }
        if (msg.member() == u"GetManagedObjects") return sender.send(msg.createReply(QVariant::fromValue(objects)));
        if (msg.member() == u"GetOrderedNetworks") {
            QList<Measurement> values{{QDBusObjectPath(personal), -5525}, {QDBusObjectPath(open), -7040}};
            return sender.send(msg.createReply(QVariant::fromValue(values)));
        }
        if (msg.member() == u"Scan") {
            ++scans;
        } else if (msg.member() == u"RegisterAgent") {
            if (registrationConflict) return sender.send(msg.createErrorReply(iwd + ".Error.AlreadyExists", "Agent in use"));
            agentPath = msg.arguments().first().value<QDBusObjectPath>().path();
            agentOwner = msg.service();
        } else if (msg.member() == u"UnregisterAgent") {
            ++unregisters;
            agentPath.clear();
        } else if (msg.member() == u"Connect") {
            if (defer) {
                pending = msg;
                setConnection(msg.path(), true);
                return true;
            }
            setConnection(msg.path());
        } else if (msg.member() == u"Disconnect") {
            ++disconnects;
            setConnection({});
            if (pending.type() == QDBusMessage::MethodCallMessage) {
                sender.send(pending.createErrorReply(iwd + ".Error.Aborted", "Cancelled"));
                pending = {};
            }
        } else if (msg.member() == u"Get" && msg.arguments().last() == QStringLiteral("ConnectedNetwork") && !connected.isEmpty()) {
            if (deferCancelQuery) {
                cancelQuery = msg;
                return true;
            }
            return sender.send(msg.createReply(QVariant::fromValue(QDBusVariant(path(connected)))));
        } else {
            return sender.send(msg.createErrorReply(QDBusError::UnknownMethod, "Unexpected method"));
        }
        return sender.send(msg.createReply());
    }
};

class IwdWifiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        const auto address = qgetenv("DBUS_SESSION_BUS_ADDRESS");
        QVERIFY(!address.isEmpty());
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", address);
    }
    void joinsAndScopesAgent();
    void progressAndRegistrationConflict();
    void closesMidJoinAndReleasesAdapter();
};

void IwdWifiTest::joinsAndScopesAgent()
{
    IwdFixture provider;
    QVERIFY(provider.start());
    const auto client = QDBusConnection::sessionBus();
    provider.objects[QDBusObjectPath(personal)][iwd + ".Network"]["Name"] = QStringLiteral("Work\n\u202eWi-Fi");
    HyprShelld::IwdWifiBackend backend(client);
    QTRY_COMPARE(backend.networks.size(), 2);
    QTRY_VERIFY(backend.networks.first().toMap().value("strength").toInt() > 0);
    QVERIFY(std::ranges::any_of(backend.networks, [](const QVariant &row) {
        return row.toMap().value("name") == QStringLiteral("Work Wi-Fi");
    }));
    backend.setExcludedInterfaces({"*"});
    QVERIFY(backend.adapters.isEmpty());
    backend.scan(station);
    QVERIFY(!backend.error.isEmpty());
    QCOMPARE(provider.scans, 0);
    backend.setExcludedInterfaces({});
    backend.scan(station);
    QTRY_COMPARE(provider.scans, 1);
    QTRY_VERIFY(!backend.busy);

    backend.join(station, open, {});
    QTRY_COMPARE(provider.connected, open);
    QTRY_VERIFY(!backend.busy);
    QTRY_VERIFY(backend.adapters.first().toMap().value("connected").toBool());

    provider.defer = true;
    backend.join(station, personal, QStringLiteral("fixture-passphrase"));
    QTRY_COMPARE(provider.connected, personal);
    QVERIFY(!provider.agentPath.isEmpty());
    auto ask = [&](const QDBusConnection &bus, const QString &id) {
        auto msg = QDBusMessage::createMethodCall(provider.agentOwner, provider.agentPath, iwd + ".Agent", "RequestPassphrase");
        msg << path(id);
        return QDBusPendingCallWatcher(bus.asyncCall(msg, 2000));
    };
    const auto other = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "other-iwd-client");
    auto wrongSender = ask(other, personal);
    QTRY_VERIFY(wrongSender.isFinished());
    QVERIFY(wrongSender.isError());
    QDBusConnection::disconnectFromBus(other.name());
    auto wrongNetwork = ask(provider.bus, open);
    QTRY_VERIFY(wrongNetwork.isFinished());
    QVERIFY(wrongNetwork.isError());
    auto right = ask(provider.bus, personal);
    QTRY_VERIFY(right.isFinished());
    QCOMPARE(right.reply().arguments().value(0).toString(), QStringLiteral("fixture-passphrase"));
    auto replay = ask(provider.bus, personal);
    QTRY_VERIFY(replay.isFinished());
    QVERIFY(replay.isError());

    QVERIFY(provider.bus.send(provider.pending.createErrorReply(iwd + ".Error.Failed", "Authentication failed")));
    provider.pending = {};
    provider.setConnection({});
    QTRY_VERIFY(!backend.busy);
    QVERIFY(!backend.error.isEmpty());
    QTRY_VERIFY(provider.agentPath.isEmpty());

    backend.join(station, personal, QStringLiteral("another-test-passphrase"));
    QTRY_COMPARE(provider.connected, personal);
    backend.cancel();
    QTRY_VERIFY(!backend.busy);
    QCOMPARE(provider.disconnects, 1);
    QVERIFY(backend.error.isEmpty());
    backend.join(station, personal, QStringLiteral("another-test-passphrase"));
    QTRY_COMPARE(provider.connected, personal);
    QVERIFY(provider.bus.send(provider.pending.createReply()));
    provider.pending = {};
    provider.setConnection(personal);
    QTRY_VERIFY(!backend.busy);
    QVERIFY(backend.error.isEmpty());
    backend.disconnectWifi(station);
    QTRY_VERIFY(!backend.busy);
    QCOMPARE(provider.disconnects, 2);
}

void IwdWifiTest::progressAndRegistrationConflict()
{
    IwdFixture provider;
    QVERIFY(provider.start());
    QVERIFY(provider.bus.registerService("org.freedesktop.network1"));
    HyprShelld::IwdWifiBackend backend(QDBusConnection::sessionBus());
    QTRY_COMPARE(backend.networks.size(), 2);
    backend.join(station, open, {});
    QTRY_COMPARE(provider.connected, open);
    QTRY_COMPARE(backend.adapters.first().toMap().value("state").toString(), QStringLiteral("Obtaining an address"));
    provider.administrativeState = QStringLiteral("configured");
    provider.addressState = QStringLiteral("routable");
    auto signal = QDBusMessage::createSignal("/org/freedesktop/network1/link/_6", "org.freedesktop.DBus.Properties", "PropertiesChanged");
    signal << QStringLiteral("org.freedesktop.network1.Link") << QVariantMap{{"AddressState",provider.addressState}} << QStringList{};
    QVERIFY(provider.bus.send(signal));
    QTRY_COMPARE(backend.adapters.first().toMap().value("state").toString(), QStringLiteral("Connected"));

    // iwd can join a pre-provisioned enterprise profile using its stored configuration.
    provider.objects[QDBusObjectPath(personal)][iwd + ".Network"]["Type"] = "8021x";
    provider.objects[QDBusObjectPath(personal)][iwd + ".Network"]["KnownNetwork"] = path("/net/connman/iwd/known");
    provider.setConnection(open);
    QTRY_VERIFY(std::ranges::any_of(backend.networks, [](const QVariant &row) {
        return row.toMap().value("security") == QStringLiteral("enterprise") && row.toMap().value("saved").toBool();
    }));
    backend.join(station, personal, {});
    QTRY_COMPARE(provider.connected, personal);
    QTRY_VERIFY(!backend.busy);
    QVERIFY(backend.error.isEmpty());
    QTRY_VERIFY(provider.agentPath.isEmpty());
    provider.setConnection(open);
    const int unregisters = provider.unregisters;
    provider.registrationConflict = true;
    backend.join(station, personal, QStringLiteral("unused-test-password"));
    QTRY_VERIFY(!backend.busy);
    QVERIFY(!backend.error.isEmpty());
    QCOMPARE(provider.connected, open);
    QCOMPARE(provider.unregisters, unregisters);
}

void IwdWifiTest::closesMidJoinAndReleasesAdapter()
{
    QTemporaryDir runtime;
    QVERIFY(runtime.isValid());
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    IwdFixture provider;
    QVERIFY(provider.start());
    QCOMPARE(QDBusConnection::systemBus().interface()->serviceOwner(iwd).value(), provider.bus.baseService());
    HyprShelld::WifiClient first, second;
    first.setActive(true);
    second.setActive(true);
    QTRY_COMPARE(first.networks().size(), 2);
    QTRY_COMPARE(second.networks().size(), 2);
    provider.defer = true;
    provider.deferCancelQuery = true;
    const QString adapter = QStringLiteral("iwd:") + station;
    first.join(adapter, QStringLiteral("iwd:") + personal, QStringLiteral("fixture-passphrase"));
    QTRY_COMPARE(provider.connected, personal);
    QVERIFY(first.busy());
    first.setActive(false);
    QTRY_COMPARE(provider.cancelQuery.type(), QDBusMessage::MethodCallMessage);
    second.join(adapter, QStringLiteral("iwd:") + open, {});
    QVERIFY(!second.error().isEmpty());
    QVERIFY(!second.busy());
    QCOMPARE(provider.connected, personal);
    QVERIFY(provider.bus.send(provider.cancelQuery.createReply(QVariant::fromValue(QDBusVariant(path(personal))))));
    QTRY_COMPARE(provider.disconnects, 1);
    QTRY_VERIFY(provider.agentPath.isEmpty());
    provider.defer = false;
    QTRY_VERIFY(QDir(runtime.path()).entryList({"hyprshelld-wifi-*.lock"}, QDir::Files).isEmpty());
    second.join(adapter, QStringLiteral("iwd:") + open, {});
    QVERIFY(second.error().isEmpty());
    QTRY_COMPARE(provider.connected, open);
    QTRY_VERIFY(!second.busy());
}

QTEST_GUILESS_MAIN(IwdWifiTest)
#include "iwd_wifi_backend_test.moc"
