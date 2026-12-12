#include "qml/HyprShelld/Client/networkd_links.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

struct LinkRow {
    int index = 0;
    QString name;
    QDBusObjectPath path;
};
Q_DECLARE_METATYPE(LinkRow)

QDBusArgument &operator<<(QDBusArgument &arg, const LinkRow &row)
{
    arg.beginStructure();
    arg << row.index << row.name << row.path;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, LinkRow &row)
{
    arg.beginStructure();
    arg >> row.index >> row.name >> row.path;
    arg.endStructure();
    return arg;
}

namespace {
const QString name = QStringLiteral("org.freedesktop.network1");
const QString root = QStringLiteral("/org/freedesktop/network1");
const QString link = name + QStringLiteral(".Link");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

class Fixture : public QDBusVirtualObject {
public:
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
            QStringLiteral("networkd-fixture-%1").arg(++sequence));
    QTemporaryDir sys;
    QList<LinkRow> links;
    QMap<QString, QString> states, admin;
    QStringList unexpected, reads;
    QString hold;
    QDBusMessage delayed;
    static inline int sequence = 0;

    Fixture()
    {
        qDBusRegisterMetaType<LinkRow>();
        qDBusRegisterMetaType<QList<LinkRow>>();
    }
    ~Fixture() override
    {
        bus.unregisterService(name);
        bus.unregisterObject(root, QDBusConnection::UnregisterTree);
        QDBusConnection::disconnectFromBus(bus.name());
    }
    void add(int index, const QString &iface, const QString &kind, const QString &state)
    {
        const auto path = root + QStringLiteral("/link/_%1").arg(index);
        links.push_back({index, iface, QDBusObjectPath(path)});
        states[path] = state;
        const QDir dir(sys.filePath(iface));
        QVERIFY(dir.mkpath("."));
        if (kind != u"virtual") QVERIFY(dir.mkpath("device"));
        if (kind == u"wifi") QVERIFY(dir.mkpath("phy80211"));
        QFile type(dir.filePath("type"));
        QVERIFY(type.open(QIODevice::WriteOnly));
        type.write("1\n");
        QFile ifindex(dir.filePath("ifindex"));
        QVERIFY(ifindex.open(QIODevice::WriteOnly));
        ifindex.write(QByteArray::number(index));
    }
    bool start() { return bus.registerVirtualObject(root, this, QDBusConnection::SubPath) && bus.registerService(name); }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &connection) override
    {
        if (call.path() == root && call.interface() == name + u".Manager" && call.member() == u"ListLinks")
            return connection.send(call.createReply(QVariant::fromValue(links)));
        if (call.interface() == properties && call.member() == u"GetAll"
            && call.arguments() == QVariantList{link} && states.contains(call.path())) {
            const QVariantMap props{{"OperationalState", states.value(call.path())}, {"AdministrativeState", admin.value(call.path())}};
            return connection.send(call.createReply(props));
        }
        if (call.interface() == properties && call.member() == u"Get"
            && call.arguments() == QVariantList{link, QStringLiteral("OperationalState")} && states.contains(call.path())) {
            reads << call.path();
            if (call.path() == hold) {
                delayed = call;
                return true;
            }
            return respond(call, states.value(call.path()));
        }
        unexpected << call.member();
        return connection.send(call.createErrorReply(QDBusError::UnknownMethod, "Unexpected request"));
    }
    bool respond(const QDBusMessage &call, const QString &state)
    {
        if (state.isEmpty()) return bus.send(call.createErrorReply(QDBusError::Failed, "Property unavailable"));
        return bus.send(call.createReply(QVariant::fromValue(QDBusVariant(state))));
    }
    void change(int index, const QString &state)
    {
        const auto path = root + QStringLiteral("/link/_%1").arg(index);
        states[path] = state;
        auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        signal << link << QVariantMap{} << QStringList{QStringLiteral("OperationalState")};
        QVERIFY(bus.send(signal));
    }
};
}

class NetworkdLinksTest : public QObject {
    Q_OBJECT
private slots:
    void followsPhysicalLinksAndOwner()
    {
        Fixture f;
        QVERIFY(f.sys.isValid());
        f.add(3, "bridge-fixture", "virtual", "routable");
        f.add(9, "wireless", "wifi", "degraded");
        f.add(6, "wired", "ethernet", "routable");
        HyprShelld::NetworkdLinks links(QDBusConnection::sessionBus(), nullptr, f.sys.path());
        QCOMPARE(links.kind(), "unavailable");
        QVERIFY(f.start());
        QTRY_COMPARE(links.interfaceName(), "wired");
        QCOMPARE(links.kind(), "ethernet");
        f.change(6, "no-carrier");
        QTRY_COMPARE(links.interfaceName(), "wireless");
        QCOMPARE(links.kind(), "wifi");
        f.change(9, "off");
        QTRY_COMPARE(links.kind(), "disconnected");
        QCOMPARE(links.interfaceName(), "");
        f.change(6, "carrier");
        QTRY_COMPARE(links.kind(), "ethernet");
        f.change(6, "");  // Neither a valid link state nor a reported disconnect.
        QTRY_COMPARE(links.kind(), "unavailable");
        f.change(6, "routable");
        QTRY_COMPARE(links.interfaceName(), "wired");
        QVERIFY(f.bus.unregisterService(name));
        QTRY_COMPARE(links.kind(), "unavailable");
        QCOMPARE(links.interfaceName(), "");
        QVERIFY(f.bus.registerService(name));
        QTRY_COMPARE(links.interfaceName(), "wired");
        QVERIFY(!f.reads.contains(root + "/link/_3"));
        QVERIFY(f.unexpected.isEmpty());
    }
    void wiredControlsRequireManagedPhysicalEthernet()
    {
        Fixture f;
        f.add(2, "wired", "ethernet", "no-carrier");
        f.add(3, "other", "ethernet", "routable");
        f.add(4, "bridge", "virtual", "routable");
        f.admin[root + "/link/_2"] = "configured";
        f.admin[root + "/link/_3"] = "unmanaged";
        for (const auto &name : {"wired", "other", "bridge"}) {
            QFile flags(f.sys.filePath(QString::fromLatin1(name) + "/flags"));
            QVERIFY(flags.open(QIODevice::WriteOnly));
            flags.write("0x1003");
        }
        QVERIFY(f.start());
        HyprShelld::NetworkdLinks links(QDBusConnection::sessionBus(), nullptr, f.sys.path(), true);
        QTRY_COMPARE(links.wiredLinks().size(), 1);
        const auto row = links.wiredLinks().front().toMap();
        QCOMPARE(row.value("name"), "wired");
        QCOMPARE(row.value("state"), "no-carrier");
        QVERIFY(row.value("connected").toBool()); // an unplugged port can still be administratively up
        f.admin[root + "/link/_2"] = "unmanaged";
        f.change(2, "off");
        QTRY_VERIFY(links.wiredLinks().isEmpty());
        QVERIFY(!links.matchesWiredDevice(99, "wired"));
    }

    void olderReplyCannotRestoreAWithdrawnLink()
    {
        Fixture f;
        f.add(2, "wired", "ethernet", "routable");
        f.hold = root + "/link/_2";
        QVERIFY(f.start());
        HyprShelld::NetworkdLinks links(QDBusConnection::sessionBus(), nullptr, f.sys.path());
        QTRY_COMPARE(f.delayed.type(), QDBusMessage::MethodCallMessage);
        f.hold.clear();
        f.change(2, "off");
        QTRY_COMPARE(links.kind(), "disconnected");
        QSignalSpy changes(&links, &HyprShelld::NetworkdLinks::changed);
        QVERIFY(f.respond(f.delayed, "routable"));
        QVERIFY(!changes.wait(100));
        QCOMPARE(links.kind(), "disconnected");
    }
};

QTEST_GUILESS_MAIN(NetworkdLinksTest)
#include "networkd_links_test.moc"
