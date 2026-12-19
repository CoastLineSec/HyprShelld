#include "application/sync_conditions.h"

#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QSignalSpy>
#include <QTest>

using HyprShelld::SyncConditionsMonitor;

namespace {

const QString nm = QStringLiteral("org.freedesktop.NetworkManager");
const QString networkd = QStringLiteral("org.freedesktop.network1");
const QString power = QStringLiteral("org.freedesktop.UPower");
const QString display = power + ".Device";
const QString modern = QStringLiteral("org.freedesktop.UPower.PowerProfiles");
const QString legacy = QStringLiteral("net.hadess.PowerProfiles");
const QString login = QStringLiteral("org.freedesktop.login1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QString path(QString service) {
  if (service == display)
    return QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
  return '/' + service.replace('.', '/');
}

QString interfaceFor(const QString &service) {
  return service == login || service == networkd ? service + ".Manager" : service;
}

class SystemServices final : public QDBusVirtualObject {
public:
  QDBusConnection bus = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus, QStringLiteral("mail-environment-%1").arg(++sequence));
  QHash<QString, QVariantMap> values{
      {nm, {{"State", 70u}, {"Connectivity", 4u}, {"Metered", 2u}}},
      {networkd, {{"OperationalState", "routable"}, {"OnlineState", "online"}}},
      {power, {{"OnBattery", true}}},
      {display, {{"IsPresent", true}, {"Type", 2u}, {"State", 2u}, {"Percentage", 70.0}, {"WarningLevel", 1u}}},
      {modern, {{"ActiveProfile", "balanced"}}},
      {legacy, {{"ActiveProfile", "power-saver"}}},
      {login, {{"PreparingForSleep", false}}}};
  QString hold;
  QDBusMessage delayed;
  QStringList reads;
  QStringList unexpected;

  ~SystemServices() override {
    for (const auto &name : {nm, networkd, power, modern, legacy, login})
      bus.unregisterService(name);
    bus.unregisterObject("/", QDBusConnection::UnregisterTree);
    QDBusConnection::disconnectFromBus(bus.name());
  }

  bool start(const QStringList &names) {
    if (!bus.registerVirtualObject("/", this, QDBusConnection::SubPath))
      return false;
    for (const auto &name : names)
      if (!bus.registerService(name))
        return false;
    return true;
  }

  QString introspect(const QString &) const override { return {}; }

  bool handleMessage(const QDBusMessage &call, const QDBusConnection &connection) override {
    if (call.interface() == properties && call.member() == u"GetAll") {
      for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (call.path() != path(it.key()) || call.arguments() != QVariantList{interfaceFor(it.key())})
          continue;
        reads.append(it.key());
        const auto reply = call.createReply(QVariant(it.value()));
        if (hold == it.key()) {
          hold.clear();
          delayed = reply;
          return true;
        }
        return connection.send(reply);
      }
    }
    unexpected.append(call.member());
    return connection.send(call.createErrorReply(QDBusError::UnknownMethod, "Unexpected request"));
  }

  bool announce(const QString &key, const QVariantMap &changed, const QStringList &invalidated = {}) {
    values[key].insert(changed);
    auto signal = QDBusMessage::createSignal(path(key), properties, "PropertiesChanged");
    signal << interfaceFor(key) << changed << invalidated;
    return bus.send(signal);
  }

  bool sleep(bool asleep) {
    auto signal = QDBusMessage::createSignal(path(login), interfaceFor(login), "PrepareForSleep");
    signal << asleep;
    return bus.send(signal);
  }

private:
  static inline uint sequence = 0;
};

} // namespace

class EmaildSyncConditionsTest final : public QObject {
  Q_OBJECT

private slots:
  void watchesRoutesAndMetering() {
    SystemServices system;
    QVERIFY(system.start({networkd}));
    SyncConditionsMonitor monitor(QDBusConnection::sessionBus());
    monitor.start();
    monitor.start();
    QTRY_VERIFY(monitor.conditions().online);
    QVERIFY(!monitor.conditions().meteringKnown);
    QCOMPARE(system.reads, QStringList{networkd});
    QVERIFY(system.announce(networkd, {{"OperationalState", "carrier"}}));
    QTRY_VERIFY(!monitor.conditions().online);
    QVERIFY(system.announce(networkd, {{"OperationalState", "routable"}}));
    QTRY_VERIFY(monitor.conditions().online);
    system.values[nm]["State"] = 20u;
    QVERIFY(system.bus.registerService(nm));
    QTRY_VERIFY(monitor.conditions().meteringKnown && !monitor.conditions().online);
    QVERIFY(system.announce(nm, {{"State", 70u}, {"Metered", 3u}}));
    QTRY_VERIFY(monitor.conditions().online && monitor.conditions().metered);
    QVERIFY(system.announce(nm, {{"Connectivity", 2u}, {"Metered", 4u}}));
    QTRY_VERIFY(!monitor.conditions().online && !monitor.conditions().metered);
    QVERIFY(monitor.conditions().meteringKnown);
    QVERIFY(system.announce(nm, {{"Connectivity", 0u}, {"Metered", 1u}}));
    QTRY_VERIFY(monitor.conditions().online && monitor.conditions().metered);
    QVERIFY(system.announce(nm, {{"Metered", 0u}}));
    QTRY_VERIFY(!monitor.conditions().meteringKnown);
    QVERIFY(!monitor.conditions().metered);
    QVERIFY(system.announce(nm, {{"State", "70"}, {"Metered", "2"}}));
    QTRY_VERIFY(!monitor.conditions().online);
    QVERIFY(!monitor.conditions().meteringKnown);
    QVERIFY(system.bus.unregisterService(nm));
    QTRY_VERIFY(monitor.conditions().online && !monitor.conditions().meteringKnown);
    QVERIFY(system.bus.unregisterService(networkd));
    QTRY_VERIFY(!monitor.conditions().online);
    QVERIFY(system.unexpected.isEmpty());
  }

  void monitorsPowerWithoutWaitingForAnotherNetworkEvent() {
    SystemServices system;
    system.hold = display;
    QVERIFY(system.start({nm, power, modern, legacy}));
    SyncConditionsMonitor monitor(QDBusConnection::sessionBus());
    QSignalSpy changes(&monitor, &SyncConditionsMonitor::changed);
    monitor.start();
    QTRY_VERIFY(system.reads.size() == 5);
    QVERIFY(!monitor.conditions().online);
    QCOMPARE(changes.size(), 0);
    QVERIFY(system.bus.send(system.delayed));
    QTRY_VERIFY(monitor.conditions().online && monitor.conditions().onBattery);
    QVERIFY(!monitor.conditions().powerSaver && !monitor.conditions().lowBattery);
    QVERIFY(system.announce(display, {{"Percentage", 20.0}}));
    QTRY_VERIFY(monitor.conditions().lowBattery);
    QVERIFY(system.announce(power, {{"OnBattery", false}}));
    QTRY_VERIFY(!monitor.conditions().lowBattery && !monitor.conditions().onBattery);
    QVERIFY(system.announce(display, {{"Percentage", 60.0}, {"WarningLevel", 3u}}));
    QVERIFY(system.announce(power, {{"OnBattery", true}}));
    QTRY_VERIFY(monitor.conditions().lowBattery);
    QVERIFY(system.announce(display, {{"WarningLevel", 1u}}));
    QTRY_VERIFY(!monitor.conditions().lowBattery);
    QVERIFY(system.announce(modern, {{"ActiveProfile", "power-saver"}}));
    QTRY_VERIFY(monitor.conditions().powerSaver);
    QVERIFY(system.announce(modern, {{"ActiveProfile", "performance"}}));
    QTRY_VERIFY(!monitor.conditions().powerSaver);
    QVERIFY(system.bus.unregisterService(modern));
    QTRY_VERIFY(monitor.conditions().powerSaver);
    QVERIFY(system.bus.unregisterService(power));
    QTRY_VERIFY(!monitor.conditions().onBattery);
    QVERIFY(system.unexpected.isEmpty());
  }

  void invalidatedAndSupersededReadsCannotRestoreOldConditions() {
    SystemServices system, replacement;
    QVERIFY(system.start({nm}));
    SyncConditionsMonitor monitor(QDBusConnection::sessionBus());
    monitor.start();
    QTRY_VERIFY(monitor.conditions().online);
    system.hold = nm;
    QVERIFY(system.announce(nm, {}, {"Metered"}));
    QTRY_VERIFY(system.delayed.type() == QDBusMessage::ReplyMessage);
    QVERIFY(!monitor.conditions().meteringKnown);
    QVERIFY(system.announce(nm, {{"Metered", 3u}}));
    QTRY_VERIFY(monitor.conditions().metered);
    QVERIFY(system.bus.send(system.delayed));
    QTRY_COMPARE(system.reads.count(nm), 3);
    QVERIFY(monitor.conditions().metered);

    system.hold = nm;
    system.delayed = {};
    QVERIFY(system.announce(nm, {}, {"State"}));
    QTRY_VERIFY(system.delayed.type() == QDBusMessage::ReplyMessage);
    QVERIFY(!monitor.conditions().online);
    QVERIFY(system.bus.unregisterService(nm));
    QVERIFY(replacement.start({nm}));
    QTRY_VERIFY(monitor.conditions().online && !monitor.conditions().metered);
    QVERIFY(system.bus.send(system.delayed));
    QVERIFY(system.announce(nm, {{"State", 20u}, {"Metered", 1u}}));
    QTest::qWait(40);
    QVERIFY(monitor.conditions().online && !monitor.conditions().metered);
  }

  void newRouteDoesNotInheritUnmeteredStatus() {
    SystemServices system;
    QVERIFY(system.start({nm}));
    SyncConditionsMonitor monitor(QDBusConnection::sessionBus());
    monitor.start();
    QTRY_VERIFY(monitor.conditions().online && monitor.conditions().meteringKnown);
    QVERIFY(!monitor.conditions().metered);
    system.values[nm]["Metered"] = 1u;
    system.hold = nm;
    QVERIFY(system.announce(nm, {{"PrimaryConnection", QVariant::fromValue(QDBusObjectPath("/active/2"))}}));
    QTRY_VERIFY(system.delayed.type() == QDBusMessage::ReplyMessage);
    QVERIFY(!monitor.conditions().online && !monitor.conditions().meteringKnown);
    QVERIFY(system.bus.send(system.delayed));
    QTRY_VERIFY(monitor.conditions().online && monitor.conditions().metered);
  }

  void resumeWaitsForFreshMetering() {
    SystemServices system;
    QVERIFY(system.start({nm, login}));
    SyncConditionsMonitor monitor(QDBusConnection::sessionBus());
    monitor.start();
    QTRY_VERIFY(monitor.conditions().online);
    QVERIFY(system.sleep(true));
    QTRY_VERIFY(monitor.conditions().sleeping);
    system.values[nm]["Metered"] = 3u;
    system.hold = nm;
    QVERIFY(system.sleep(false));
    QTRY_VERIFY(system.delayed.type() == QDBusMessage::ReplyMessage);
    QVERIFY(!monitor.conditions().online);
    QVERIFY(system.bus.send(system.delayed));
    QTRY_VERIFY(!monitor.conditions().sleeping && monitor.conditions().online && monitor.conditions().metered);
    QVERIFY(system.unexpected.isEmpty());
  }
};

QTEST_GUILESS_MAIN(EmaildSyncConditionsTest)
#include "emaild_sync_conditions_test.moc"
