#include "charge_limits.h"

#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QtTest>
#include <limits>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.UPower");
const QString rootPath = QStringLiteral("/org/freedesktop/UPower");
const QString device = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString first = rootPath + "/devices/battery_BAT0";
const QString second = rootPath + "/devices/battery_BAT1";
const QString accessory = rootPath + "/devices/battery_mouse";
const QString display = rootPath + "/devices/DisplayDevice";

QVariantMap battery()
{
    return {{"Type", 2U}, {"PowerSupply", true}, {"IsPresent", true},
            {"Model", "Example Pack"}, {"ChargeThresholdSupported", true},
            {"ChargeThresholdEnabled", false}, {"ChargeStartThreshold", 60U},
            {"ChargeEndThreshold", 80U}};
}

class Provider final : public QDBusVirtualObject {
public:
    QMap<QString, QVariantMap> devices;
    QStringList writes;
    bool interactive = false;
    bool deny = false;
    bool denyReads = false;
    bool ignoreWrite = false;
    bool delayWrite = false;
    QDBusMessage reply;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        if (msg.path() == rootPath && msg.interface() == service && msg.member() == "EnumerateDevices") {
            QList<QDBusObjectPath> paths;
            for (auto i = devices.cbegin(); i != devices.cend(); ++i)
                paths.append(QDBusObjectPath(i.key()));
            return bus.send(msg.createReply(QVariant::fromValue(paths)));
        }
        if (!devices.contains(msg.path()))
            return bus.send(msg.createErrorReply(QDBusError::UnknownObject, "Device removed"));
        if (msg.interface() == properties && msg.member() == "GetAll" && msg.arguments() == QVariantList{device}) {
            if (denyReads)
                return bus.send(msg.createErrorReply(QDBusError::AccessDenied, "Cannot read battery properties"));
            return bus.send(msg.createReply(QVariant::fromValue(devices.value(msg.path()))));
        }
        if (msg.interface() != device || msg.member() != "EnableChargeThreshold" || msg.signature() != "b")
            return false;
        writes.append(msg.path());
        interactive = msg.isInteractiveAuthorizationAllowed();
        if (deny)
            return bus.send(msg.createErrorReply(QDBusError::AccessDenied, "Permission denied"));
        if (delayWrite) {
            reply = msg.createReply();
            return true;
        }
        if (!ignoreWrite)
            devices[msg.path()]["ChargeThresholdEnabled"] = msg.arguments().first();
        // Some providers reply without a corresponding PropertiesChanged.
        return bus.send(msg.createReply());
    }

    bool change(const QDBusConnection &bus, const QString &path, const QVariantMap &changes,
                const QStringList &invalidated = {})
    {
        devices[path].insert(changes);
        auto msg = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        msg << device << changes << invalidated;
        return bus.send(msg);
    }

    bool announce(const QDBusConnection &bus, const QString &signal, const QString &path) const
    {
        auto msg = QDBusMessage::createSignal(rootPath, service, signal);
        msg << QVariant::fromValue(QDBusObjectPath(path));
        return bus.send(msg);
    }
};

QVariantMap row(const ChargeLimits &client, const QString &path)
{
    for (const auto &item : client.batteries()) {
        const auto data = item.toMap();
        if (data.value("path") == path)
            return data;
    }
    return {};
}
}

class ChargeLimitsTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        QVERIFY(providerBus.registerVirtualObject(rootPath, &provider, QDBusConnection::SubPath));
        QVERIFY(replacementBus.registerVirtualObject(rootPath, &replacement, QDBusConnection::SubPath));
    }
    void init()
    {
        provider.devices = {{first, battery()}};
        provider.writes.clear();
        provider.denyReads = false;
        provider.deny = provider.delayWrite = provider.ignoreWrite = provider.interactive = false;
        provider.reply = {};
        replacement.devices = provider.devices;
        replacement.writes.clear();
    }
    void cleanup()
    {
        providerBus.unregisterService(service);
        replacementBus.unregisterService(service);
    }

    void hardwareAndThresholds()
    {
        provider.devices[second] = battery();
        provider.devices[second]["ChargeThresholdSettingsSupported"] = 2U;
        provider.devices[accessory] = battery();
        provider.devices[accessory]["PowerSupply"] = false;
        provider.devices[display] = battery();
        ChargeLimits client(clientBus);
        QVERIFY(client.batteries().isEmpty());
        client.setActive(true);
        QVERIFY(providerBus.registerService(service));
        QTRY_COMPARE(client.batteries().size(), 2);
        QCOMPARE(row(client, first).value("startThreshold").toInt(), 60);
        QCOMPARE(row(client, first).value("endThreshold").toInt(), 80);
        QCOMPARE(row(client, second).value("startThreshold").toInt(), -1);
        QCOMPARE(row(client, second).value("endThreshold").toInt(), 80);
        QVERIFY(!row(client, first).value("label").toString().isEmpty());
        QVERIFY(row(client, first).value("label") != row(client, second).value("label"));

        QVERIFY(provider.change(providerBus, second, {{"ChargeThresholdSettingsSupported", 4U}}));
        QTRY_COMPARE(row(client, second).value("endThreshold").toInt(), -1);
        QVERIFY(provider.change(providerBus, first, {{"ChargeEndThreshold", std::numeric_limits<uint>::max()}}));
        QTRY_COMPARE(row(client, first).value("endThreshold").toInt(), -1);
        QVERIFY(provider.change(providerBus, first, {{"IsPresent", false}}));
        QTRY_VERIFY(row(client, first).isEmpty());
        client.setEnabled(first, true);
        client.setEnabled(accessory, true);
        client.setEnabled(display, true);
        client.setActive(false);
        QVERIFY(client.batteries().isEmpty());
        QVERIFY(provider.writes.isEmpty());
    }

    void writesRequireConfirmedState()
    {
        provider.devices[second] = battery();
        QVERIFY(providerBus.registerService(service));
        ChargeLimits client(clientBus);
        client.setActive(true);
        QTRY_COMPARE(client.batteries().size(), 2);
        client.setEnabled(first, false);
        client.setEnabled(first, true);
        QTRY_VERIFY(row(client, first).value("enabled").toBool() && !row(client, first).value("busy").toBool());
        QCOMPARE(provider.writes, QStringList{first});
        QVERIFY(provider.interactive);
        QVERIFY(!row(client, second).value("enabled").toBool());

        provider.deny = true;
        client.setEnabled(first, false);
        QTRY_VERIFY(!row(client, first).value("errorText").toString().isEmpty());
        QVERIFY(row(client, first).value("enabled").toBool());
        QVERIFY(!row(client, first).value("busy").toBool());
        provider.deny = false;
        provider.ignoreWrite = true;
        client.setEnabled(second, true);
        QTRY_VERIFY(!row(client, second).value("errorText").toString().isEmpty());
        QVERIFY(!row(client, second).value("enabled").toBool());
        provider.ignoreWrite = false;
        client.setEnabled(second, true);
        QTRY_VERIFY(row(client, second).value("enabled").toBool() && !row(client, second).value("busy").toBool());
        QVERIFY(row(client, second).value("errorText").toString().isEmpty());

        provider.devices[second]["ChargeThresholdEnabled"] = false;
        QVERIFY(provider.change(providerBus, second, {}, {"ChargeThresholdEnabled"}));
        QTRY_VERIFY(!row(client, second).value("enabled").toBool());
        QCOMPARE(provider.writes.size(), 4);
    }

    void followsHotplugAndSupportChanges()
    {
        provider.devices[first].remove("ChargeThresholdSupported");
        QVERIFY(providerBus.registerService(service));
        ChargeLimits client(clientBus);
        client.setActive(true);
        provider.devices[second] = battery();
        QVERIFY(provider.announce(providerBus, "DeviceAdded", second));
        QTRY_COMPARE(client.batteries().size(), 1);
        QVERIFY(!row(client, second).isEmpty());
        QVERIFY(provider.change(providerBus, first, {{"ChargeThresholdSupported", true}}));
        QTRY_COMPARE(client.batteries().size(), 2);
        provider.devices.remove(second);
        QVERIFY(provider.announce(providerBus, "DeviceRemoved", second));
        QTRY_COMPARE(client.batteries().size(), 1);
        QVERIFY(row(client, second).isEmpty());
        QVERIFY(provider.change(providerBus, first, {{"ChargeThresholdSupported", false}}));
        QTRY_VERIFY(client.batteries().isEmpty());
    }

    void unreadableBatteryCannotBeChanged()
    {
        QVERIFY(providerBus.registerService(service));
        ChargeLimits client(clientBus);
        client.setActive(true);
        QTRY_VERIFY(row(client, first).value("writable").toBool());
        provider.denyReads = true;
        QVERIFY(provider.change(providerBus, first, {}, {"ChargeThresholdSupported"}));
        QTRY_VERIFY(!row(client, first).value("errorText").toString().isEmpty());
        QVERIFY(!row(client, first).value("writable").toBool());
        client.setEnabled(first, true);
        provider.denyReads = false;
        QVERIFY(provider.change(providerBus, first, {{"ChargeThresholdSupported", true}}));
        QTRY_VERIFY(row(client, first).value("writable").toBool());
        QVERIFY(row(client, first).value("errorText").toString().isEmpty());
        QVERIFY(provider.writes.isEmpty());
    }

    void removedBatteryCannotCompleteAnotherRequest()
    {
        QVERIFY(providerBus.registerService(service));
        ChargeLimits client(clientBus);
        client.setActive(true);
        QTRY_COMPARE(client.batteries().size(), 1);
        provider.delayWrite = true;
        client.setEnabled(first, true);
        QTRY_COMPARE(provider.reply.type(), QDBusMessage::ReplyMessage);
        client.setEnabled(first, true);
        QCOMPARE(provider.writes.size(), 1);
        QVERIFY(row(client, first).value("busy").toBool());
        provider.devices.remove(first);
        QVERIFY(provider.announce(providerBus, "DeviceRemoved", first));
        QTRY_VERIFY(client.batteries().isEmpty());
        provider.devices[first] = battery();
        QVERIFY(provider.announce(providerBus, "DeviceAdded", first));
        QTRY_COMPARE(client.batteries().size(), 1);
        QVERIFY(providerBus.send(provider.reply));
        QTest::qWait(80);
        QVERIFY(!row(client, first).value("busy").toBool());
        QVERIFY(!row(client, first).value("enabled").toBool());
        QVERIFY(row(client, first).value("errorText").toString().isEmpty());
    }

    void followsProviderReplacement()
    {
        QVERIFY(providerBus.registerService(service));
        ChargeLimits client(clientBus);
        client.setActive(true);
        QTRY_COMPARE(client.batteries().size(), 1);
        provider.delayWrite = true;
        client.setEnabled(first, true);
        QTRY_COMPARE(provider.reply.type(), QDBusMessage::ReplyMessage);
        QVERIFY(providerBus.unregisterService(service));
        QTRY_VERIFY(client.batteries().isEmpty());
        replacement.devices[first]["Model"] = "Replacement pack";
        QVERIFY(replacementBus.registerService(service));
        QTRY_VERIFY(!row(client, first).isEmpty());
        QVERIFY(providerBus.send(provider.reply));
        QVERIFY(provider.change(providerBus, first, {{"ChargeThresholdEnabled", true}}));
        QTest::qWait(80);
        QVERIFY(!row(client, first).value("enabled").toBool());
        QVERIFY(row(client, first).value("errorText").toString().isEmpty());
        QVERIFY(replacement.writes.isEmpty());
    }

private:
    Provider provider, replacement;
    QDBusConnection providerBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "upower-first");
    QDBusConnection replacementBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "upower-replacement");
    QDBusConnection clientBus = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(ChargeLimitsTest)
#include "charge_limits_test.moc"
