#include "bluetooth_agent.h"

#include <QDBusPendingReply>
#include <QDBusVirtualObject>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QDBusObjectPath selected("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF");
const QDBusObjectPath other("/org/bluez/hci1/dev_AA_BB_CC_DD_EE_FF");
const QString rejected = QStringLiteral("org.bluez.Error.Rejected");
const QString canceled = QStringLiteral("org.bluez.Error.Canceled");

class Manager final : public QDBusVirtualObject {
public:
    QString path, owner;
    bool refuse = false, delay = false;
    QDBusMessage held;
    QStringList calls;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.interface() != u"org.bluez.AgentManager1") return false;
        calls << message.member();
        const auto args = message.arguments();
        if (message.member() == u"RegisterAgent" && message.signature() == u"os" && args.at(1) == "KeyboardDisplay") {
            if (refuse) return bus.send(message.createErrorReply("org.bluez.Error.AlreadyExists", "Already registered"));
            owner = message.service();
            path = args.first().value<QDBusObjectPath>().path();
            if (delay) {
                held = message.createReply();
                return true;
            }
            return bus.send(message.createReply());
        }
        if (message.member() == u"UnregisterAgent" && message.signature() == u"o"
            && args.first().value<QDBusObjectPath>().path() == path && message.service() == owner) {
            path.clear();
            return bus.send(message.createReply());
        }
        return false;
    }
};
}

class BluetoothAgentTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(provider.registerVirtualObject("/org/bluez", &manager));
    }

    void init()
    {
        manager.calls.clear();
        manager.refuse = manager.delay = false;
        QSignalSpy ready(&agent, &BluetoothAgent::ready);
        agent.start(provider.baseService(), selected.path());
        QTRY_COMPARE(ready.size(), 1);
        QCOMPARE(manager.owner, client.baseService());
        QCOMPARE(manager.calls, QStringList{"RegisterAgent"});
    }

    void cleanup()
    {
        agent.stop();
        QTRY_VERIFY(manager.path.isEmpty());
        QVERIFY(agent.prompt().isEmpty());
        QVERIFY(agent.code().isEmpty());
        QVERIFY(!manager.calls.contains("RequestDefaultAgent"));
    }

    void explicitConfirmation()
    {
        QDBusPendingReply<> confirmation = request("RequestConfirmation", {device, 42u});
        QTRY_COMPARE(agent.prompt(), "confirm");
        QCOMPARE(agent.code(), "000042");
        QVERIFY(!confirmation.isFinished());
        QDBusPendingReply<> overlapping = request("RequestAuthorization", {device});
        QTRY_VERIFY(overlapping.isFinished());
        QCOMPARE(overlapping.error().name(), rejected);
        QVERIFY(agent.respond(true, {}));
        QVERIFY(!agent.respond(true, {}));
        QTRY_VERIFY(confirmation.isFinished());
        QVERIFY(!confirmation.isError());
        QVERIFY(agent.code().isEmpty());
        QDBusPendingReply<> authorization = request("RequestAuthorization", {device});
        QTRY_COMPARE(agent.prompt(), "authorize");
        QVERIFY(agent.respond(false, {}));
        QTRY_VERIFY(authorization.isFinished());
        QCOMPARE(authorization.error().name(), rejected);
    }

    void callerAndDeviceChecks()
    {
        QDBusPendingReply<> wrongRadio = request("RequestConfirmation", {QVariant::fromValue(other), 123u});
        QDBusPendingReply<> wrongOwner = stranger.asyncCall(call("RequestConfirmation", {device, 123u}));
        QDBusPendingReply<> invalid = request("RequestConfirmation", {device, 1000000u});
        QDBusPendingReply<> service = request("AuthorizeService", {device, "test-service"});
        QTRY_VERIFY(wrongRadio.isFinished() && wrongOwner.isFinished() && invalid.isFinished() && service.isFinished());
        for (const auto &reply : {wrongRadio, wrongOwner, invalid, service})
            QCOMPARE(reply.error().name(), rejected);
        QVERIFY(agent.prompt().isEmpty());
        QDBusPendingReply<> pending = request("RequestAuthorization", {device});
        QTRY_COMPARE(agent.prompt(), "authorize");
        QDBusPendingReply<> forgedCancel = stranger.asyncCall(call("Cancel", {}));
        QTRY_VERIFY(forgedCancel.isFinished());
        QCOMPARE(forgedCancel.error().name(), rejected);
        QCOMPARE(agent.prompt(), "authorize");
        agent.stop();
        QTRY_VERIFY(pending.isFinished());
        QCOMPARE(pending.error().name(), canceled);
        QVERIFY(!agent.respond(true, {}));
    }

    void validateInputAndPreserveType()
    {
        QDBusPendingReply<QString> pin = request("RequestPinCode", {device});
        QTRY_COMPARE(agent.prompt(), "pin");
        for (const auto &invalid : {"", "not a pin", "12345678901234567", "123\n"})
            QVERIFY(!agent.respond(true, invalid));
        QVERIFY(!pin.isFinished());
        QVERIFY(agent.respond(true, "0aB5"));
        QTRY_VERIFY(pin.isFinished());
        QCOMPARE(pin.value(), "0aB5");
        QDBusPendingReply<uint> passkey = request("RequestPasskey", {device});
        QTRY_COMPARE(agent.prompt(), "passkey");
        for (const auto &invalid : {"", "+1", "1a", "0000000", " 0", "1\n"})
            QVERIFY(!agent.respond(true, invalid));
        QVERIFY(!passkey.isFinished());
        QVERIFY(agent.respond(true, "000037"));
        QTRY_VERIFY(passkey.isFinished());
        QCOMPARE(passkey.value(), 37u);
    }

    void displayAndRelease()
    {
        QSignalSpy failure(&agent, &BluetoothAgent::failed);
        QDBusPendingReply<> display = request("DisplayPasskey", {device, 9u, QVariant::fromValue(ushort(1))});
        QTRY_VERIFY(display.isFinished());
        QVERIFY(!display.isError());
        QCOMPARE(agent.prompt(), "displayPasskey");
        QCOMPARE(agent.code(), "000009");
        QVERIFY(!agent.respond(true, {}));
        QDBusPendingReply<> cancel = request("Cancel", {});
        QTRY_VERIFY(cancel.isFinished());
        QVERIFY(agent.code().isEmpty());
        QVERIFY(agent.prompt().isEmpty());
        QCOMPARE(failure.size(), 0);
        QDBusPendingReply<> pin = request("DisplayPinCode", {device, "000064"});
        QTRY_VERIFY(pin.isFinished());
        QCOMPARE(agent.prompt(), "displayPin");
        QCOMPARE(agent.code(), "000064");
        QDBusPendingReply<> release = request("Release", {});
        QTRY_VERIFY(release.isFinished());
        QVERIFY(!release.isError());
        QCOMPARE(failure.size(), 1);
        QVERIFY(agent.code().isEmpty());
        QCOMPARE(manager.calls, QStringList{"RegisterAgent"});
        manager.path.clear();
    }

    void interruptedRegistration()
    {
        const auto oldPath = manager.path;
        agent.stop();
        QTRY_VERIFY(manager.path.isEmpty());
        QSignalSpy ready(&agent, &BluetoothAgent::ready);
        QSignalSpy failure(&agent, &BluetoothAgent::failed);
        manager.delay = true;
        agent.start(provider.baseService(), selected.path());
        QTRY_VERIFY(!manager.path.isEmpty());
        QVERIFY(manager.path != oldPath);
        agent.stop();
        QTRY_VERIFY(manager.path.isEmpty());
        QVERIFY(provider.send(manager.held));
        manager.delay = false;
        manager.refuse = true;
        agent.start(provider.baseService(), selected.path());
        QTRY_COMPARE(failure.size(), 1);
        QCOMPARE(ready.size(), 0);
        QCOMPARE(manager.calls.count("UnregisterAgent"), 2);
    }

private:
    QDBusMessage call(const QString &method, const QVariantList &args) const
    {
        auto message = QDBusMessage::createMethodCall(manager.owner, manager.path, "org.bluez.Agent1", method);
        message.setArguments(args);
        return message;
    }
    QDBusPendingCall request(const QString &method, const QVariantList &args) const
    {
        return provider.asyncCall(call(method, args), 3000);
    }
    const QVariant device = QVariant::fromValue(selected);
    Manager manager;
    QDBusConnection provider = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "pair-provider");
    QDBusConnection stranger = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "pair-stranger");
    QDBusConnection client = QDBusConnection::sessionBus();
    BluetoothAgent agent{client};
};

QTEST_GUILESS_MAIN(BluetoothAgentTest)
#include "bluetooth_agent_test.moc"
