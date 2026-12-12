#include "qml/HyprShelld/Client/firewall_client.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QTest>

#include <algorithm>

using HyprShelld::FirewallClient;

namespace {
const QString firewall = QStringLiteral("org.fedoraproject.FirewallD1");
const QString path = QStringLiteral("/org/fedoraproject/FirewallD1");
const QString polkit = QStringLiteral("org.freedesktop.PolicyKit1");
const QString authority = QStringLiteral("/org/freedesktop/PolicyKit1/Authority");
const QString settings = path + QStringLiteral("/config");
const QString configZone = firewall + QStringLiteral(".config.zone");
const QStringList zoneNames{"hyprshelld", "public", "work"};
const QStringList allServices{"dhcpv6-client", "http", "https", "mdns", "ssh"};
using Bindings = QMap<QString, QStringList>;
using ZoneBindings = QMap<QString, Bindings>;

class FirewallFixture final : public QDBusVirtualObject {
public:
    QDBusConnection bus = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus, QStringLiteral("fake-firewalld-%1").arg(++sequence));
    QString defaultZone = QStringLiteral("public");
    QMap<QString, QStringList> saved{
        {"hyprshelld", {"dhcpv6-client"}}, {"public", {"dhcpv6-client", "ssh"}}, {"work", {}}};
    QMap<QString, QStringList> runtime = saved;
    ZoneBindings bindings{{"work", {{"interfaces", {"eth0"}}, {"sources", {"192.0.2.0/24"}}}}};
    QStringList mutations, unexpected;
    QList<uint> authFlags;
    bool authorize = true, refuseSavedWrite = false, panic = false;
    QString daemonState{"RUNNING"};
    int firewallReads = 0;
    static inline int sequence = 0;

    FirewallFixture()
    {
        qDBusRegisterMetaType<Bindings>();
        qDBusRegisterMetaType<ZoneBindings>();
    }
    ~FirewallFixture() override
    {
        bus.unregisterService(firewall);
        bus.unregisterService(polkit);
        bus.unregisterObject(path, QDBusConnection::UnregisterTree);
        bus.unregisterObject(authority);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    bool start()
    {
        return bus.registerVirtualObject(path, this, QDBusConnection::SubPath)
            && bus.registerVirtualObject(authority, this) && bus.registerService(polkit)
            && bus.registerService(firewall);
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &connection) override
    {
        const QString method = call.member();
        const auto args = call.arguments();
        auto reply = [&](const QVariant &value) { return connection.send(call.createReply(value)); };
        if (call.path() == authority && method == "CheckAuthorization"
            && call.signature() == "(sa{sv})sa{ss}us") {
            const auto flags = args[3].toUInt();
            authFlags << flags;
            const auto subject = args[0].value<QDBusArgument>();
            QString kind;
            QVariantMap details;
            subject.beginStructure();
            subject >> kind >> details;
            subject.endStructure();
            if (kind != "system-bus-name" || details.value("name") != call.service()
                || !args[1].toString().startsWith(firewall) || flags > 1)
                unexpected << "Invalid authorization subject, action or flags";
            QDBusArgument result;
            result.beginStructure();
            result << authorize << !authorize << QMap<QString, QString>{};
            result.endStructure();
            return reply(QVariant::fromValue(result));
        }
        if (call.path() == path && call.interface() == "org.freedesktop.DBus.Properties"
            && method == "Get" && args == QVariantList{firewall, "state"})
            return reply(QVariant::fromValue(QDBusVariant(daemonState)));
        if (call.interface() == firewall && call.path() == path) {
            ++firewallReads;
            if (method == "queryPanicMode" && args.isEmpty()) return reply(panic);
            if (method == "getDefaultZone" && args.isEmpty()) return reply(defaultZone);
            if (method == "listServices" && args.isEmpty()) return reply(allServices);
            if (method == "setDefaultZone" && args.size() == 1 && zoneNames.contains(args[0].toString())) {
                defaultZone = args[0].toString();
                runtime = saved; // firewalld reloads when applying a new default.
                mutations << method;
                return connection.send(call.createReply());
            }
        }
        if (call.interface() == firewall + ".zone" && call.path() == path) {
            ++firewallReads;
            if (method == "getZones" && args.isEmpty()) return reply(zoneNames);
            if (method == "getActiveZones" && args.isEmpty()) return reply(QVariant::fromValue(bindings));
            if (method == "getServices" && args.size() == 1 && zoneNames.contains(args[0].toString()))
                return reply(runtime.value(args[0].toString()));
            if ((method == "addService" && call.signature() == "ssi" && args[2].toInt() == 0)
                || (method == "removeService" && call.signature() == "ss")) {
                QString zone = args[0].toString();
                QString service = args[1].toString();
                if (zoneNames.contains(zone) && allServices.contains(service)) {
                    mutations << "runtime." + method;
                    if (method == "addService") runtime[zone] << service;
                    else runtime[zone].removeAll(service);
                    return reply(zone);
                }
            }
        }
        if (call.interface() == firewall + ".config" && call.path() == settings
            && method == "getZoneByName" && args.size() == 1 && zoneNames.contains(args[0].toString())) {
            ++firewallReads;
            return reply(QVariant::fromValue(QDBusObjectPath(settings + "/zone/"
                + QString::number(zoneNames.indexOf(args[0].toString())))));
        }
        if (call.interface() == configZone && call.path().startsWith(settings + "/zone/")) {
            ++firewallReads;
            const QString zone = zoneNames.value(call.path().section('/', -1).toInt());
            if (method == "getServices" && args.isEmpty()) return reply(saved.value(zone));
            if ((method == "addService" || method == "removeService") && args.size() == 1
                && allServices.contains(args[0].toString())) {
                mutations << "saved." + method;
                if (refuseSavedWrite)
                    return connection.send(call.createErrorReply(QDBusError::AccessDenied, "Denied"));
                if (method == "addService") saved[zone] << args[0].toString();
                else saved[zone].removeAll(args[0].toString());
                return connection.send(call.createReply());
            }
        }
        unexpected << call.path() + " " + call.interface() + "." + method + " " + call.signature();
        return connection.send(call.createErrorReply(QDBusError::UnknownMethod, "Unexpected fixture call"));
    }
};
} // namespace

class FirewallTest final : public QObject {
    Q_OBJECT
private slots:
    void providerAppearsAndLeaves()
    {
        FirewallFixture server;
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "unavailable");
        QVERIFY(server.start());
        QTRY_COMPARE(client.state(), "ready");
        QCOMPARE(client.defaultZone(), "public");
        QCOMPARE(client.selectedZone(), "public");
        QVERIFY(client.availableServices().contains("http"));
        QVERIFY(client.runtimeServices().contains("ssh"));
        QVERIFY(client.permanentServices().contains("ssh"));
        auto rows = client.zones();
        auto it = std::find_if(rows.cbegin(), rows.cend(),
            [](const QVariant &row) { return row.toMap().value("name") == "work"; });
        QVERIFY(it != rows.cend());
        QCOMPARE(it->toMap().value("interfaces").toStringList(), QStringList{"eth0"});
        QCOMPARE(it->toMap().value("sources").toStringList(), QStringList{"192.0.2.0/24"});
        QVERIFY(server.mutations.isEmpty());
        QVERIFY(!server.authFlags.contains(1));
        QVERIFY(server.bus.unregisterService(firewall));
        QTRY_COMPARE(client.state(), "unavailable");
        QVERIFY(client.runtimeServices().isEmpty());
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }

    void changesOnlySelectedRuleAndRestoresSavedState()
    {
        FirewallFixture server;
        server.runtime["public"] << "mdns";
        QVERIFY(server.start());
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "ready");
        client.setSelectedZone("work");
        QTRY_VERIFY(!client.busy() && client.runtimeServices().isEmpty());
        client.setServiceAllowed("work", "http", true);
        QTRY_VERIFY(!client.busy() && client.permanentServices().contains("http"));
        QVERIFY(client.runtimeServices().contains("http"));
        QCOMPARE(server.saved["work"], QStringList{"http"});
        QCOMPARE(server.runtime["work"], QStringList{"http"});
        QVERIFY(server.runtime["public"].contains("mdns"));
        QVERIFY(!server.saved["public"].contains("mdns"));
        QVERIFY(server.bus.unregisterService(firewall));
        QTRY_COMPARE(client.state(), "unavailable");
        server.runtime = server.saved;
        QVERIFY(server.bus.registerService(firewall));
        QTRY_COMPARE(client.state(), "ready");
        client.setSelectedZone("work");
        QTRY_VERIFY(!client.busy() && client.runtimeServices().contains("http"));
        client.setServiceAllowed("work", "http", false);
        QTRY_VERIFY(!client.busy() && !client.permanentServices().contains("http"));
        QVERIFY(!client.runtimeServices().contains("http"));
        QVERIFY(server.saved["work"].isEmpty());
        QVERIFY(server.runtime["work"].isEmpty());
        QCOMPARE(server.mutations.size(), 4);
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }

    void explicitChoiceChangesDefault()
    {
        FirewallFixture server;
        QVERIFY(server.start());
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "ready");
        client.setSelectedZone("hyprshelld");
        QTRY_VERIFY(!client.busy() && client.runtimeServices() == QStringList{"dhcpv6-client"});
        QVERIFY(server.mutations.isEmpty());
        client.setDefaultZone("hyprshelld");
        QTRY_VERIFY(!client.busy() && client.defaultZone() == "hyprshelld");
        QCOMPARE(server.mutations, QStringList{"setDefaultZone"});
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }

    void lockedReadsStayQuiet()
    {
        FirewallFixture server;
        server.authorize = false;
        QVERIFY(server.start());
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "locked");
        QVERIFY(!server.authFlags.isEmpty());
        QVERIFY(!server.authFlags.contains(1));
        QCOMPARE(server.firewallReads, 0);
        server.authorize = true;
        client.unlock();
        QTRY_COMPARE(client.state(), "ready");
        QVERIFY(server.authFlags.contains(1));
        QVERIFY(server.mutations.isEmpty());
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }

    void failedOrPanicProviderCannotChangePolicy_data()
    {
        QTest::addColumn<bool>("panic");
        QTest::newRow("daemon failure") << false;
        QTest::newRow("panic mode") << true;
    }

    void failedOrPanicProviderCannotChangePolicy()
    {
        QFETCH(bool, panic);
        FirewallFixture server;
        server.panic = panic;
        if (!panic) server.daemonState = "FAILED";
        QVERIFY(server.start());
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "error");
        client.setServiceAllowed("public", "http", true);
        client.setDefaultZone("hyprshelld");
        QVERIFY(!client.busy());
        QVERIFY(server.mutations.isEmpty());
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }

    void partialFailureCanBeRetried()
    {
        FirewallFixture server;
        QVERIFY(server.start());
        FirewallClient client(QDBusConnection::sessionBus());
        client.setActive(true);
        QTRY_COMPARE(client.state(), "ready");
        server.refuseSavedWrite = true;
        client.setServiceAllowed("public", "http", true);
        QTRY_VERIFY(!client.busy() && !client.errorMessage().isEmpty());
        QVERIFY(!server.saved["public"].contains("http"));
        QCOMPARE(client.runtimeServices().contains("http"), server.runtime["public"].contains("http"));
        QCOMPARE(client.permanentServices().contains("http"), server.saved["public"].contains("http"));
        QVERIFY(server.runtime["public"].contains("ssh"));
        server.refuseSavedWrite = false;
        client.setServiceAllowed("public", "http", true);
        QTRY_VERIFY(!client.busy() && client.permanentServices().contains("http"));
        QVERIFY(client.runtimeServices().contains("http"));
        QCOMPARE(server.runtime["public"].count("http"), 1);
        QCOMPARE(server.saved["public"].count("http"), 1);
        QVERIFY2(server.unexpected.isEmpty(), qPrintable(server.unexpected.join('\n')));
    }
};

QTEST_GUILESS_MAIN(FirewallTest)
#include "firewall_client_test.moc"
