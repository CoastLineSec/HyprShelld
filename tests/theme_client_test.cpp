#include "theme_client.h"

#include <QDBusConnectionInterface>
#include <QDBusVirtualObject>
#include <QtTest>

namespace {
const QString name = QStringLiteral("org.hyprshelld.Theme1");
const QString path = QStringLiteral("/org/hyprshelld/Theme1");

class ThemePeer final : public QDBusVirtualObject {
public:
  QVariantMap snapshot{{"status", "overridden"},
                       {"enabled", true},
                       {"canRetry", true},
                       {"canRestore", false}};
  QStringList actions;
  bool holdRead = false;
  QDBusMessage delayed;

  QString introspect(const QString &) const override { return {}; }

  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &connection) override {
    if (message.interface() != name)
      return false;
    if (message.member() == "GetStatus") {
      const auto reply = message.createReply(QVariantList{snapshot});
      if (holdRead) {
        holdRead = false;
        message.setDelayedReply(true);
        delayed = reply;
        return true;
      }
      return connection.send(reply);
    }
    if (message.member() != "Restore" && message.member() != "Retry")
      return false;
    actions.append(message.member());
    return connection.send(message.createReply());
  }

  bool notify(const QDBusConnection &connection) const {
    return connection.send(
        QDBusMessage::createSignal(path, name, "StatusChanged"));
  }
};
} // namespace

class ThemeClientTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    const auto bus = QDBusConnection::sessionBus();
    QVERIFY(bus.isConnected());
    const auto services = bus.interface()->activatableServiceNames();
    QVERIFY(services.isValid());
    QCOMPARE(services.value(), QStringList{"org.freedesktop.DBus"});
  }

  void recoveryUsesVerifiedOwner() {
    ThemePeer first;
    ThemePeer second;
    auto bus =
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, "first");
    auto next =
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, "second");
    QVERIFY(bus.registerVirtualObject(path, &first));
    QVERIFY(next.registerVirtualObject(path, &second));

    HyprShelld::ThemeClient client;
    client.setActive(true);
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.status().isEmpty());

    QVERIFY(bus.registerService(name));
    QTRY_COMPARE(client.status(), first.snapshot);
    client.restore();
    client.retry();
    client.retry();
    QTRY_COMPARE(first.actions, QStringList{"Retry"});
    QTRY_VERIFY(!client.busy());

    first.holdRead = true;
    QVERIFY(first.notify(bus));
    QTRY_COMPARE(first.delayed.type(), QDBusMessage::ReplyMessage);
    QVERIFY(bus.unregisterService(name));
    QTRY_VERIFY(client.status().isEmpty());
    second.snapshot = {{"status", "disabled"},
                       {"enabled", false},
                       {"canRetry", false},
                       {"canRestore", true}};
    QVERIFY(next.registerService(name));
    QTRY_COMPARE(client.status(), second.snapshot);
    QVERIFY(bus.send(first.delayed));
    client.retry();
    client.restore();
    QTRY_COMPARE(second.actions, QStringList{"Restore"});
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.status(), second.snapshot);
    QCOMPARE(first.actions, QStringList{"Retry"});
    QVERIFY(client.errorText().isEmpty());

    client.setActive(false);
    QVERIFY(client.status().isEmpty());
    client.restore();
    QVERIFY(!client.busy());
    QVERIFY(next.unregisterService(name));
    QDBusConnection::disconnectFromBus("first");
    QDBusConnection::disconnectFromBus("second");
  }
};

QTEST_GUILESS_MAIN(ThemeClientTest)
#include "theme_client_test.moc"
