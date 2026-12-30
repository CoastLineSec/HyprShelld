#include "config/search_settings.h"
#include "config/time_preferences.h"
#include "config/lock_login_config.h"
#include "config/idle_lock_config.h"
#include "config/wallpaper_config.h"
#include "config_client.h"
#include "time_format_sharing.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>

#include <utility>

namespace {

const QString busName = QStringLiteral("org.hyprshelld.Config1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Config1");

class LegacyTimePropertiesFixture final : public QDBusVirtualObject {
public:
  LegacyTimePropertiesFixture(QDBusConnection connection, QVariantMap properties)
      : connection_(std::move(connection)), properties_(std::move(properties)) {}
  ~LegacyTimePropertiesFixture() override { stop(); }

  bool start() {
    if (!connection_.registerVirtualObject(objectPath, this))
      return false;
    objectRegistered_ = true;
    serviceRegistered_ = connection_.registerService(busName);
    return serviceRegistered_;
  }
  void stop() {
    if (serviceRegistered_)
      connection_.unregisterService(busName);
    if (objectRegistered_)
      connection_.unregisterObject(objectPath);
    serviceRegistered_ = false;
    objectRegistered_ = false;
  }
  QString introspect(const QString &) const override { return {}; }
  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &connection) override {
    if (message.interface() == QStringLiteral("org.freedesktop.DBus.Properties") &&
        message.member() == QStringLiteral("GetAll") &&
        message.arguments() == QVariantList{interfaceName}) {
      ++reads;
      return connection.send(message.createReply(QVariantList{properties_}));
    }
    if (properties_.contains(QStringLiteral("StandaloneBarAutoHide")) &&
        !properties_.contains(QStringLiteral("StandaloneBarVisibilityMode")) &&
        message.interface() == interfaceName && message.member() == QStringLiteral("SetStandaloneBarAutoHide") &&
        message.signature() == QStringLiteral("b")) {
      const auto enabled = message.arguments().constFirst().toBool();
      const auto revision = properties_.value(QStringLiteral("Revision")).toULongLong() + 1;
      properties_.insert(QStringLiteral("StandaloneBarAutoHide"), enabled);
      properties_.insert(QStringLiteral("Revision"), revision);
      auto changed = QDBusMessage::createSignal(objectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                QStringLiteral("PropertiesChanged"));
      changed << interfaceName << QVariantMap{{QStringLiteral("StandaloneBarAutoHide"), enabled},
                                              {QStringLiteral("Revision"), revision}} << QStringList();
      connection.send(changed);
      return connection.send(message.createReply(QVariantList{revision}));
    }
    ++unexpectedCalls;
    return connection.send(message.createErrorReply(
        QDBusError::UnknownMethod, QStringLiteral("Unsupported test operation")));
  }

  int reads = 0;
  int unexpectedCalls = 0;

private:
  QDBusConnection connection_;
  QVariantMap properties_;
  bool objectRegistered_ = false;
  bool serviceRegistered_ = false;
};

} // namespace

class ConfigClientTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    executable_ = qEnvironmentVariable("HYPRSHELLD_CONFIGD_EXECUTABLE");
    QVERIFY(!executable_.isEmpty());
    QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
    const auto names = bus_.interface()->activatableServiceNames();
    QVERIFY(names.isValid());
    QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
  }

  void cleanup() { stopService(); }

  void shareHourCycleOnlyAfterConsentAndSuccessfulSave() {
    QTemporaryDir directory;
    QVERIFY(installClockSchema(directory.path()));
    QVERIFY2(startService(directory.path(), "keyfile"), qPrintable(processError_));
    HyprShelld::TimeFormatSharing sharing(bus_);
    HyprShelld::ConfigClient personal(bus_, nullptr);
    sharing.setActive(true);
    QTRY_COMPARE(sharing.status(), "off");
    QTRY_VERIFY(personal.timePreferencesSupported());
    personal.setTimePreferences("12h", "de_DE", false, true);
    QTRY_VERIFY(!personal.busy() && personal.timeHourCycle() == "12h");
    QCOMPARE(clockSetting(), "'24h'");
    sharing.retry();
    QVERIFY(!sharing.busy());
    const auto revision = personal.revision();
    sharing.setEnabled(true);
    sharing.setEnabled(true);
    QTRY_COMPARE(sharing.status(), "shared");
    QTRY_COMPARE(personal.revision(), revision + 1);
    QVERIFY(sharing.enabled());
    QCOMPARE(clockSetting(), "'12h'");
    personal.setTimePreferences("24h", "de_DE", false, true);
    QTRY_VERIFY(!personal.busy() && personal.timeHourCycle() == "24h");
    QTRY_COMPARE(clockSetting(), "'24h'");
    QTRY_COMPARE(sharing.status(), "shared");

    // A change by another app never flows back or starts a write loop.
    QCOMPARE(clockSetting("12h"), "");
    QTRY_COMPARE(sharing.status(), "different");
    QCOMPARE(personal.timeHourCycle(), "24h");
    personal.setTimePreferences("24h", "fr_FR", true, false);
    QTRY_VERIFY(!personal.busy() && personal.timeLocale() == "fr_FR");
    stopService();
    QTRY_COMPARE(sharing.status(), "disconnected");
    QVERIFY2(startService(directory.path(), "keyfile"), qPrintable(processError_));
    QTRY_COMPARE(sharing.status(), "different");
    QTRY_VERIFY(personal.timePreferencesSupported());
    QCOMPARE(clockSetting(), "'12h'");
    const auto beforeRetry = personal.revision();
    sharing.retry();
    QTRY_COMPARE(sharing.status(), "shared");
    QCOMPARE(personal.revision(), beforeRetry);
    QCOMPARE(clockSetting(), "'24h'");
    sharing.setEnabled(false);
    QTRY_COMPARE(sharing.status(), "off");
    personal.setTimePreferences("12h", "", false, true);
    QTRY_VERIFY(!personal.busy() && personal.timeHourCycle() == "12h");
    QCOMPARE(clockSetting(), "'24h'");
  }

  void failedPublicationPreservesPersonalFormatAndAllowsOptOut() {
    QTemporaryDir directory;
    QVERIFY(installClockSchema(directory.path()));
    // A memory backend cannot share a writer's changes across processes.
    QVERIFY2(startService(directory.path(), "memory"), qPrintable(processError_));
    HyprShelld::TimeFormatSharing sharing(bus_);
    HyprShelld::ConfigClient personal(bus_, nullptr);
    sharing.setActive(true);
    QTRY_COMPARE(sharing.status(), "off");
    QTRY_VERIFY(personal.timePreferencesSupported());
    personal.setTimePreferences("12h", "en_US", true, false);
    QTRY_VERIFY(!personal.busy() && personal.timeHourCycle() == "12h");
    sharing.setEnabled(true);
    QTRY_COMPARE(sharing.status(), "failed");
    QVERIFY(sharing.enabled());
    QCOMPARE(personal.timeHourCycle(), "12h");
    QVERIFY(personal.lastErrorMessage().isEmpty());
    sharing.setActive(false);
    stopService();
    QVERIFY(QFile::remove(directory.filePath("data/glib-2.0/schemas/gschemas.compiled")));
    QVERIFY2(startService(directory.path(), "keyfile"), qPrintable(processError_));
    sharing.setActive(true);
    QTRY_COMPARE(sharing.status(), "unavailable");
    QVERIFY(sharing.enabled());
    QTRY_VERIFY(personal.timePreferencesSupported());
    QCOMPARE(personal.timeHourCycle(), "12h");
    sharing.setEnabled(false);
    QTRY_VERIFY(!sharing.busy() && !sharing.enabled());
    QCOMPARE(sharing.status(), "unavailable");
    sharing.setEnabled(true);
    QVERIFY(!sharing.busy());
    QDBusInterface proxy(busName, objectPath, interfaceName, bus_);
    const QDBusReply<qulonglong> rejected = proxy.call("SetTimeFormatSharing", true);
    QCOMPARE(rejected.error().name(), "org.hyprshelld.Config1.Error.TimeFormatSharingUnavailable");
  }

  void damagedResetAdvancesPastRunningClients() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockSupported());
    client.setDockEnabled(true);
    QTRY_VERIFY(!client.busy() && client.dockEnabled());
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.dockSupported());
    for (const auto *file : {"config/hyprshelld/settings.json",
                             "state/hyprshelld/settings.last-good.json"}) {
      QFile snapshot(directory.filePath(file));
      QVERIFY(snapshot.open(QIODevice::ReadWrite));
      auto document = QJsonDocument::fromJson(snapshot.readAll()).object();
      document.insert("barHeight", 1);
      QVERIFY(snapshot.resize(0));
      QVERIFY(snapshot.seek(0));
      const auto damaged = QJsonDocument(document).toJson();
      QCOMPARE(snapshot.write(damaged), damaged.size());
    }
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.dockSupported(), 3000);
    QCOMPARE(client.revision(), 2ULL);
    QVERIFY(!client.dockEnabled());
  }

  void dockPreferenceDefaultsOffAndSurvivesServiceRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockSupported());
    QVERIFY(!client.dockEnabled());
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::dockEnabledChanged);
    client.setDockEnabled(true);
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.dockEnabled());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setDockEnabled(true);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.dockSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockSupported());
    QVERIFY(client.dockEnabled());
    client.resetDockEnabled();
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(!client.dockEnabled());
    QCOMPARE(client.revision(), 2ULL);
  }

  void lockDisclosureRequiresAnAvailableProviderAndExplicitOptIn() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.lockNotificationPrivacySupported());
    QVERIFY(client.hideLockScreenNotifications());
    client.setHideLockScreenNotifications(false);
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(!client.hideLockScreenNotifications());
    QCOMPARE(client.revision(), 1ULL);
    client.setHideLockScreenNotifications(false);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.lockNotificationPrivacySupported());
    QVERIFY(client.hideLockScreenNotifications());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.lockNotificationPrivacySupported());
    QVERIFY(!client.hideLockScreenNotifications());
    client.resetHideLockScreenNotifications();
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.hideLockScreenNotifications());
    QCOMPARE(client.revision(), 2ULL);
    QVERIFY(!client.notificationHistoryEnabled());
  }

  void notificationHistoryPreferenceDefaultsOffAndSurvivesServiceRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.notificationHistorySupported());
    QVERIFY(!client.notificationHistoryEnabled());
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::notificationHistoryEnabledChanged);
    client.setNotificationHistoryEnabled(true);
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.notificationHistoryEnabled());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setNotificationHistoryEnabled(true);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.notificationHistorySupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.notificationHistorySupported());
    QVERIFY(client.notificationHistoryEnabled());
    client.resetNotificationHistoryEnabled();
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(!client.notificationHistoryEnabled());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changes.count(), 2);
    QVERIFY(!client.dockEnabled());
    client.resetNotificationHistoryEnabled();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changes.count(), 2);
  }

  void batteryWarningsDefaultOnAndPersistWhenDisabled() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.batteryWarningsSupported());
    QVERIFY(client.batteryWarningsEnabled());
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::batteryWarningsEnabledChanged);
    client.setBatteryWarningsEnabled(false);
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(!client.batteryWarningsEnabled());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setBatteryWarningsEnabled(false);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.batteryWarningsSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.batteryWarningsSupported());
    QVERIFY(!client.batteryWarningsEnabled());
    client.resetBatteryWarningsEnabled();
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.batteryWarningsEnabled());
    QCOMPARE(changes.count(), 2);
    QCOMPARE(client.revision(), 2ULL);
  }

  void bluetoothSelectionIsSharedAndSurvivesRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient settings(bus_, nullptr);
    HyprShelld::ConfigClient widget(bus_, nullptr);
    QTRY_VERIFY(settings.preferredBluetoothAdapterSupported());
    QTRY_VERIFY(widget.preferredBluetoothAdapterSupported());
    QVERIFY(widget.preferredBluetoothAdapter().isEmpty());
    const auto address = QStringLiteral("02:00:00:00:00:AB");
    settings.setPreferredBluetoothAdapter(address);
    QTRY_COMPARE(widget.preferredBluetoothAdapter(), address);
    QTRY_VERIFY(!settings.busy());
    QCOMPARE(widget.revision(), 1ULL);
    widget.setPreferredBluetoothAdapter(address);
    QTRY_VERIFY(!widget.busy());
    QCOMPARE(widget.revision(), 1ULL);
    widget.setPreferredBluetoothAdapter(QStringLiteral("/org/bluez/hci0"));
    QTRY_COMPARE(widget.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidBluetoothAdapter"));
    QCOMPARE(widget.preferredBluetoothAdapter(), address);
    QCOMPARE(widget.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!settings.preferredBluetoothAdapterSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(settings.preferredBluetoothAdapterSupported());
    QTRY_VERIFY(widget.preferredBluetoothAdapterSupported());
    QCOMPARE(settings.preferredBluetoothAdapter(), address);
    widget.setPreferredBluetoothAdapter({});
    QTRY_COMPARE(settings.preferredBluetoothAdapter(), QString());
    QCOMPARE(settings.revision(), 2ULL);
  }

  void missingNotificationPropertiesDisableTheirControls() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("NotificationHistoryEnabled"));
    previous.remove(QStringLiteral("BatteryWarningsEnabled"));
    previous.remove(QStringLiteral("PreferredBluetoothAdapter"));
    previous.remove(QStringLiteral("HideLockScreenNotifications"));
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.available());
    QVERIFY(!client.lockNotificationPrivacySupported());
    QVERIFY(client.hideLockScreenNotifications());
    client.setHideLockScreenNotifications(false);
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QVERIFY(!client.notificationHistorySupported());
    QVERIFY(!client.notificationHistoryEnabled());
    client.setNotificationHistoryEnabled(true);
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QVERIFY(!client.batteryWarningsSupported());
    client.setBatteryWarningsEnabled(false);
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("battery-warnings-enabled"));
    QVERIFY(!client.preferredBluetoothAdapterSupported());
    client.setPreferredBluetoothAdapter({});
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("preferred-bluetooth-adapter"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void connectedFramePreferenceDefaultsOffAndSurvivesServiceRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.connectedFrameSupported());
    QVERIFY(!client.connectedFrameEnabled());
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::connectedFrameEnabledChanged);
    client.setConnectedFrameEnabled(true);
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.connectedFrameEnabled());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setConnectedFrameEnabled(true);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY(!client.connectedFrameSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.connectedFrameSupported());
    QVERIFY(client.connectedFrameEnabled());
    client.resetConnectedFrameEnabled();
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(!client.connectedFrameEnabled());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changes.count(), 2);
    QVERIFY(!client.dockEnabled());
    client.resetConnectedFrameEnabled();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changes.count(), 2);
  }

  void frameInnerRadiusValidatesPersistsZeroAndResetsIndependently() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.frameInnerRadiusSupported());
    QCOMPARE(client.frameInnerRadius(), 19U);
    QCOMPARE(client.minimumFrameInnerRadius(), 0U);
    QCOMPARE(client.maximumFrameInnerRadius(), 100U);
    QCOMPARE(client.defaultFrameInnerRadius(), 19U);
    client.setFrameRailThickness(66);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameRailThickness(), 66U);
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::frameInnerRadiusChanged);
    client.setFrameInnerRadius(100);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameInnerRadius(), 100U);
    client.setFrameInnerRadius(0);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameInnerRadius(), 0U);
    client.setFrameInnerRadius(101);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidFrameInnerRadius"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("frame-inner-radius"));
    client.setFrameInnerRadius(0);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 2);
    QCOMPARE(client.revision(), 3ULL);
    stopService();
    QTRY_VERIFY(!client.frameInnerRadiusSupported());
    QCOMPARE(client.frameInnerRadius(), 0U);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.frameInnerRadiusSupported());
    QCOMPARE(client.frameInnerRadius(), 0U);
    client.resetFrameInnerRadius();
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameInnerRadius(), 19U);
    client.resetFrameInnerRadius();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(changes.count(), 3);
    QCOMPARE(client.frameRailThickness(), 66U);
    QVERIFY(!client.connectedFrameEnabled());
    QVERIFY(!client.dockEnabled());
  }

  void olderServiceKeepsFrameAndRailAvailableWithoutRadius() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.insert(QStringLiteral("FrameRailThickness"), 66U);
    previous.remove(QStringLiteral("FrameInnerRadius"));
    previous.insert(QStringLiteral("ConnectedFrameEnabled"), true);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.connectedFrameSupported());
    QVERIFY(client.connectedFrameEnabled());
    QVERIFY(client.frameRailThicknessSupported());
    QCOMPARE(client.frameRailThickness(), 66U);
    QVERIFY(!client.frameInnerRadiusSupported());
    QCOMPARE(client.frameInnerRadius(), 19U);
    client.setFrameInnerRadius(0);
    client.resetFrameInnerRadius();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void dockIconSizePersistsWhileDisabledAndPublishesOneChange() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.dockIconSizeSupported() && peer.dockIconSizeSupported());
    QCOMPARE(client.dockIconSize(), 48U);
    QCOMPARE(client.defaultDockIconSize(), 48U);
    QCOMPARE(client.minimumDockIconSize(), 24U);
    QCOMPARE(client.maximumDockIconSize(), 96U);
    QSignalSpy changes(&peer, &HyprShelld::ConfigClient::dockIconSizeChanged);
    for (const auto size : {24U, 96U}) {
      client.setDockIconSize(size);
      QTRY_VERIFY(!client.busy());
      QTRY_COMPARE(peer.dockIconSize(), size);
    }
    for (const auto size : {23U, 97U}) {
      client.setDockIconSize(size);
      QTRY_VERIFY(!client.busy());
      QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockIconSize"));
      QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-icon-size"));
    }
    client.setDockIconSize(96);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changes.count(), 2);
    stopService();
    QTRY_VERIFY(!client.dockIconSizeSupported() && !peer.dockIconSizeSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockIconSizeSupported() && peer.dockIconSizeSupported());
    QCOMPARE(client.dockIconSize(), 96U);
    QVERIFY(!client.dockEnabled());
    client.resetDockIconSize();
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(peer.dockIconSize(), 48U);
    client.resetDockIconSize();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(changes.count(), 3);
  }

  void dockItemSpacingPersistsIndependentlyFromIconSize() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.dockItemSpacingSupported() && peer.dockItemSpacingSupported());
    QCOMPARE(client.dockItemSpacing(), 13U);
    QCOMPARE(client.minimumDockItemSpacing(), 0U);
    QCOMPARE(client.maximumDockItemSpacing(), 32U);
    QCOMPARE(client.defaultDockItemSpacing(), 13U);
    client.setDockIconSize(71);
    QTRY_VERIFY(!client.busy());
    QSignalSpy changes(&peer, &HyprShelld::ConfigClient::dockItemSpacingChanged);
    for (const uint spacing : {32U, 0U}) {
      client.setDockItemSpacing(spacing);
      QTRY_VERIFY(!client.busy());
      QTRY_COMPARE(peer.dockItemSpacing(), spacing);
    }
    client.setDockItemSpacing(33);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockItemSpacing"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-item-spacing"));
    client.setDockItemSpacing(0);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(changes.count(), 2);
    stopService();
    QTRY_VERIFY(!client.dockItemSpacingSupported() && !peer.dockItemSpacingSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockItemSpacingSupported() && peer.dockItemSpacingSupported());
    QCOMPARE(client.dockItemSpacing(), 0U);
    client.resetDockItemSpacing();
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(peer.dockItemSpacing(), 13U);
    client.resetDockItemSpacing();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(changes.count(), 3);
    QCOMPARE(peer.dockIconSize(), 71U);
    QVERIFY(!client.dockEnabled());
  }

  void trayPreferencesPersistAndRejectStaleOrganization() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.trayPreferencesSupported() && peer.trayPreferencesSupported());
    const QVariantMap defaults{{"visibleLimit", 0U}, {"iconSpacing", 8U},
                               {"expansion", "popup"}, {"tint", "none"}, {"tintStrength", 70U},
                               {"order", QStringList{}}, {"hidden", QStringList{}}};
    QCOMPARE(client.trayPreferences(), defaults);
    QSignalSpy changed(&peer, &HyprShelld::ConfigClient::trayPreferencesChanged);
    client.setTrayAppearance(5, 0, "inline", "secondary", 90);
    QVERIFY(client.busy());
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.lastErrorName().isEmpty(), qPrintable(client.lastErrorMessage()));
    QVariantMap expected{{"visibleLimit", 5U}, {"iconSpacing", 0U},
                         {"expansion", "inline"}, {"tint", "secondary"}, {"tintStrength", 90U},
                         {"order", QStringList{}}, {"hidden", QStringList{}}};
    QTRY_COMPARE(peer.trayPreferences(), expected);
    const QStringList order{"Cloud Drive", "Chat", "chat"};
    const QStringList hidden{"Chat"};
    client.setTrayOrganization(order, hidden, {}, {});
    QTRY_VERIFY(!client.busy());
    expected["order"] = order;
    expected["hidden"] = hidden;
    QTRY_COMPARE(peer.trayPreferences(), expected);
    QCOMPARE(changed.count(), 2);

    // A drag begun before another window changed visibility cannot overwrite it.
    peer.setTrayOrganization({"chat", "Cloud Drive", "Chat"}, {}, order, {});
    QTRY_VERIFY(!peer.busy());
    QCOMPARE(peer.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.TrayOrganizationChanged"));
    QCOMPARE(peer.lastErrorOperation(), QStringLiteral("tray-preferences"));
    QCOMPARE(peer.trayPreferences(), expected);
    QCOMPARE(peer.revision(), 2ULL);
    stopService();
    QTRY_VERIFY(!client.trayPreferencesSupported() && !peer.trayPreferencesSupported());
    QCOMPARE(client.trayPreferences(), expected);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.trayPreferencesSupported() && peer.trayPreferencesSupported());
    QCOMPARE(client.trayPreferences(), expected);
    peer.setTrayOrganization(order, {}, order, hidden);
    QTRY_VERIFY(!peer.busy());
    expected["hidden"] = QStringList{};
    QTRY_COMPARE(client.trayPreferences(), expected);
    peer.resetTrayPreferences();
    QTRY_VERIFY(!peer.busy());
    QTRY_COMPARE(client.trayPreferences(), defaults);
    peer.resetTrayPreferences();
    QTRY_VERIFY(!peer.busy());
    QCOMPARE(peer.revision(), 4ULL);
    QCOMPARE(changed.count(), 4);
  }

  void invalidTrayEditsDoNotReachTheService() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.trayPreferencesSupported());
    const auto before = client.trayPreferences();
    QVERIFY(client.isValidTrayId("Cloud Drive"));
    QVERIFY(!client.isValidTrayId(QStringLiteral("A\u202eB")));
    QVERIFY(!client.isValidTrayId("invalid "));
    client.setTrayAppearance(21, 0, "popup", "primary", 100);
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayAppearance"));
    client.setTrayOrganization({"chat", "chat"}, {}, {}, {});
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayOrganization"));
    client.setTrayOrganization({}, {"chat"}, {}, {"bad\nID"});
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("tray-preferences"));
    QCOMPARE(client.trayPreferences(), before);
    QCOMPARE(client.revision(), 0ULL);
  }

  void previousAuthorityCannotEditTrayPreferences() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    for (const auto *key : {"TrayVisibleLimit", "TrayIconSpacing", "TrayExpansion", "TrayTint",
                            "TrayTintStrength", "TrayOrder", "TrayHidden"})
      QCOMPARE(previous.remove(QString::fromLatin1(key)), 1);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.available());
    QVERIFY(client.dockItemSpacingSupported());
    QVERIFY(!client.trayPreferencesSupported());
    QCOMPARE(client.trayPreferences().value("visibleLimit").toUInt(), 0U);
    QCOMPARE(client.trayPreferences().value("iconSpacing").toUInt(), 8U);
    client.setTrayAppearance(4, 6, "inline", "primary", 80);
    client.setTrayOrganization({"chat"}, {}, {}, {});
    client.resetTrayPreferences();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("tray-preferences"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void previousDockAuthorityProvidesSizeWithoutSpacingEdits() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("DockItemSpacing"));
    previous.insert(QStringLiteral("DockIconSize"), 89U);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockIconSizeSupported());
    QCOMPARE(client.dockIconSize(), 89U);
    QVERIFY(!client.dockItemSpacingSupported());
    QCOMPARE(client.dockItemSpacing(), 13U);
    client.setDockItemSpacing(14);
    client.resetDockItemSpacing();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-item-spacing"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void previousDockAuthoritySupportsPinsWithoutSizeEdits() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("DockIconSize"));
    previous.remove(QStringLiteral("DockItemSpacing"));
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockPinDropSupported());
    QVERIFY(!client.dockIconSizeSupported());
    QCOMPARE(client.dockIconSize(), 48U);
    client.setDockIconSize(54);
    client.resetDockIconSize();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-icon-size"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void railThicknessValidatesEndpointsPersistsAndResetsIndependently() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.frameRailThicknessSupported());
    QCOMPARE(client.frameRailThickness(), 8U);
    QCOMPARE(client.minimumFrameRailThickness(), 2U);
    QCOMPARE(client.maximumFrameRailThickness(), 100U);
    QCOMPARE(client.defaultFrameRailThickness(), 8U);
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::frameRailThicknessChanged);
    client.setFrameRailThickness(2);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameRailThickness(), 2U);
    client.setFrameRailThickness(100);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameRailThickness(), 100U);
    for (const uint invalid : {1U, 101U}) {
      client.setFrameRailThickness(invalid);
      QTRY_VERIFY(!client.busy());
      QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidFrameRailThickness"));
      QCOMPARE(client.lastErrorOperation(), QStringLiteral("frame-rail-thickness"));
      QCOMPARE(client.revision(), 2ULL);
    }
    client.setFrameRailThickness(100);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 2);
    QCOMPARE(client.revision(), 2ULL);
    stopService();
    QTRY_VERIFY(!client.frameRailThicknessSupported());
    QCOMPARE(client.frameRailThickness(), 100U);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.frameRailThicknessSupported());
    QCOMPARE(client.frameRailThickness(), 100U);
    client.resetFrameRailThickness();
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.frameRailThickness(), 8U);
    client.resetFrameRailThickness();
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(changes.count(), 3);
    QVERIFY(!client.connectedFrameEnabled());
    QVERIFY(!client.dockEnabled());
  }

  void olderFrameServiceKeepsFrameAvailableWithoutRailThickness() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("FrameRailThickness"));
    previous.remove(QStringLiteral("FrameInnerRadius"));
    previous.insert(QStringLiteral("ConnectedFrameEnabled"), true);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.connectedFrameSupported());
    QVERIFY(client.connectedFrameEnabled());
    QVERIFY(!client.frameRailThicknessSupported());
    QCOMPARE(client.frameRailThickness(), 8U);
    client.setFrameRailThickness(24);
    client.resetFrameRailThickness();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void initialSnapshotCompletesWhenConfigdIsMissing() {
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY(client.initialSnapshotPending());
    QTRY_VERIFY(!client.initialSnapshotPending());
    QVERIFY(!client.available());
    QVERIFY(client.standaloneBarOutput().isEmpty());

    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.standaloneBarOutputSupported());
    QVERIFY(!client.initialSnapshotPending());
  }

  void orderedPinsSurviveRestartAndIdentityBasedEdits() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.dockPinsSupported() && peer.dockPinsSupported());
    QSignalSpy pins(&client, &HyprShelld::ConfigClient::dockPinnedDesktopIdsChanged);
    QSignalSpy first(&client, &HyprShelld::ConfigClient::dockPinnedDesktopIdChanged);
    const auto a = QStringLiteral("a.desktop");
    const auto b = QStringLiteral("b.desktop");
    const auto c = QStringLiteral("c.desktop");

    client.addDockPin(a);
    peer.addDockPin(b);
    const QStringList ab{a, b};
    QTRY_COMPARE(client.dockPinnedDesktopIds(), ab);
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), ab);
    QTRY_VERIFY(!client.busy() && !peer.busy());
    QCOMPARE(first.count(), 1);
    client.addDockPin(b);
    client.removeDockPin(c);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(pins.count(), 2);
    QCOMPARE(client.maximumDockPins(), 64U);
    QVERIFY(client.dockPinReorderSupported());
    client.replaceDockPin(b, a);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinAlreadyPinned"));
    client.replaceDockPin(c, a);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinNotFound"));
    client.removeDockPin(QString());
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockPinnedDesktopId"));
    QCOMPARE(client.revision(), 2ULL);

    stopService();
    QTRY_VERIFY(!client.dockPinsSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockPinsSupported());
    QCOMPARE(client.dockPinnedDesktopIds(), ab);
    client.replaceDockPin(b, c);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{a, c}));
    client.setDockPinnedDesktopId(b);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{b, c}));
    client.setDockPinnedDesktopId(QString());
    QTRY_COMPARE(client.dockPinnedDesktopIds(), QStringList{c});
    client.addDockPin(a);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{c, a}));
    client.removeDockPin(a);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), QStringList{c});
    client.addDockPin(b);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{c, b}));
    client.removeDockPin(c);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), QStringList{b});
    QCOMPARE(client.dockPinnedDesktopId(), b);
    QCOMPARE(client.revision(), 9ULL);
  }

  void dropMovesToCapturedPositionInOneRevision() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.dockPinDropSupported() && peer.dockPinDropSupported());
    const QString a = "a.desktop", b = "b.desktop", c = "c.desktop", d = "d.desktop";
    const QStringList initial{a, b, c, d};
    const QStringList moved{b, c, d, a};
    for (const auto &id : initial)
      client.addDockPin(id);
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), initial);
    QTRY_VERIFY(!client.busy());
    QSignalSpy order(&peer, &HyprShelld::ConfigClient::dockPinnedDesktopIdsChanged);

    client.moveDockPinTo(a, d, initial);
    peer.moveDockPinTo(c, a, initial);
    QTRY_VERIFY(!client.busy() && !peer.busy());
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), moved);
    QCOMPARE(peer.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"));
    QCOMPARE(client.revision(), 5ULL);
    QCOMPARE(order.count(), 1);

    client.moveDockPinTo(a, a, moved);
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.lastErrorName().isEmpty());
    QCOMPARE(client.revision(), 5ULL);
    client.moveDockPinTo(a, "absent.desktop", moved);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"));
    QCOMPARE(order.count(), 1);
    client.moveDockPinTo(a, b, moved);
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), initial);
    QCOMPARE(peer.revision(), 6ULL);
    QCOMPARE(order.count(), 2);

    stopService();
    QTRY_VERIFY(!client.dockPinDropSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockPinDropSupported());
    QCOMPARE(client.dockPinnedDesktopIds(), initial);
    QCOMPARE(client.revision(), 6ULL);
  }

  void earlierReorderAuthorityDoesNotAcceptDropCalls() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto old = snapshot.value();
    old.remove(QStringLiteral("DockPinDropSupported"));
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, old);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockPinReorderSupported());
    QVERIFY(!client.dockPinDropSupported());
    client.moveDockPinTo("a.desktop", "b.desktop", {"a.desktop", "b.desktop"});
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void movesAdjacentPinsWithoutRetargetingOrDroppingOlderViews() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.dockPinReorderSupported() && peer.dockPinReorderSupported());
    const QString a = "a.desktop", b = "b.desktop", c = "c.desktop";
    client.addDockPin(a);
    client.addDockPin(b);
    client.addDockPin(c);
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), (QStringList{a,b,c}));
    QTRY_VERIFY(!client.busy());
    QDBusInterface authority(busName, objectPath, interfaceName, bus_);
    QCOMPARE(authority.property("DockPins").toStringList(), (QStringList{a,b,c}));
    QCOMPARE(authority.property("DockPinnedDesktopIds").toStringList(), (QStringList{a,b}));

    client.moveDockPinBefore(c,a);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"));
    QCOMPARE(client.revision(), 3ULL);
    client.moveDockPinBefore(c,b);
    peer.moveDockPinBefore(c,b);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{a,c,b}));
    QTRY_COMPARE(peer.dockPinnedDesktopIds(), (QStringList{a,c,b}));
    QTRY_VERIFY(!client.busy() && !peer.busy());
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(authority.property("DockPinnedDesktopIds").toStringList(), (QStringList{a,c}));
    QCOMPARE(authority.property("DockPinnedDesktopId").toString(), a);
    peer.removeDockPin(a);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{c,b}));
    client.moveDockPinBefore(c,a);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinOrderChanged"));
    client.moveDockPinBefore(b,c);
    QTRY_COMPARE(client.dockPinnedDesktopIds(), (QStringList{b,c}));
    stopService();
    QTRY_COMPARE(client.maximumDockPins(), 0U);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_COMPARE(client.maximumDockPins(), 64U);
    QCOMPARE(client.dockPinnedDesktopIds(), (QStringList{b,c}));
    QCOMPARE(client.dockPinnedDesktopId(), b);
  }

  void addingPastTheAdvertisedDockPinLimitPreservesTheOrder() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_COMPARE(client.maximumDockPins(), 64U);
    QStringList pins;
    for (uint index = 0; index < client.maximumDockPins(); ++index) {
      pins.append(QStringLiteral("app-%1.desktop").arg(index));
      client.addDockPin(pins.last());
    }
    QTRY_COMPARE(client.dockPinnedDesktopIds(), pins);
    client.addDockPin(QStringLiteral("overflow.desktop"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.DockPinLimitReached"));
    QCOMPARE(client.dockPinnedDesktopIds(), pins);
    QCOMPARE(client.revision(), 64ULL);
  }

  void olderTwoPinAuthorityKeepsItsLimitAndDisablesReordering() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto old = snapshot.value();
    const QStringList pins{"a.desktop", "b.desktop"};
    old.remove(QStringLiteral("DockPinDropSupported"));
    old.remove(QStringLiteral("MaximumDockPins"));
    old.remove(QStringLiteral("DockPins"));
    old.insert(QStringLiteral("DockPinnedDesktopIds"), pins);
    old.insert(QStringLiteral("DockPinnedDesktopId"), pins.first());
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, old);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockPinsSupported());
    QCOMPARE(client.maximumDockPins(), 2U);
    QVERIFY(!client.dockPinReorderSupported());
    QCOMPARE(client.dockPinnedDesktopIds(), pins);
    client.moveDockPinBefore(pins.last(), pins.first());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void singlePinAuthorityStillProjectsItsPin() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    const auto app = QStringLiteral("mail.desktop");
    auto single = snapshot.value();
    single.remove(QStringLiteral("DockPinDropSupported"));
    single.remove(QStringLiteral("MaximumDockPins"));
    single.remove(QStringLiteral("DockPins"));
    single.remove(QStringLiteral("DockPinnedDesktopIds"));
    single.insert(QStringLiteral("DockPinnedDesktopId"), app);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, single);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockPinSupported());
    QCOMPARE(client.dockPinnedDesktopIds(), QStringList{app});
    QCOMPARE(client.maximumDockPins(), 1U);
    QVERIFY(!client.dockPinReorderSupported());
    QVERIFY(!client.dockPinsSupported());
    client.addDockPin(QStringLiteral("second.desktop"));
    client.replaceDockPin(app, QStringLiteral("second.desktop"));
    client.removeDockPin(app);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void dockPinPersistsIndependentlyOfLauncherFavorites() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.dockPinSupported());
    QVERIFY(client.dockPinnedDesktopId().isEmpty());
    const QStringList favorites{QStringLiteral("mail.desktop")};
    client.setLauncherFavoriteDesktopIds(favorites);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.launcherFavoriteDesktopIds(), favorites);
    QSignalSpy pins(&client, &HyprShelld::ConfigClient::dockPinnedDesktopIdChanged);
    const QString app = QStringLiteral("org.example.Notes.desktop");
    client.setDockPinnedDesktopId(app);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.dockPinnedDesktopId(), app);
    QCOMPARE(client.revision(), 2ULL);
    client.setDockPinnedDesktopId(app);
    QTRY_VERIFY(!client.busy());
    for (const auto &invalid : {QStringLiteral("io.github.CoastLineSec.HyprShelld.Settings.desktop"),
                                QStringLiteral("/tmp/app.desktop"), QStringLiteral("app"),
                                QString(530, u'x') + QStringLiteral(".desktop"),
                                QStringLiteral("bad\napp.desktop")}) {
      client.setDockPinnedDesktopId(invalid);
      QTRY_VERIFY(!client.busy());
      QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockPinnedDesktopId"));
      QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-pin"));
    }
    QCOMPARE(pins.count(), 1);
    QCOMPARE(client.revision(), 2ULL);
    stopService();
    QTRY_VERIFY(!client.dockPinSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.dockPinSupported());
    QCOMPARE(client.dockPinnedDesktopId(), app);
    client.setDockPinnedDesktopId(QString());
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.dockPinnedDesktopId().isEmpty());
    QCOMPARE(client.launcherFavoriteDesktopIds(), favorites);
    QCOMPARE(client.revision(), 3ULL);
    QVERIFY(!client.dockEnabled());
  }

  void standaloneDockEdgePublishesPersistsAndResets() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.standaloneDockEdgeSupported() && peer.standaloneDockEdgeSupported());
    QCOMPARE(client.standaloneDockEdge(), QStringLiteral("bottom"));
    QSignalSpy changed(&peer, &HyprShelld::ConfigClient::standaloneDockEdgeChanged);
    client.setStandaloneDockEdge(QStringLiteral("left"));
    QTRY_COMPARE(peer.standaloneDockEdge(), QStringLiteral("left"));
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockEdge(QStringLiteral("diagonal"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneDockEdge"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-dock-edge"));
    client.setStandaloneDockEdge(QStringLiteral("left"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(changed.count(), 1);
    stopService();
    QTRY_VERIFY(!client.standaloneDockEdgeSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.standaloneDockEdgeSupported() && peer.standaloneDockEdgeSupported());
    QCOMPARE(client.standaloneDockEdge(), QStringLiteral("left"));
    client.setStandaloneDockEdge(QStringLiteral("bottom"));
    QTRY_COMPARE(peer.standaloneDockEdge(), QStringLiteral("bottom"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changed.count(), 2);
  }

  void panelPlacementAcrossMixedDisplaysAndRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.standaloneBarEdgeSupported() && peer.dockVisibilityModeSupported());
    const QString occupied = QStringLiteral("org.hyprshelld.Config1.Error.EdgeOccupied");
    QCOMPARE(client.edgeConflict("dock", false, "bottom"), QString());
    QVERIFY(client.edgeConflict("dock", false, "top").contains("bar"));
    client.setDockEnabled(true);
    QTRY_VERIFY(peer.dockEnabled() && !client.busy());
    client.setStandaloneDockEdge("top");
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QCOMPARE(client.revision(), 1ULL);

    client.setStandaloneBarOutput("DP-1");
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockOutput("DP-2");
    QTRY_VERIFY(!client.busy());
    QVERIFY(client.edgeConflict("dock", false, "top").isEmpty());
    client.setStandaloneDockEdge("top");
    QTRY_VERIFY(peer.standaloneDockEdge() == "top" && !client.busy());
    client.setStandaloneBarOutput("");
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QVERIFY(client.lastErrorMessage().contains("DP-2"));
    QCOMPARE(client.standaloneBarOutput(), QStringLiteral("DP-1"));

    client.setConnectedFrameOutput("DP-2");
    QTRY_VERIFY(!client.busy());
    client.setConnectedFrameEnabled(true);
    QTRY_VERIFY(!client.busy());
    client.setStandaloneBarOutput("");
    QTRY_VERIFY(peer.standaloneBarOutput().isEmpty() && !client.busy());
    const auto revision = client.revision();
    client.setConnectedFrameOutput("DP-1");
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QCOMPARE(client.revision(), revision);
    client.setConnectedFrameEnabled(false);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QVERIFY(peer.connectedFrameEnabled());
    client.setConnectedFrameBarEdge("left");
    QTRY_VERIFY(!client.busy());
    client.setConnectedFrameDockEdge("right");
    QTRY_VERIFY(peer.connectedFrameDockEdge() == "right" && !client.busy());
    QVERIFY(client.edgeConflict("dock", true, "left").contains("DP-2"));
    QVERIFY(client.edgeConflict("bar", true, "right").contains("dock"));
    client.setConnectedFrameBarEdge("right");
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QCOMPARE(peer.connectedFrameBarEdge(), QStringLiteral("left"));

    client.setDockEnabled(false);
    QTRY_VERIFY(!client.busy());
    client.setConnectedFrameEnabled(false);
    QTRY_VERIFY(!client.busy());
    client.setDockEnabled(true);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), occupied);
    QVERIFY(!client.dockEnabled());
    client.setStandaloneBarEdge("bottom");
    QTRY_VERIFY(!client.busy());
    client.setDockEnabled(true);
    QTRY_VERIFY(peer.dockEnabled() && !client.busy());
    client.setDockVisibilityMode("auto-hide");
    QTRY_VERIFY(peer.dockVisibilityMode() == "auto-hide" && !client.busy());
    client.setDockVisibilityMode("dodge");
    QTRY_VERIFY(peer.dockVisibilityMode() == "dodge" && !client.busy());
    client.setDockVisibilityMode("invalid");
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidDockVisibilityMode"));

    stopService();
    QTRY_VERIFY(!peer.available());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(peer.dockVisibilityModeSupported());
    QCOMPARE(peer.dockVisibilityMode(), QStringLiteral("dodge"));
    QCOMPARE(peer.standaloneBarEdge(), QStringLiteral("bottom"));
    QCOMPARE(peer.standaloneDockEdge(), QStringLiteral("top"));
    QCOMPARE(peer.connectedFrameBarEdge(), QStringLiteral("left"));
    QCOMPARE(peer.connectedFrameDockEdge(), QStringLiteral("right"));
  }

  void standaloneBarAutoHidePersistsAndPropagates() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client;
    HyprShelld::ConfigClient peer;
    QTRY_VERIFY(client.standaloneBarAutoHideSupported() && peer.standaloneBarAutoHideSupported());
    QVERIFY(!client.standaloneBarAutoHide());
    QVERIFY(!peer.standaloneBarAutoHide());
    client.setStandaloneBarAutoHide(true);
    QTRY_VERIFY(peer.standaloneBarAutoHide() && !client.busy());
    client.setStandaloneBarAutoHide(false);
    QTRY_VERIFY(!peer.standaloneBarAutoHide() && !client.busy());
    client.setStandaloneBarAutoHide(true);
    QTRY_VERIFY(peer.standaloneBarAutoHide() && !client.busy());
    stopService();
    QTRY_VERIFY(!peer.available());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(peer.standaloneBarAutoHideSupported() && peer.standaloneBarAutoHide());
  }

  void standaloneBarVisibilityTracksLegacyWritesAndSurvivesRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.standaloneBarVisibilityModeSupported() && peer.standaloneBarVisibilityModeSupported());
    QSignalSpy changes(&peer, &HyprShelld::ConfigClient::panelPreferencesChanged);
    QCOMPARE(peer.standaloneBarVisibilityMode(), QStringLiteral("always"));
    client.setStandaloneBarVisibilityMode(QStringLiteral("dodge"));
    QTRY_VERIFY(peer.standaloneBarVisibilityMode() == QStringLiteral("dodge") && !client.busy());
    QVERIFY(peer.standaloneBarAutoHide());
    QCOMPARE(peer.dockVisibilityMode(), QStringLiteral("always"));
    client.setStandaloneBarVisibilityMode(QStringLiteral("dodge"));
    QTRY_VERIFY(!client.busy());
    client.setStandaloneBarVisibilityMode(QStringLiteral("invalid"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneBarVisibilityMode"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-bar-visibility-mode"));
    QCOMPARE(peer.revision(), 1ULL);
    QCOMPARE(changes.count(), 1);
    stopService();
    QTRY_VERIFY(!peer.available() && !client.available());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(peer.standaloneBarVisibilityModeSupported() && client.standaloneBarAutoHideSupported());
    QCOMPARE(peer.standaloneBarVisibilityMode(), QStringLiteral("dodge"));
    client.setStandaloneBarAutoHide(true);
    QTRY_VERIFY(peer.standaloneBarVisibilityMode() == QStringLiteral("auto-hide") && !client.busy());
    QVERIFY(peer.standaloneBarAutoHide());
    client.setStandaloneBarAutoHide(false);
    QTRY_VERIFY(peer.standaloneBarVisibilityMode() == QStringLiteral("always") && !client.busy());
    QVERIFY(!peer.standaloneBarAutoHide());
    QCOMPARE(peer.revision(), 3ULL);
  }

  void previousAuthorityCanStillEditTwoBarVisibilityChoices() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("StandaloneBarVisibilityMode"));
    previous.insert(QStringLiteral("StandaloneBarAutoHide"), true);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.standaloneBarAutoHideSupported());
    QVERIFY(!client.standaloneBarVisibilityModeSupported());
    QCOMPARE(client.standaloneBarVisibilityMode(), QStringLiteral("auto-hide"));
    client.setStandaloneBarVisibilityMode(QStringLiteral("dodge"));
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-bar-visibility-mode"));
    for (const auto &mode : {QStringLiteral("always"), QStringLiteral("auto-hide")}) {
      client.setStandaloneBarVisibilityMode(mode);
      QTRY_VERIFY(!client.busy() && client.standaloneBarVisibilityMode() == mode);
      QCOMPARE(client.standaloneBarAutoHide(), mode == QStringLiteral("auto-hide"));
    }
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void olderAuthorityClearsStandaloneBarAutoHide() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.standaloneBarAutoHideSupported());
    client.setStandaloneBarAutoHide(true);
    QTRY_VERIFY(client.standaloneBarAutoHide() && !client.busy());

    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    QCOMPARE(previous.remove(QStringLiteral("StandaloneBarVisibilityMode")), 1);
    QCOMPARE(previous.remove(QStringLiteral("StandaloneBarAutoHide")), 1);
    stopService();
    QTRY_VERIFY(!client.available());
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    QTRY_VERIFY(client.available());
    QVERIFY(client.standaloneBarEdgeSupported());
    QVERIFY(!client.standaloneBarAutoHideSupported());
    QVERIFY(!client.standaloneBarAutoHide());
    client.setStandaloneBarAutoHide(true);
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-bar-auto-hide"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void connectedFrameOutputPersistsAndResetsIndependentlyFromStandaloneOutputs() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.connectedFrameOutputSupported() && peer.connectedFrameOutputSupported());
    QVERIFY(client.connectedFrameOutput().isEmpty());
    const auto bar = QStringLiteral("eDP-1");
    const auto dock = QStringLiteral("HDMI-A-1");
    const auto frame = QStringLiteral("DP-4");
    client.setStandaloneBarOutput(bar);
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockOutput(dock);
    QTRY_VERIFY(!client.busy());
    QSignalSpy changed(&peer, &HyprShelld::ConfigClient::connectedFrameOutputChanged);
    client.setConnectedFrameOutput(frame);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(peer.connectedFrameOutput(), frame);
    QCOMPARE(peer.standaloneBarOutput(), bar);
    QCOMPARE(peer.standaloneDockOutput(), dock);
    client.setConnectedFrameOutput(QStringLiteral("HDMI/A"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidConnectedFrameOutput"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("connected-frame-output"));
    client.setConnectedFrameOutput(frame);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(changed.count(), 1);
    stopService();
    QTRY_VERIFY(!client.connectedFrameOutputSupported() && !peer.connectedFrameOutputSupported());
    QCOMPARE(client.connectedFrameOutput(), frame);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.connectedFrameOutputSupported() && peer.connectedFrameOutputSupported());
    QCOMPARE(client.connectedFrameOutput(), frame);
    client.setConnectedFrameOutput(QString());
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(peer.connectedFrameOutput().isEmpty());
    QCOMPARE(peer.standaloneBarOutput(), bar);
    QCOMPARE(peer.standaloneDockOutput(), dock);
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(changed.count(), 2);
  }

  void standaloneDockOutputPersistsAndResetsIndependentlyFromBar() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    HyprShelld::ConfigClient peer(bus_, nullptr);
    QTRY_VERIFY(client.standaloneDockOutputSupported() && peer.standaloneDockOutputSupported());
    QVERIFY(client.standaloneDockOutput().isEmpty());
    const auto bar = QStringLiteral("eDP-1");
    const auto dock = QStringLiteral("HDMI-A-1");
    client.setStandaloneBarOutput(bar);
    QTRY_VERIFY(!client.busy());
    QSignalSpy changed(&peer, &HyprShelld::ConfigClient::standaloneDockOutputChanged);
    client.setStandaloneDockOutput(dock);
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(peer.standaloneDockOutput(), dock);
    QCOMPARE(peer.standaloneBarOutput(), bar);
    client.setStandaloneDockOutput(QStringLiteral("HDMI/A"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneDockOutput"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-dock-output"));
    client.setStandaloneDockOutput(dock);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(changed.count(), 1);
    stopService();
    QTRY_VERIFY(!client.standaloneDockOutputSupported() && !peer.standaloneDockOutputSupported());
    QCOMPARE(client.standaloneDockOutput(), dock);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.standaloneDockOutputSupported() && peer.standaloneDockOutputSupported());
    QCOMPARE(client.standaloneDockOutput(), dock);
    client.setStandaloneDockOutput(QString());
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(peer.standaloneDockOutput().isEmpty());
    QCOMPARE(peer.standaloneBarOutput(), bar);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(changed.count(), 2);
  }

  void olderAuthorityFallsBackToBottomWithoutLosingFrameAssignment() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.standaloneDockEdgeSupported());
    client.setConnectedFrameOutput(QStringLiteral("DP-1"));
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockEdge(QStringLiteral("left"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.standaloneDockEdge(), QStringLiteral("left"));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("StandaloneDockEdge"));
    stopService();
    QTRY_VERIFY(!client.available());
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    QTRY_VERIFY(client.available());
    QVERIFY(!client.standaloneDockEdgeSupported());
    QCOMPARE(client.standaloneDockEdge(), QStringLiteral("bottom"));
    QVERIFY(client.connectedFrameOutputSupported());
    QCOMPARE(client.connectedFrameOutput(), QStringLiteral("DP-1"));
    client.setStandaloneDockEdge(QStringLiteral("left"));
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-dock-edge"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void olderAuthorityClearsTheFrameFilterAndKeepsStandaloneAssignments() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.connectedFrameOutputSupported());
    client.setStandaloneBarOutput(QStringLiteral("eDP-1"));
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockOutput(QStringLiteral("HDMI-A-1"));
    QTRY_VERIFY(!client.busy());
    client.setConnectedFrameOutput(QStringLiteral("DP-1"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.connectedFrameOutput(), QStringLiteral("DP-1"));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("ConnectedFrameOutput"));
    stopService();
    QTRY_VERIFY(!client.available());
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    QTRY_VERIFY(client.available());
    QVERIFY(!client.connectedFrameOutputSupported());
    QVERIFY(client.connectedFrameOutput().isEmpty());
    QVERIFY(client.standaloneDockOutputSupported());
    QCOMPARE(client.standaloneDockOutput(), QStringLiteral("HDMI-A-1"));
    QVERIFY(client.standaloneBarOutputSupported());
    QCOMPARE(client.standaloneBarOutput(), QStringLiteral("eDP-1"));
    client.setConnectedFrameOutput(QStringLiteral("DP-2"));
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("connected-frame-output"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void olderAuthorityClearsTheDockFilterAndKeepsTheBarFilter() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.standaloneDockOutputSupported());
    client.setStandaloneBarOutput(QStringLiteral("eDP-1"));
    QTRY_VERIFY(!client.busy());
    client.setStandaloneDockOutput(QStringLiteral("DP-1"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.standaloneDockOutput(), QStringLiteral("DP-1"));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("StandaloneDockOutput"));
    stopService();
    QTRY_VERIFY(!client.available());
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    QTRY_VERIFY(client.available());
    QVERIFY(!client.standaloneDockOutputSupported());
    QVERIFY(client.standaloneDockOutput().isEmpty());
    QVERIFY(client.standaloneBarOutputSupported());
    QCOMPARE(client.standaloneBarOutput(), QStringLiteral("eDP-1"));
    client.setStandaloneDockOutput(QStringLiteral("DP-2"));
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("standalone-dock-output"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void standaloneBarOutputPersistsAcrossConfigdRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY(client.initialSnapshotPending());
    QTRY_VERIFY(client.standaloneBarOutputSupported());
    QVERIFY(!client.initialSnapshotPending());
    QVERIFY(client.standaloneBarOutput().isEmpty());
    const auto output = QStringLiteral("DP-2");
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::standaloneBarOutputChanged);
    client.setStandaloneBarOutput(output);
    QTRY_COMPARE(client.standaloneBarOutput(), output);
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.revision(), 1ULL);
    client.setStandaloneBarOutput(output);
    QTRY_VERIFY(!client.busy());
    client.setStandaloneBarOutput(QStringLiteral("DP/2"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidStandaloneBarOutput"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(changes.count(), 1);
    stopService();
    QTRY_VERIFY(!client.standaloneBarOutputSupported());
    QVERIFY(!client.initialSnapshotPending());
    QCOMPARE(client.standaloneBarOutput(), output);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.standaloneBarOutputSupported());
    QCOMPARE(client.standaloneBarOutput(), output);
    client.setStandaloneBarOutput(QString());
    QTRY_VERIFY(!client.busy());
    QTRY_VERIFY(client.standaloneBarOutput().isEmpty());
    QCOMPARE(client.revision(), 2ULL);
  }

  void barAttachmentModeSavesResetsAndRejectsInvalidValues() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.barAttachmentModeSupported());
    QCOMPARE(client.barAttachmentMode(), QStringLiteral("automatic"));
    QSignalSpy changes(&client, &HyprShelld::ConfigClient::barAttachmentModeChanged);
    client.setBarAttachmentMode(QStringLiteral("always-attached"));
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.barAttachmentMode(), QStringLiteral("always-attached"));
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setBarAttachmentMode(QStringLiteral("always-attached"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(changes.count(), 1);
    QCOMPARE(client.revision(), 1ULL);
    client.setBarAttachmentMode(QStringLiteral("floating"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("bar-attachment-mode"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidBarAttachmentMode"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(client.barAttachmentMode(), QStringLiteral("always-attached"));
    stopService();
    QTRY_VERIFY(!client.barAttachmentModeSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(client.barAttachmentModeSupported());
    QCOMPARE(client.barAttachmentMode(), QStringLiteral("always-attached"));
    client.resetBarAttachmentMode();
    QTRY_VERIFY(!client.busy());
    QTRY_COMPARE(client.barAttachmentMode(), QStringLiteral("automatic"));
    QCOMPARE(client.revision(), 2ULL);
  }

  void idleLockPreferencesSaveConflictResetAndReconnect() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.idleLockSettingsSupported());
    QCOMPARE(client.idleLockSettings(), HyprShelld::idleLockConfigToObject(HyprShelld::IdleLockConfig()).toVariantMap());
    const HyprShelld::IdleLockConfig settings{true, 31, false};
    const auto values = HyprShelld::idleLockConfigToObject(settings).toVariantMap();
    QSignalSpy saved(&client, &HyprShelld::ConfigClient::idleLockMutationFinished);
    client.setIdleLockSettings(values, client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_COMPARE(client.idleLockSettings(), values);
    QCOMPARE(client.revisionToken(), QStringLiteral("1"));
    client.setIdleLockSettings(values, client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QCOMPARE(client.revisionToken(), QStringLiteral("1"));
    client.resetIdleLockSettings(QStringLiteral("0"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("idle-lock"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    client.setIdleLockSettings(values, QStringLiteral("01"));
    QCOMPARE(saved.count(), 1);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision"));
    auto invalid = values;
    invalid.insert(QStringLiteral("timeoutMinutes"), 0);
    client.setIdleLockSettings(invalid, client.revisionToken());
    QCOMPARE(saved.count(), 1);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidIdleLock"));
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY(!client.idleLockSettingsSupported());
    QCOMPARE(client.idleLockSettings(), values);
    client.resetIdleLockSettings(client.revisionToken());
    QCOMPARE(saved.count(), 1);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.idleLockSettingsSupported());
    QCOMPARE(client.idleLockSettings(), values);
    QCOMPARE(client.revisionToken(), QStringLiteral("1"));
    client.resetIdleLockSettings(client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_COMPARE(client.idleLockSettings(), HyprShelld::idleLockConfigToObject(HyprShelld::IdleLockConfig()).toVariantMap());
    QCOMPARE(client.revisionToken(), QStringLiteral("2"));
  }

  void applicationThemesFollowSavedChangesAndServiceRestarts() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient settings(bus_, nullptr);
    HyprShelld::ConfigClient app(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(settings.applicationThemesSupported() && app.applicationThemesSupported(), 3000);
    QVERIFY(!settings.applicationThemesEnabled());
    QSignalSpy changed(&app, &HyprShelld::ConfigClient::applicationThemesEnabledChanged);
    QSignalSpy saved(&settings, &HyprShelld::ConfigClient::applicationThemesSaveFinished);
    settings.setApplicationThemesEnabled(true);
    QVERIFY(!settings.applicationThemesEnabled());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(app.applicationThemesEnabled(), 3000);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(app.revision(), 1ULL);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!app.available() && !settings.available(), 3000);
    QVERIFY(!settings.applicationThemesSupported());
    settings.setApplicationThemesEnabled(false);
    QCOMPARE(saved.count(), 1);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QCOMPARE(settings.lastErrorOperation(), QStringLiteral("application-themes"));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(settings.applicationThemesSupported() && app.applicationThemesSupported(), 3000);
    QVERIFY(settings.applicationThemesEnabled());
    QCOMPARE(changed.count(), 1);
    settings.setApplicationThemesEnabled(false);
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!app.applicationThemesEnabled(), 3000);
    QCOMPARE(app.revision(), 2ULL);
    QCOMPARE(changed.count(), 2);
  }

  void mapProviderIsSharedAcrossApplicationsAndSavesReportFailure() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient settings(bus_, nullptr);
    HyprShelld::ConfigClient app(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(settings.mapProviderSupported() && app.mapProviderSupported(), 3000);
    QCOMPARE(app.mapProvider(), QStringLiteral("ask"));
    QSignalSpy changed(&app, &HyprShelld::ConfigClient::mapProviderChanged);
    QSignalSpy saved(&settings, &HyprShelld::ConfigClient::mapProviderSaveFinished);
    settings.setMapProvider(QStringLiteral("apple"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_COMPARE_WITH_TIMEOUT(app.mapProvider(), QStringLiteral("apple"), 3000);
    QCOMPARE(changed.count(), 1);
    settings.setMapProvider(QStringLiteral("unrecognized"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QCOMPARE(settings.lastErrorOperation(), QStringLiteral("map-provider"));
    QCOMPARE(settings.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidMapProvider"));
    QCOMPARE(settings.mapProvider(), QStringLiteral("apple"));

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!app.available() && !settings.available(), 3000);
    QVERIFY(!app.mapProviderSupported());
    settings.resetMapProvider();
    QCOMPARE(saved.count(), 1);
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(settings.mapProviderSupported() && app.mapProviderSupported(), 3000);
    QCOMPARE(app.mapProvider(), QStringLiteral("apple"));
    QCOMPARE(changed.count(), 1);
    settings.resetMapProvider();
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QVERIFY(saved.takeFirst().at(0).toBool());
    QTRY_COMPARE_WITH_TIMEOUT(app.mapProvider(), QStringLiteral("ask"), 3000);
    QCOMPARE(changed.count(), 2);
  }

  void controlStyleFollowsOtherClientsAndSurvivesServiceRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient settings(bus_, nullptr);
    HyprShelld::ConfigClient app(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(settings.controlStyleSupported() && app.controlStyleSupported(), 3000);
    QCOMPARE(app.controlStyle(), QStringLiteral("simple"));
    QSignalSpy changed(&app, &HyprShelld::ConfigClient::controlStyleChanged);
    settings.setControlStyle(QStringLiteral("structured"));
    QTRY_COMPARE_WITH_TIMEOUT(app.controlStyle(), QStringLiteral("structured"), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(!settings.busy(), 3000);
    QCOMPARE(settings.controlStyle(), app.controlStyle());
    QCOMPARE(changed.count(), 1);
    settings.setControlStyle(QStringLiteral("unrecognized"));
    QTRY_VERIFY_WITH_TIMEOUT(!settings.busy(), 3000);
    QCOMPARE(settings.lastErrorOperation(), QStringLiteral("control-style"));
    QCOMPARE(settings.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidControlStyle"));
    QCOMPARE(settings.controlStyle(), QStringLiteral("structured"));

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!app.available() && !settings.available(), 3000);
    QVERIFY(!app.controlStyleSupported());
    QCOMPARE(app.controlStyle(), QStringLiteral("structured"));
    settings.resetControlStyle();
    QVERIFY(!settings.busy());
    QCOMPARE(settings.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(settings.controlStyleSupported() && app.controlStyleSupported(), 3000);
    QCOMPARE(app.controlStyle(), QStringLiteral("structured"));
    QCOMPARE(changed.count(), 1);
    HyprShelld::ConfigClient restarted(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(restarted.controlStyleSupported(), 3000);
    QCOMPARE(restarted.controlStyle(), QStringLiteral("structured"));
    settings.resetControlStyle();
    QTRY_COMPARE_WITH_TIMEOUT(app.controlStyle(), QStringLiteral("simple"), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(restarted.controlStyle(), QStringLiteral("simple"), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(!settings.busy(), 3000);
    QVERIFY(settings.lastErrorName().isEmpty());
    QCOMPARE(changed.count(), 2);
    QCOMPARE(app.revision(), 2ULL);
  }

  void sharedPresentationSavesResetsConflictsAndReconnects() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.sharedTypographySupported());
    QVERIFY(client.lockLoginSettingsSupported());
    QVERIFY(client.timeShowSecondsSupported());
    QVERIFY(!client.timeShowSeconds());
    QSignalSpy typography(&client, &HyprShelld::ConfigClient::sharedTypographyMutationFinished);
    QSignalSpy layoutSaved(&client, &HyprShelld::ConfigClient::lockLoginMutationFinished);
    client.setSharedTypography(QStringLiteral("Manrope"), QStringLiteral("Adwaita"), client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(typography.count(), 1, 3000);
    QVERIFY(typography.takeFirst().at(0).toBool());
    QTRY_COMPARE(client.fontFamily(), QStringLiteral("Manrope"));
    QCOMPARE(client.iconTheme(), QStringLiteral("Adwaita"));
    auto layout = HyprShelld::LockLoginConfig();
    layout.backgroundDim = 0.5;
    client.setLockLoginSettings(HyprShelld::lockLoginConfigToObject(layout).toVariantMap(), client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(layoutSaved.count(), 1, 3000);
    QVERIFY(layoutSaved.takeFirst().at(0).toBool());
    QTRY_COMPARE(client.lockLoginSettings(), HyprShelld::lockLoginConfigToObject(layout).toVariantMap());
    client.resetLockLoginSettings(QStringLiteral("0"));
    QTRY_COMPARE_WITH_TIMEOUT(layoutSaved.count(), 1, 3000);
    QVERIFY(!layoutSaved.takeFirst().at(0).toBool());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    client.setTimeShowSeconds(true);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_VERIFY(client.timeShowSeconds());
    const auto revision = client.revision();
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY(!client.sharedTypographySupported());
    QVERIFY(!client.lockLoginSettingsSupported());
    QVERIFY(!client.timeShowSecondsSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.revision(), revision);
    QVERIFY(client.timeShowSeconds());
    QCOMPARE(client.fontFamily(), QStringLiteral("Manrope"));
    client.resetTimePreferences();
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_VERIFY(!client.timeShowSeconds());
    client.resetSharedTypography(client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(typography.count(), 1, 3000);
    QVERIFY(typography.takeFirst().at(0).toBool());
    QTRY_VERIFY(client.fontFamily().isEmpty());
    QVERIFY(client.iconTheme().isEmpty());
    client.resetLockLoginSettings(client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(layoutSaved.count(), 1, 3000);
    QVERIFY(layoutSaved.takeFirst().at(0).toBool());
    QTRY_COMPARE(client.lockLoginSettings(), HyprShelld::lockLoginConfigToObject(HyprShelld::LockLoginConfig()).toVariantMap());
  }

  void olderServiceDisablesSharedPresentationWrites() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto oldProperties = snapshot.value();
    for (const auto &key : {QStringLiteral("ApplicationThemesEnabled"), QStringLiteral("MapProvider"),
                           QStringLiteral("ControlStyle"), QStringLiteral("FontFamily"), QStringLiteral("IconTheme"),
                           QStringLiteral("TimeShowSeconds"), QStringLiteral("LockLoginSettingsJson"),
                           QStringLiteral("IdleLockSettingsJson"), QStringLiteral("BarAttachmentMode"),
                           QStringLiteral("DockPinnedDesktopId"), QStringLiteral("DockPinnedDesktopIds"),
                           QStringLiteral("DockPinDropSupported"), QStringLiteral("MaximumDockPins"),
                           QStringLiteral("DockPins"), QStringLiteral("DockIconSize"), QStringLiteral("DockItemSpacing"),
                           QStringLiteral("StandaloneBarOutput"), QStringLiteral("StandaloneDockOutput"),
                           QStringLiteral("ConnectedFrameOutput"),
                           QStringLiteral("DockEnabled"), QStringLiteral("ConnectedFrameEnabled"),
                           QStringLiteral("FrameRailThickness"), QStringLiteral("FrameInnerRadius")})
      oldProperties.remove(key);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, oldProperties);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.timePreferencesSupported());
    QVERIFY(!client.applicationThemesSupported());
    QVERIFY(!client.applicationThemesEnabled());
    QSignalSpy themesSaved(&client, &HyprShelld::ConfigClient::applicationThemesSaveFinished);
    client.setApplicationThemesEnabled(true);
    QCOMPARE(themesSaved.count(), 1);
    QVERIFY(!themesSaved.takeFirst().at(0).toBool());
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("application-themes"));
    QVERIFY(!client.applicationThemesEnabled());
    QVERIFY(!client.mapProviderSupported());
    QCOMPARE(client.mapProvider(), QStringLiteral("ask"));
    QSignalSpy saved(&client, &HyprShelld::ConfigClient::mapProviderSaveFinished);
    client.setMapProvider(QStringLiteral("google"));
    QVERIFY(!saved.takeFirst().at(0).toBool());
    QVERIFY(!client.controlStyleSupported());
    QCOMPARE(client.controlStyle(), QStringLiteral("simple"));
    client.setControlStyle(QStringLiteral("fluid"));
    client.resetControlStyle();
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("control-style"));
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QVERIFY(!client.connectedFrameSupported());
    QVERIFY(!client.connectedFrameEnabled());
    client.setConnectedFrameEnabled(true);
    client.resetConnectedFrameEnabled();
    QVERIFY(!client.dockPinSupported());
    QVERIFY(!client.dockPinsSupported());
    QVERIFY(client.dockPinnedDesktopIds().isEmpty());
    QVERIFY(client.dockPinnedDesktopId().isEmpty());
    client.setDockPinnedDesktopId(QStringLiteral("mail.desktop"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("dock-pin"));
    QVERIFY(!client.dockSupported());
    QVERIFY(!client.dockEnabled());
    client.setDockEnabled(true);
    client.resetDockEnabled();
    QVERIFY(!client.standaloneBarOutputSupported());
    QVERIFY(client.standaloneBarOutput().isEmpty());
    client.setStandaloneBarOutput(QStringLiteral("DP-2"));
    QVERIFY(!client.barAttachmentModeSupported());
    QCOMPARE(client.barAttachmentMode(), QStringLiteral("automatic"));
    client.setBarAttachmentMode(QStringLiteral("always-attached"));
    client.resetBarAttachmentMode();
    QVERIFY(!client.sharedTypographySupported());
    QVERIFY(!client.lockLoginSettingsSupported());
    QVERIFY(!client.timeShowSecondsSupported());
    QVERIFY(!client.idleLockSettingsSupported());
    client.setSharedTypography(QStringLiteral("Manrope"), QString(), QStringLiteral("0"));
    client.resetSharedTypography(QStringLiteral("0"));
    client.setLockLoginSettings({}, QStringLiteral("0"));
    client.resetLockLoginSettings(QStringLiteral("0"));
    client.setTimeShowSeconds(true);
    client.setIdleLockSettings({}, QStringLiteral("0"));
    client.resetIdleLockSettings(QStringLiteral("0"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void malformedSharedPresentationNeverReplacesClientProjection_data() {
    QTest::addColumn<QVariantMap>("properties");
    QTest::newRow("themes-no-revision") << QVariantMap{{"ApplicationThemesEnabled", true}};
    QTest::newRow("themes-wrong-type") << QVariantMap{{"ApplicationThemesEnabled", "true"}, {"Revision", qulonglong(1)}};
    QTest::newRow("themes-reused-revision") << QVariantMap{{"ApplicationThemesEnabled", true}, {"Revision", qulonglong(0)}};
    QTest::newRow("map-no-revision") << QVariantMap{{"MapProvider", "apple"}};
    QTest::newRow("map-wrong-type") << QVariantMap{{"MapProvider", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("map-invalid-id") << QVariantMap{{"MapProvider", "Apple"}, {"Revision", qulonglong(1)}};
    QTest::newRow("map-reused-revision") << QVariantMap{{"MapProvider", "google"}, {"Revision", qulonglong(0)}};
    QTest::newRow("style-no-revision") << QVariantMap{{"ControlStyle", "fluid"}};
    QTest::newRow("style-wrong-type") << QVariantMap{{"ControlStyle", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("style-invalid-id") << QVariantMap{{"ControlStyle", "Simple"}, {"Revision", qulonglong(1)}};
    QTest::newRow("style-reused-revision") << QVariantMap{{"ControlStyle", "fluid"}, {"Revision", qulonglong(0)}};
    QTest::newRow("half-typography") << QVariantMap{{"FontFamily", "Manrope"}, {"Revision", qulonglong(1)}};
    QTest::newRow("bad-font") << QVariantMap{{"FontFamily", "$FONT"}, {"IconTheme", "Adwaita"}, {"Revision", qulonglong(1)}};
    QTest::newRow("no-revision") << QVariantMap{{"TimeShowSeconds", true}};
    QTest::newRow("bad-seconds-type") << QVariantMap{{"TimeShowSeconds", 1}, {"Revision", qulonglong(1)}};
    QTest::newRow("reused-seconds-revision") << QVariantMap{{"TimeShowSeconds", true}, {"Revision", qulonglong(0)}};
    QTest::newRow("reused-font-revision") << QVariantMap{{"FontFamily", "Manrope"}, {"IconTheme", ""}, {"Revision", qulonglong(0)}};
    QTest::newRow("bad-layout") << QVariantMap{{"LockLoginSettingsJson", "{}"}, {"Revision", qulonglong(1)}};
    QTest::newRow("bad-idle") << QVariantMap{{"IdleLockSettingsJson", "{}"}, {"Revision", qulonglong(1)}};
    QTest::newRow("idle-wrong-type") << QVariantMap{{"IdleLockSettingsJson", true}, {"Revision", qulonglong(1)}};
    const auto idle = HyprShelld::idleLockConfigToJson(HyprShelld::IdleLockConfig{true, 5, true});
    QTest::newRow("dock-wrong-type") << QVariantMap{{"DockEnabled", "false"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-no-revision") << QVariantMap{{"DockEnabled", true}};
    QTest::newRow("dock-reused-revision") << QVariantMap{{"DockEnabled", true}, {"Revision", qulonglong(0)}};
    const QVariantMap tray{{"TrayVisibleLimit", 5U}, {"TrayIconSpacing", 6U},
                           {"TrayExpansion", "inline"}, {"TrayTint", "monochrome"},
                           {"TrayTintStrength", 100U}, {"TrayOrder", QStringList{"chat"}},
                           {"TrayHidden", QStringList{}}};
    QTest::newRow("tray-no-revision") << tray;
    QTest::newRow("tray-incomplete") << QVariantMap{{"TrayOrder", QStringList{"chat"}}, {"Revision", qulonglong(1)}};
    auto invalidTray = tray;
    invalidTray["Revision"] = qulonglong(0);
    QTest::newRow("tray-reused-revision") << invalidTray;
    const QVariantMap malformedTrayFields{{"TrayIconSpacing", 1}, {"TrayTint", "warning"},
                                          {"TrayVisibleLimit", 21U}, {"TrayOrder", QVariantList{"chat"}},
                                          {"TrayHidden", QStringList{"a", "a"}}};
    for (auto it = malformedTrayFields.cbegin(); it != malformedTrayFields.cend(); ++it) {
      auto update = tray;
      update["Revision"] = qulonglong(1);
      update[it.key()] = it.value();
      QTest::newRow(qPrintable(QStringLiteral("tray-invalid-") + it.key())) << update;
    }
    QTest::newRow("dock-spacing-wrong-type") << QVariantMap{{"DockItemSpacing", 12}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-spacing-out-of-range") << QVariantMap{{"DockItemSpacing", 33U}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-spacing-no-revision") << QVariantMap{{"DockItemSpacing", 0U}};
    QTest::newRow("dock-spacing-reused-revision") << QVariantMap{{"DockItemSpacing", 0U}, {"Revision", qulonglong(0)}};
    QTest::newRow("dock-size-wrong-type") << QVariantMap{{"DockIconSize", 40}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-size-out-of-range") << QVariantMap{{"DockIconSize", 97U}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-size-no-revision") << QVariantMap{{"DockIconSize", 64U}};
    QTest::newRow("dock-size-reused-revision") << QVariantMap{{"DockIconSize", 64U}, {"Revision", qulonglong(0)}};
    QTest::newRow("rail-wrong-type") << QVariantMap{{"FrameRailThickness", 20}, {"Revision", qulonglong(1)}};
    QTest::newRow("rail-out-of-range") << QVariantMap{{"FrameRailThickness", 101U}, {"Revision", qulonglong(1)}};
    QTest::newRow("rail-no-revision") << QVariantMap{{"FrameRailThickness", 40U}};
    QTest::newRow("rail-reused-revision") << QVariantMap{{"FrameRailThickness", 40U}, {"Revision", qulonglong(0)}};
    QTest::newRow("radius-wrong-type") << QVariantMap{{"FrameInnerRadius", 20}, {"Revision", qulonglong(1)}};
    QTest::newRow("radius-out-of-range") << QVariantMap{{"FrameInnerRadius", 101U}, {"Revision", qulonglong(1)}};
    QTest::newRow("radius-no-revision") << QVariantMap{{"FrameInnerRadius", 0U}};
    QTest::newRow("radius-reused-revision") << QVariantMap{{"FrameInnerRadius", 0U}, {"Revision", qulonglong(0)}};
    QTest::newRow("lock-notification-privacy-wrong-type") << QVariantMap{{"HideLockScreenNotifications", "false"}, {"Revision", qulonglong(1)}};
    QTest::newRow("lock-notification-privacy-no-revision") << QVariantMap{{"HideLockScreenNotifications", false}};
    QTest::newRow("lock-notification-privacy-reused-revision") << QVariantMap{{"HideLockScreenNotifications", false}, {"Revision", qulonglong(0)}};
    QTest::newRow("battery-warnings-wrong-type") << QVariantMap{{"BatteryWarningsEnabled", "false"}, {"Revision", qulonglong(1)}};
    QTest::newRow("battery-warnings-no-revision") << QVariantMap{{"BatteryWarningsEnabled", false}};
    QTest::newRow("bluetooth-invalid-address") << QVariantMap{{"PreferredBluetoothAdapter", "hci0"}, {"Revision", qulonglong(1)}};
    QTest::newRow("bluetooth-no-revision") << QVariantMap{{"PreferredBluetoothAdapter", "02:00:00:00:00:AB"}};
    QTest::newRow("battery-warnings-reused-revision") << QVariantMap{{"BatteryWarningsEnabled", false}, {"Revision", qulonglong(0)}};
    QTest::newRow("notification-history-wrong-type") << QVariantMap{{"NotificationHistoryEnabled", "false"}, {"Revision", qulonglong(1)}};
    QTest::newRow("notification-history-no-revision") << QVariantMap{{"NotificationHistoryEnabled", true}};
    QTest::newRow("notification-history-reused-revision") << QVariantMap{{"NotificationHistoryEnabled", true}, {"Revision", qulonglong(0)}};
    QTest::newRow("frame-wrong-type") << QVariantMap{{"ConnectedFrameEnabled", "false"}, {"Revision", qulonglong(1)}};
    QTest::newRow("frame-no-revision") << QVariantMap{{"ConnectedFrameEnabled", true}};
    QTest::newRow("frame-reused-revision") << QVariantMap{{"ConnectedFrameEnabled", true}, {"Revision", qulonglong(0)}};
    QTest::newRow("full-dock-pins-wrong-type") << QVariantMap{{"DockPins", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("full-dock-pins-no-revision") << QVariantMap{{"DockPins", QStringList{"app.desktop"}}};
    QTest::newRow("full-dock-pins-mismatched-pair") << QVariantMap{{"DockPins", QStringList{"a.desktop","b.desktop","c.desktop"}}, {"DockPinnedDesktopIds", QStringList{"a.desktop","c.desktop"}}, {"DockPinnedDesktopId", "a.desktop"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pins-wrong-type") << QVariantMap{{"DockPinnedDesktopIds", "app.desktop"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pins-no-revision") << QVariantMap{{"DockPinnedDesktopIds", QStringList{}}};
    QTest::newRow("dock-pins-reused-revision") << QVariantMap{{"DockPinnedDesktopIds", QStringList{"app.desktop"}}, {"DockPinnedDesktopId", "app.desktop"}, {"Revision", qulonglong(0)}};
    QTest::newRow("dock-pins-duplicate") << QVariantMap{{"DockPinnedDesktopIds", QStringList{"app.desktop", "app.desktop"}}, {"DockPinnedDesktopId", "app.desktop"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pins-mismatched-first") << QVariantMap{{"DockPinnedDesktopIds", QStringList{"app.desktop"}}, {"DockPinnedDesktopId", "mail.desktop"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pin-wrong-type") << QVariantMap{{"DockPinnedDesktopId", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pin-path") << QVariantMap{{"DockPinnedDesktopId", "/tmp/mail.desktop"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-pin-no-revision") << QVariantMap{{"DockPinnedDesktopId", "mail.desktop"}};
    QTest::newRow("dock-pin-reused-revision") << QVariantMap{{"DockPinnedDesktopId", "mail.desktop"}, {"Revision", qulonglong(0)}};
    QTest::newRow("standalone-dock-wrong-type") << QVariantMap{{"StandaloneDockOutput", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("standalone-dock-invalid") << QVariantMap{{"StandaloneDockOutput", "DP/2"}, {"Revision", qulonglong(1)}};
    QTest::newRow("standalone-dock-no-revision") << QVariantMap{{"StandaloneDockOutput", "DP-2"}};
    QTest::newRow("standalone-dock-reused-revision") << QVariantMap{{"StandaloneDockOutput", "DP-2"}, {"Revision", qulonglong(0)}};
    QTest::newRow("dock-edge-wrong-type") << QVariantMap{{"StandaloneDockEdge", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-edge-invalid") << QVariantMap{{"StandaloneDockEdge", "diagonal"}, {"Revision", qulonglong(1)}};
    QTest::newRow("dock-edge-no-revision") << QVariantMap{{"StandaloneDockEdge", "left"}};
    QTest::newRow("dock-edge-reused-revision") << QVariantMap{{"StandaloneDockEdge", "left"}, {"Revision", qulonglong(0)}};
    QTest::newRow("connected-frame-wrong-type") << QVariantMap{{"ConnectedFrameOutput", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("connected-frame-invalid") << QVariantMap{{"ConnectedFrameOutput", "DP/2"}, {"Revision", qulonglong(1)}};
    QTest::newRow("connected-frame-no-revision") << QVariantMap{{"ConnectedFrameOutput", "DP-2"}};
    QTest::newRow("connected-frame-reused-revision") << QVariantMap{{"ConnectedFrameOutput", "DP-2"}, {"Revision", qulonglong(0)}};
    QTest::newRow("standalone-output-wrong-type") << QVariantMap{{"StandaloneBarOutput", true}, {"Revision", qulonglong(1)}};
    QTest::newRow("standalone-output-invalid") << QVariantMap{{"StandaloneBarOutput", "DP/2"}, {"Revision", qulonglong(1)}};
    QTest::newRow("standalone-output-no-revision") << QVariantMap{{"StandaloneBarOutput", "DP-2"}};
    QTest::newRow("standalone-output-reused-revision") << QVariantMap{{"StandaloneBarOutput", "DP-2"}, {"Revision", qulonglong(0)}};
    QTest::newRow("attachment-mode-unknown") << QVariantMap{{"BarAttachmentMode", "floating"}, {"Revision", qulonglong(1)}};
    QTest::newRow("attachment-mode-no-revision") << QVariantMap{{"BarAttachmentMode", "always-attached"}};
    QTest::newRow("attachment-mode-reused-revision") << QVariantMap{{"BarAttachmentMode", "always-attached"}, {"Revision", qulonglong(0)}};
    QTest::newRow("idle-no-revision") << QVariantMap{{"IdleLockSettingsJson", idle}};
    QTest::newRow("idle-reused-revision") << QVariantMap{{"IdleLockSettingsJson", idle}, {"Revision", qulonglong(0)}};
  }

  void malformedSharedPresentationNeverReplacesClientProjection() {
    QFETCH(QVariantMap, properties);
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    const auto layout = client.lockLoginSettings();
    const auto tray = client.trayPreferences();
    QVERIFY(QMetaObject::invokeMethod(&client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, properties), Q_ARG(QStringList, QStringList())));
    QVERIFY(!client.available());
    QVERIFY(client.fontFamily().isEmpty());
    QCOMPARE(client.controlStyle(), QStringLiteral("simple"));
    QCOMPARE(client.mapProvider(), QStringLiteral("ask"));
    QVERIFY(!client.timeShowSeconds());
    QVERIFY(!client.applicationThemesEnabled());
    QVERIFY(!client.applicationThemesSupported());
    QCOMPARE(client.dockIconSize(), 48U);
    QCOMPARE(client.standaloneDockEdge(), QStringLiteral("bottom"));
    QCOMPARE(client.lockLoginSettings(), layout);
    QCOMPARE(client.trayPreferences(), tray);
    QVERIFY(client.standaloneDockOutput().isEmpty());
    QCOMPARE(client.dockItemSpacing(), 13U);
    QVERIFY(client.connectedFrameOutput().isEmpty());
    QVERIFY(client.standaloneBarOutput().isEmpty());
    QCOMPARE(client.frameRailThickness(), 8U);
    QCOMPARE(client.frameInnerRadius(), 19U);
    QVERIFY(!client.connectedFrameEnabled());
    QCOMPARE(client.revision(), 0ULL);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
  }

  void olderCompleteSnapshotKeepsOtherSettingsAvailableAndDisablesTimeWrites() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface settings(busName, objectPath, interfaceName, bus_);
    const QDBusReply<qulonglong> saved = settings.call(
        QStringLiteral("SetTimePreferences"), QStringLiteral("24h"), QStringLiteral("de_DE"), true, false);
    QVERIFY2(saved.isValid(), qPrintable(saved.error().message()));
    QDBusInterface properties(busName, objectPath,
                              QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY2(snapshot.isValid(), qPrintable(snapshot.error().message()));
    auto oldProperties = snapshot.value();
    QCOMPARE(oldProperties.remove(QStringLiteral("TimeHourCycle")), 1);
    QCOMPARE(oldProperties.remove(QStringLiteral("TimeLocale")), 1);
    QCOMPARE(oldProperties.remove(QStringLiteral("TimeLeadingZero")), 1);
    QCOMPARE(oldProperties.remove(QStringLiteral("TimeShowPeriod")), 1);
    QCOMPARE(oldProperties.remove(QStringLiteral("TimeShowSeconds")), 1);
    stopService();

    LegacyTimePropertiesFixture fixture(bus_, oldProperties);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY(!client.timePreferencesReady());
    QSignalSpy changed(&client, &HyprShelld::ConfigClient::timePreferencesChanged);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(fixture.reads > 0);
    QVERIFY(!client.timePreferencesSupported());
    QVERIFY(!client.timeShowSecondsSupported());
    QVERIFY(client.timePreferencesReady());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(client.timeHourCycle(), QStringLiteral("12h"));
    QVERIFY(client.timeLocale().isEmpty());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
    QCOMPARE(client.barHeight(), oldProperties.value(QStringLiteral("BarHeight")).toUInt());
    QCOMPARE(client.revision(), saved.value());
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("en_US"), true, false);
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("time-preferences"));
    QVERIFY(!client.busy());
    client.resetTimePreferences();
    QCOMPARE(fixture.unexpectedCalls, 0);
    QVERIFY(!client.busy());

    fixture.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY(client.timePreferencesReady());
    QCOMPARE(client.timeHourCycle(), QStringLiteral("12h"));
    QVERIFY(client.timeLocale().isEmpty());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
    QVERIFY(!client.timeShowSeconds());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.timePreferencesSupported());
    QCOMPARE(client.timeHourCycle(), QStringLiteral("24h"));
    QCOMPARE(client.timeLocale(), QStringLiteral("de_DE"));
    QVERIFY(client.timeLeadingZero());
    QVERIFY(!client.timeShowPeriod());
    QCOMPARE(client.revision(), saved.value());
  }

  void timePreferencesProjectSaveResetAndReconnect() {
    QTemporaryDir directory;
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY(!client.timePreferencesSupported());
    QVERIFY(!client.timePreferencesReady());
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("de_DE"), true, false);
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("time-preferences"));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.timePreferencesSupported());
    QVERIFY(client.timePreferencesReady());
    QCOMPARE(client.timeHourCycle(), HyprShelld::TimePreferences::systemHourCycle());
    QVERIFY(client.timeLocale().isEmpty());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
    const auto appearanceMinute = client.appearanceDarkStartMinute();
    const auto nightMinute = client.nightLightLightStartMinute();
    QSignalSpy changed(&client, &HyprShelld::ConfigClient::timePreferencesChanged);
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("ar_EG"), true, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 1ULL, 3000);
    QCOMPARE(client.timeHourCycle(), QStringLiteral("24h"));
    QCOMPARE(client.timeLocale(), QStringLiteral("ar_EG"));
    QVERIFY(client.timeLeadingZero());
    QVERIFY(!client.timeShowPeriod());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(client.appearanceDarkStartMinute(), appearanceMinute);
    QCOMPARE(client.nightLightLightStartMinute(), nightMinute);
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("ar_EG"), true, false);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(changed.count(), 1);
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("en_XX"), false, true);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTimePreferences"));
    QCOMPARE(client.revision(), 1ULL);
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY(!client.timePreferencesSupported());
    QVERIFY(client.timePreferencesReady());
    QCOMPARE(client.timeLocale(), QStringLiteral("ar_EG"));
    QVERIFY(client.timeLeadingZero());
    QVERIFY(!client.timeShowPeriod());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.timePreferencesSupported());
    QCOMPARE(client.timeLocale(), QStringLiteral("ar_EG"));
    QVERIFY(client.timeLeadingZero());
    QVERIFY(!client.timeShowPeriod());
    client.resetTimePreferences();
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 2ULL, 3000);
    QCOMPARE(client.timeHourCycle(), HyprShelld::TimePreferences::systemHourCycle());
    QVERIFY(client.timeLocale().isEmpty());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
  }

  void timePreferencesRejectPartialMalformedAndReusedRevisionUpdates_data() {
    QTest::addColumn<QVariantMap>("properties");
    const QVariantMap complete{{"TimeHourCycle", "12h"}, {"TimeLocale", "de_DE"},
        {"TimeLeadingZero", true}, {"TimeShowPeriod", false}, {"Revision", qulonglong(1)}};
    for (const auto &key : complete.keys()) {
      auto partial = complete;
      partial.remove(key);
      QTest::newRow(qPrintable(QStringLiteral("missing-") + key)) << partial;
    }
    const QVariantMap invalid{{"TimeHourCycle", 12}, {"TimeLocale", false},
        {"TimeLeadingZero", 1}, {"TimeShowPeriod", QStringLiteral("false")}, {"Revision", 1}};
    for (auto it = invalid.cbegin(); it != invalid.cend(); ++it) {
      auto malformed = complete;
      malformed.insert(it.key(), it.value());
      QTest::newRow(qPrintable(QStringLiteral("type-") + it.key())) << malformed;
    }
    auto badCycle = complete;
    badCycle.insert(QStringLiteral("TimeHourCycle"), QStringLiteral("automatic"));
    QTest::newRow("bad-cycle") << badCycle;
    auto badLocale = complete;
    badLocale.insert(QStringLiteral("TimeLocale"), QStringLiteral("en_XX"));
    QTest::newRow("fallback-locale") << badLocale;
    auto reused = complete;
    reused.insert(QStringLiteral("Revision"), qulonglong(0));
    QTest::newRow("reused-revision") << reused;
    reused.insert(QStringLiteral("TimeHourCycle"), HyprShelld::TimePreferences::systemHourCycle());
    reused.insert(QStringLiteral("TimeLocale"), QString());
    QTest::newRow("boolean-only-reused-revision") << reused;
  }

  void timePreferencesRejectPartialMalformedAndReusedRevisionUpdates() {
    QFETCH(QVariantMap, properties);
    QTemporaryDir directory;
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    const auto cycle = client.timeHourCycle();
    const QStringList invalidated;
    QVERIFY(QMetaObject::invokeMethod(&client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, properties), Q_ARG(QStringList, invalidated)));
    QVERIFY(!client.available());
    QVERIFY(!client.timePreferencesSupported());
    QCOMPARE(client.timeHourCycle(), cycle);
    QVERIFY(client.timeLocale().isEmpty());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
    QCOMPARE(client.revision(), 0ULL);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.timePreferencesSupported());
  }

  void timeBooleanPreferencesPublishIndependentChanges() {
    QTemporaryDir directory;
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QSignalSpy changed(&client, &HyprShelld::ConfigClient::timePreferencesChanged);
    const auto cycle = client.timeHourCycle();
    qulonglong revision = 0;
    for (const auto &[leadingZero, showPeriod] :
         {std::pair{true, true}, std::pair{true, false},
          std::pair{false, false}, std::pair{false, true}}) {
      client.setTimePreferences(cycle, QString(), leadingZero, showPeriod);
      ++revision;
      QTRY_COMPARE_WITH_TIMEOUT(client.revision(), revision, 3000);
      QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
      QCOMPARE(client.timeHourCycle(), cycle);
      QVERIFY(client.timeLocale().isEmpty());
      QCOMPARE(client.timeLeadingZero(), leadingZero);
      QCOMPARE(client.timeShowPeriod(), showPeriod);
      QCOMPARE(changed.count(), static_cast<int>(revision));
    }
  }

  void partialTimeSnapshotFailsClosedOnInitialGetAll_data() {
    QTest::addColumn<QString>("field");
    QTest::addColumn<QVariant>("value");
    for (const auto &key : {QStringLiteral("TimeHourCycle"), QStringLiteral("TimeLocale"),
                           QStringLiteral("TimeLeadingZero"), QStringLiteral("TimeShowPeriod")})
      QTest::newRow(qPrintable(QStringLiteral("missing-") + key)) << key << QVariant();
    QTest::newRow("leading-zero-type") << QStringLiteral("TimeLeadingZero") << QVariant(1);
    QTest::newRow("period-type") << QStringLiteral("TimeShowPeriod") << QVariant(QStringLiteral("true"));
  }

  void partialTimeSnapshotFailsClosedOnInitialGetAll() {
    QFETCH(QString, field);
    QFETCH(QVariant, value);
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath,
        QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto malformed = snapshot.value();
    if (value.isValid())
      malformed.insert(field, value);
    else
      malformed.remove(field);
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, malformed);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.reads > 0, 3000);
    QTest::qWait(50);
    QVERIFY(!client.available());
    QVERIFY(!client.timePreferencesSupported());
    QVERIFY(!client.timePreferencesReady());
    QVERIFY(!client.timeLeadingZero());
    QVERIFY(client.timeShowPeriod());
    client.setTimePreferences(QStringLiteral("24h"), QStringLiteral("de_DE"), true, false);
    client.resetTimePreferences();
    QVERIFY(!client.busy());
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void colorsAndRecentsProjectIndependentCasChanges() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QSignalSpy saved(&client, &HyprShelld::ConfigClient::colorsMutationFinished);
    QSignalSpy recorded(&client, &HyprShelld::ConfigClient::recentColorMutationFinished);
    client.resetColors(QStringLiteral("0"));
    QCOMPARE(saved.takeFirst().at(0).toBool(), false);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.colorsSupported());
    const auto defaults = client.colorsSettings();
    auto changed = defaults;
    changed.insert(QStringLiteral("preset"), QStringLiteral("purple"));
    QSignalSpy changedSignal(&client, &HyprShelld::ConfigClient::colorsSettingsChanged);
    client.setColors(changed, client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QCOMPARE(saved.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    QCOMPARE(client.colorsSettings(), changed);
    QCOMPARE(changedSignal.count(), 1);
    client.setColors(changed, QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QCOMPARE(saved.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    client.resetColors(QStringLiteral("0"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QCOMPARE(saved.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("colors"));
    client.resetColors(QStringLiteral("01"));
    QCOMPARE(saved.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision"));
    const QVariantMap recent{{QStringLiteral("rgb"), QStringLiteral("#abcdef")},
                             {QStringLiteral("opacity"), 0.5}};
    client.recordRecentColor(recent, QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(recorded.count(), 1, 3000);
    QCOMPARE(recorded.takeFirst(), (QList<QVariant>{true, QStringLiteral("2")}));
    QCOMPARE(client.recentColors(), (QVariantList{recent}));
    QCOMPARE(client.colorsSettings(), changed);
    QCOMPARE(changedSignal.count(), 1);
    client.resetColors(QStringLiteral("2"));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 3000);
    QCOMPARE(saved.takeFirst(), (QList<QVariant>{true, QStringLiteral("3")}));
    QCOMPARE(client.colorsSettings(), defaults);
    QCOMPARE(client.recentColors(), (QVariantList{recent}));
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    client.setColors(changed, QStringLiteral("3"));
    QCOMPARE(saved.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.colorsSettings(), defaults);
  }

  void recentColorsQueueWhileSavingAndRetainTheLastFive() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    auto changed = client.colorsSettings();
    changed.insert(QStringLiteral("preset"), QStringLiteral("purple"));
    QSignalSpy colorChanges(&client, &HyprShelld::ConfigClient::colorsSettingsChanged);
    client.setColors(changed, client.revisionToken());
    QVERIFY(client.busy());
    for (int index = 0; index < 9; ++index) {
      client.rememberColor({{QStringLiteral("rgb"), QStringLiteral("#%1").arg(index, 6, 16, u'0')},
                            {QStringLiteral("opacity"), 0.5}});
    }
    QTRY_COMPARE_WITH_TIMEOUT(client.recentColors().size(), 5, 3000);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    for (int index = 0; index < 5; ++index) {
      QCOMPARE(client.recentColors().at(index).toMap().value(QStringLiteral("rgb")).toString(),
               QStringLiteral("#%1").arg(8 - index, 6, 16, u'0'));
      QCOMPARE(client.recentColors().at(index).toMap().value(QStringLiteral("opacity")).toDouble(), 0.5);
    }
    QCOMPARE(client.colorsSettings(), changed);
    QCOMPARE(colorChanges.count(), 1);
    const auto revision = client.revisionToken();
    client.rememberColor(client.recentColors().first().toMap());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.revisionToken(), revision);
    QVERIFY(client.lastErrorName().isEmpty());
  }

  void wallpaperTracksSavedStateAndReportsCasCompletion() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QSignalSpy finished(&client, &HyprShelld::ConfigClient::wallpaperMutationFinished);
    QCOMPARE(client.wallpaperSupported(), false);
    QVERIFY(!client.wallpaperRotationSupported());
    client.resetWallpaper(QStringLiteral("0"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.wallpaperSupported());
    QVERIFY(client.wallpaperRotationSupported());
    const auto defaults = client.wallpaperSettings();
    QCOMPARE(defaults.value(QStringLiteral("enabled")).toBool(), false);
    QVariantMap selected = defaults;
    selected.insert(QStringLiteral("enabled"), true);
    selected.insert(QStringLiteral("folders"), QVariantList{
        QStringLiteral("/missing/雪, pictures"), QStringLiteral("/missing/second")});
    selected.insert(QStringLiteral("default"), QVariantMap{
        {QStringLiteral("path"), QStringLiteral("/missing/雪, blue.png")},
        {QStringLiteral("fit"), QStringLiteral("contain")},
        {QStringLiteral("mode"), QStringLiteral("appearance")},
        {QStringLiteral("lightPath"), QStringLiteral("/missing/day.png")},
        {QStringLiteral("darkPath"), QStringLiteral("/missing/night.jpg")},
        {QStringLiteral("rotation"), HyprShelld::WallpaperSettings::rotationToObject({}).toVariantMap()}});
    QSignalSpy changed(&client, &HyprShelld::ConfigClient::wallpaperSettingsChanged);
    client.setWallpaper(selected, client.revisionToken());
    QVERIFY(client.busy());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    QCOMPARE(client.wallpaperSettings(), selected);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(client.revisionToken(), QStringLiteral("1"));
    QVERIFY(!client.busy());
    client.setWallpaper(selected, QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    QCOMPARE(changed.count(), 1);
    client.resetWallpaper(QStringLiteral("0"));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("wallpaper"));
    QCOMPARE(client.wallpaperSettings(), selected);
    client.resetWallpaper(QStringLiteral("01"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidRevision"));
    auto invalid = selected;
    invalid.insert(QStringLiteral("enabled"), QStringLiteral("true"));
    client.setWallpaper(invalid, QStringLiteral("1"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"));
    QCOMPARE(client.wallpaperSettings(), selected);
    invalid = selected;
    invalid.insert(QStringLiteral("folders"), QVariantList{
        QStringLiteral("/same"), QStringLiteral("/same")});
    client.setWallpaper(invalid, QStringLiteral("1"));
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.takeFirst().at(0).toBool(), false);
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"));
    QCOMPARE(client.wallpaperSettings(), selected);
    client.resetWallpaper(QStringLiteral("1"));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("2")}));
    QCOMPARE(client.wallpaperSettings(), defaults);
    QCOMPARE(changed.count(), 2);
  }

  void wallpaperRotationCapabilityUsesRawWireAndGuardsOlderServices() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.wallpaperRotationSupported());
    const auto original = client.wallpaperSettings();
    auto oldWire = QJsonObject::fromVariantMap(original);
    auto assignment = oldWire.value(QStringLiteral("default")).toObject();
    assignment.remove(QStringLiteral("rotation"));
    oldWire.insert(QStringLiteral("default"), assignment);
    QSignalSpy changed(&client, &ConfigClient::wallpaperSettingsChanged);
    const QVariantMap legacy{{QStringLiteral("Revision"), QVariant::fromValue(client.revision())},
        {QStringLiteral("WallpaperJson"), QString::fromUtf8(QJsonDocument(oldWire).toJson())}};
    const QStringList invalidated;
    QVERIFY(QMetaObject::invokeMethod(&client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, legacy), Q_ARG(QStringList, invalidated)));
    QVERIFY(client.available());
    QVERIFY(client.wallpaperSupported());
    QVERIFY(!client.wallpaperRotationSupported());
    QCOMPARE(client.wallpaperSettings(), original);
    QCOMPARE(changed.count(), 1);
    QSignalSpy finished(&client, &ConfigClient::wallpaperMutationFinished);
    for (const bool active : {false, true}) {
      for (const bool output : {false, true}) {
        auto unsupported = original;
        auto selected = unsupported.value(QStringLiteral("default")).toMap();
        selected.insert(QStringLiteral("path"), QStringLiteral("/missing/single.png"));
        selected.insert(QStringLiteral("mode"), active ? QStringLiteral("rotation") : QStringLiteral("static"));
        auto rotation = selected.value(QStringLiteral("rotation")).toMap();
        rotation.insert(QStringLiteral("folder"), QStringLiteral("/missing/album"));
        selected.insert(QStringLiteral("rotation"), rotation);
        if (output)
          unsupported.insert(QStringLiteral("outputs"), QVariantMap{{QStringLiteral("DP-99"), selected}});
        else
          unsupported.insert(QStringLiteral("default"), selected);
        client.setWallpaper(unsupported, client.revisionToken());
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.takeFirst().at(0).toBool(), false);
        QVERIFY(!client.busy());
        QVERIFY(client.lastErrorMessage().contains(QStringLiteral("Update or reconnect")));
        QCOMPARE(client.wallpaperSettings(), original);
      }
    }
    auto compatible = original;
    auto single = compatible.value(QStringLiteral("default")).toMap();
    single.insert(QStringLiteral("path"), QStringLiteral("/missing/static.png"));
    compatible.insert(QStringLiteral("default"), single);
    compatible.insert(QStringLiteral("outputs"), QVariantMap{{QStringLiteral("DP-99"), single}});
    client.setWallpaper(compatible, client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    QCOMPARE(client.wallpaperSettings(), compatible);
    QVERIFY(client.wallpaperRotationSupported());
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY(!client.wallpaperRotationSupported());
  }

  void wallpaperRotationClientPersistsPausedDailySelection() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    WallpaperConfig config{.enabled = true,
        .defaultAssignment = {.path = QStringLiteral("/retained/static.png"),
            .mode = QStringLiteral("rotation"),
            .rotation = {QStringLiteral("/missing/album"), QStringLiteral("daily"),
                         123, QStringLiteral("19:30"), true}}};
    config.outputs.insert(QStringLiteral("DP-99"), config.defaultAssignment);
    const auto selected = wallpaperConfigToObject(config).toVariantMap();
    QSignalSpy finished(&client, &ConfigClient::wallpaperMutationFinished);
    client.setWallpaper(selected, client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("1")}));
    QCOMPARE(client.wallpaperSettings(), selected);
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.wallpaperRotationSupported());
    QCOMPARE(client.wallpaperSettings(), selected);
    client.resetWallpaper(client.revisionToken());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
    QCOMPARE(finished.takeFirst(), (QList<QVariant>{true, QStringLiteral("2")}));
    QCOMPARE(client.wallpaperSettings(), wallpaperConfigToObject({}).toVariantMap());
  }

  void effectiveAppearanceIsRuntimeOnlyAndClearedOnAuthorityLoss() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY(!client.effectiveAppearanceSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QVERIFY(client.effectiveAppearanceSupported());
    QCOMPARE(client.effectiveAppearanceMode(), QStringLiteral("dark"));
    QSignalSpy modeChanged(&client, &HyprShelld::ConfigClient::effectiveAppearanceModeChanged);
    QSignalSpy revisionChanged(&client, &HyprShelld::ConfigClient::revisionChanged);
    const auto revision = client.revision();
    const QStringList invalidated;
    const QVariantMap changed{{QStringLiteral("EffectiveAppearanceMode"), QStringLiteral("light")}};
    QVERIFY(QMetaObject::invokeMethod(&client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, changed), Q_ARG(QStringList, invalidated)));
    QCOMPARE(client.effectiveAppearanceMode(), QStringLiteral("light"));
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), revision);
    QCOMPARE(revisionChanged.count(), 0);
    QCOMPARE(modeChanged.count(), 1);
    const QVariantMap malformed{{QStringLiteral("EffectiveAppearanceMode"), QStringLiteral("automatic")}};
    QVERIFY(QMetaObject::invokeMethod(&client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, malformed), Q_ARG(QStringList, invalidated)));
    QVERIFY(!client.available());
    QVERIFY(!client.effectiveAppearanceSupported());
    QVERIFY(client.effectiveAppearanceMode().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.effectiveAppearanceMode(), QStringLiteral("dark"));
    stopService();
    QTRY_VERIFY(!client.available());
    QVERIFY(!client.effectiveAppearanceSupported());
  }

  void locationRetryIsTransportedWithoutChangingSavedSettings() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    const auto revision = client.revision();
    client.retryLocation();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.lastErrorName(),
             QStringLiteral("org.hyprshelld.Config1.Error.LocationUnavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("location"));
    QCOMPARE(client.revision(), revision);
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("time"));
  }

  void tracksConfigurationAcrossServiceLifetime() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    HyprShelld::ConfigClient client(bus_, nullptr);
    QCOMPARE(client.available(), false);
    QCOMPARE(client.busy(), false);
    QCOMPARE(client.barHeight(), 46U);
    QCOMPARE(client.minimumBarHeight(), 24U);
    QCOMPARE(client.maximumBarHeight(), 96U);
    QCOMPARE(client.defaultBarHeight(), 46U);
    QCOMPARE(client.shellBorderEnabled(), true);
    QCOMPARE(client.shellBorderWidth(), 1U);
    QCOMPARE(client.shellBorderRadius(), 19U);
    QCOMPARE(client.syncHyprlandWindowBorders(), true);
    QCOMPARE(client.defaultShellBorderEnabled(), true);
    QCOMPARE(client.minimumShellBorderWidth(), 0U);
    QCOMPARE(client.maximumShellBorderWidth(), 20U);
    QCOMPARE(client.defaultShellBorderWidth(), 1U);
    QCOMPARE(client.minimumShellBorderRadius(), 0U);
    QCOMPARE(client.maximumShellBorderRadius(), 20U);
    QCOMPARE(client.defaultShellBorderRadius(), 19U);
    QCOMPARE(client.defaultSyncHyprlandWindowBorders(), true);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), true);
    QCOMPARE(client.minimumShellSpacing(), 0U);
    QCOMPARE(client.maximumShellSpacing(), 32U);
    QCOMPARE(client.defaultShellInnerSpacing(), 8U);
    QCOMPARE(client.defaultShellOuterSpacing(), 12U);
    QCOMPARE(client.defaultSyncHyprlandWindowSpacing(), true);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.defaultAppearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.appearanceDarkStartMinute(), 18U * 60U);
    QCOMPARE(client.appearanceLightStartMinute(), 6U * 60U);
    QCOMPARE(client.appearanceLocationSource(), QStringLiteral("manual"));
    QCOMPARE(client.appearanceHasLocation(), false);
    QCOMPARE(client.appearanceLatitude(), 0.0);
    QCOMPARE(client.appearanceLongitude(), 0.0);
    QCOMPARE(client.scheduledAppearanceMode(), QStringLiteral("system"));
    QCOMPARE(client.appearanceNextTransition(), QString());
    QCOMPARE(client.appearanceSunrise(), QString());
    QCOMPARE(client.appearanceSunset(), QString());
    QCOMPARE(client.appearanceAutomationStatus(), QStringLiteral("desktop"));
    QCOMPARE(client.nightLightEnabled(), false);
    QCOMPARE(client.nightLightAutomatic(), true);
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.nightLightDarkStartMinute(), 20U * 60U);
    QCOMPARE(client.nightLightLightStartMinute(), 6U * 60U);
    QCOMPARE(client.nightLightLocationSource(), QStringLiteral("manual"));
    QCOMPARE(client.nightLightHasLocation(), false);
    QCOMPARE(client.nightLightLatitude(), 0.0);
    QCOMPARE(client.nightLightLongitude(), 0.0);
    QCOMPARE(client.nightLightTemperature(), 4000U);
    QCOMPARE(client.nightLightDayTemperature(), 6500U);
    QCOMPARE(client.nightLightGradual(), true);
    QCOMPARE(client.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(client.searchDefaultSurfaceMode(),
             QStringLiteral("full-launcher"));
    QCOMPARE(client.searchApplicationResultsEnabled(), true);
    QCOMPARE(client.searchWebResultsEnabled(), true);
    QCOMPARE(client.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(client.searchFilesystemEnabled(), false);
    QCOMPARE(client.searchFilesystemRoots(), QVariantList());
    QCOMPARE(client.searchFilesystemIncludeHidden(), false);
    QCOMPARE(client.searchFilesystemFollowSymlinks(), false);
    QCOMPARE(client.searchFilesystemIncludeNestedMounts(), false);
    QCOMPARE(client.searchFilesystemAllowRemoteFilesystems(), false);
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), false);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), false);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), false);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), false);
    QCOMPARE(client.hyprsunsetAvailable(), false);
    QCOMPARE(client.nightLightRuntimeState(), QStringLiteral("disabled"));
    QCOMPARE(client.nightLightCurrentTemperature(), 0U);
    QCOMPARE(client.nightLightNextTransition(), QString());
    QCOMPARE(client.nightLightSunrise(), QString());
    QCOMPARE(client.nightLightSunset(), QString());
    QCOMPARE(client.nightLightStatus(), QStringLiteral("disabled"));
    QVERIFY(client.lastErrorOperation().isEmpty());

    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.barHeight(), 46U);
    QCOMPARE(client.revision(), 0ULL);
    QCOMPARE(client.recoveryState(), QStringLiteral("normal"));
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(client.nightLightEnabled(), false);
    QCOMPARE(client.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(client.searchDefaultSurfaceMode(),
             QStringLiteral("full-launcher"));
    QCOMPARE(client.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(client.searchFilesystemRoots(), QVariantList());
    QCOMPARE(client.hyprsunsetAvailable(), true);

    client.setBarHeight(60);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.barHeight(), 60U, 3000);
    QCOMPARE(client.revision(), 1ULL);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setBarHeight(23);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.lastErrorName(),
             QStringLiteral("org.hyprshelld.Config1.Error.InvalidBarHeight"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("bar-height"));
    QVERIFY(!client.lastErrorMessage().isEmpty());
    QCOMPARE(client.barHeight(), 60U);
    QCOMPARE(client.revision(), 1ULL);

    client.clearError();
    QVERIFY(client.lastErrorName().isEmpty());
    QVERIFY(client.lastErrorOperation().isEmpty());
    QVERIFY(client.lastErrorMessage().isEmpty());

    client.resetBarHeight();
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.barHeight(), 46U, 3000);
    QCOMPARE(client.revision(), 2ULL);

    QSignalSpy sharedBorderChanged(
        &client, &HyprShelld::ConfigClient::sharedBorderChanged);
    client.setSharedBorder(false, 7U, 12U, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(sharedBorderChanged.count(), 1, 3000);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.revision(), 3ULL);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setSharedBorder(false, 21U, 12U, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedBorder"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("shared-border"));
    QVERIFY(!client.lastErrorMessage().isEmpty());
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.revision(), 3ULL);

    QSignalSpy sharedSpacingChanged(
        &client, &HyprShelld::ConfigClient::sharedSpacingChanged);
    client.setSharedSpacing(0U, 32U, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(sharedSpacingChanged.count(), 1, 3000);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);
    QCOMPARE(client.revision(), 4ULL);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setSharedSpacing(0U, 33U, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedSpacing"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("shared-spacing"));
    QVERIFY(!client.lastErrorMessage().isEmpty());
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);
    QCOMPARE(client.revision(), 4ULL);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QCOMPARE(client.barHeight(), 46U);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);
    QCOMPARE(client.revision(), 4ULL);

    client.setBarHeight(64);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QVERIFY(!client.lastErrorName().isEmpty());

    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.barHeight(), 46U);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);
    QCOMPARE(client.revision(), 4ULL);
    QVERIFY(client.lastErrorName().isEmpty());
    QVERIFY(client.lastErrorMessage().isEmpty());

    QDBusInterface external(busName, objectPath, interfaceName, bus_);
    QDBusPendingReply<qulonglong> changed =
        external.asyncCall(QStringLiteral("SetBarHeight"), 72U);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 5ULL);
    QTRY_COMPARE_WITH_TIMEOUT(client.barHeight(), 72U, 3000);
    QCOMPARE(client.revision(), 5ULL);

    client.resetSharedBorder();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(sharedBorderChanged.count(), 2, 3000);
    QCOMPARE(client.shellBorderEnabled(), true);
    QCOMPARE(client.shellBorderWidth(), 1U);
    QCOMPARE(client.shellBorderRadius(), 19U);
    QCOMPARE(client.syncHyprlandWindowBorders(), true);
    QCOMPARE(client.revision(), 6ULL);

    client.resetSharedSpacing();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(sharedSpacingChanged.count(), 2, 3000);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), true);
    QCOMPARE(client.revision(), 7ULL);

    QSignalSpy barHeightChanged(&client,
                                &HyprShelld::ConfigClient::barHeightChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);
    const QStringList noInvalidatedProperties;
    const QVariantMap borderWithoutRevision{
        {QStringLiteral("ShellBorderEnabled"), false},
        {QStringLiteral("ShellBorderWidth"), 7U},
        {QStringLiteral("ShellBorderRadius"), 12U},
        {QStringLiteral("SyncHyprlandWindowBorders"), false},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName),
        Q_ARG(QVariantMap, borderWithoutRevision),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellBorderEnabled(), true);
    QCOMPARE(client.shellBorderWidth(), 1U);
    QCOMPARE(client.shellBorderRadius(), 19U);
    QCOMPARE(client.syncHyprlandWindowBorders(), true);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedBorderChanged.count(), 2);
    QCOMPARE(revisionChanged.count(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QVariantMap barHeightWithoutRevision{
        {QStringLiteral("BarHeight"), 80U},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName),
        Q_ARG(QVariantMap, barHeightWithoutRevision),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.barHeight(), 72U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(barHeightChanged.count(), 0);
    QCOMPARE(revisionChanged.count(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QVariantMap malformedBorder{
        {QStringLiteral("ShellBorderEnabled"), false},
        {QStringLiteral("ShellBorderWidth"), QStringLiteral("7")},
        {QStringLiteral("ShellBorderRadius"), 12U},
        {QStringLiteral("SyncHyprlandWindowBorders"), false},
        {QStringLiteral("Revision"), qulonglong(8)},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, malformedBorder),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellBorderEnabled(), true);
    QCOMPARE(client.shellBorderWidth(), 1U);
    QCOMPARE(client.shellBorderRadius(), 19U);
    QCOMPARE(client.syncHyprlandWindowBorders(), true);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedBorderChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    auto outOfRangeBorder = malformedBorder;
    outOfRangeBorder.insert(QStringLiteral("ShellBorderWidth"), 21U);
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, outOfRangeBorder),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellBorderWidth(), 1U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedBorderChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QVariantMap spacingWithoutRevision{
        {QStringLiteral("ShellInnerSpacing"), 0U},
        {QStringLiteral("ShellOuterSpacing"), 32U},
        {QStringLiteral("SyncHyprlandWindowSpacing"), false},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName),
        Q_ARG(QVariantMap, spacingWithoutRevision),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), true);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QVariantMap partialSpacing{
        {QStringLiteral("ShellInnerSpacing"), 0U},
        {QStringLiteral("Revision"), qulonglong(8)},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, partialSpacing),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QVariantMap malformedSpacing{
        {QStringLiteral("ShellInnerSpacing"), 0U},
        {QStringLiteral("ShellOuterSpacing"), QStringLiteral("32")},
        {QStringLiteral("SyncHyprlandWindowSpacing"), false},
        {QStringLiteral("Revision"), qulonglong(8)},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, malformedSpacing),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    auto outOfRangeSpacing = malformedSpacing;
    outOfRangeSpacing.insert(QStringLiteral("ShellOuterSpacing"), 33U);
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, outOfRangeSpacing),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const auto invokeSpacingRevision =
        [&client, &noInvalidatedProperties](const qulonglong revision) {
          return QMetaObject::invokeMethod(
              &client, "propertiesChanged", Qt::DirectConnection,
              Q_ARG(QString, interfaceName),
              Q_ARG(QVariantMap,
                    (QVariantMap{
                        {QStringLiteral("ShellInnerSpacing"), 0U},
                        {QStringLiteral("ShellOuterSpacing"), 32U},
                        {QStringLiteral("SyncHyprlandWindowSpacing"), false},
                        {QStringLiteral("Revision"), revision},
                    })),
              Q_ARG(QStringList, noInvalidatedProperties));
        };
    QVERIFY(invokeSpacingRevision(6));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    QVERIFY(invokeSpacingRevision(7));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellInnerSpacing(), 8U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    const QStringList invalidatedSpacing{
        QStringLiteral("ShellOuterSpacing"),
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, QVariantMap()),
        Q_ARG(QStringList, invalidatedSpacing)));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.shellOuterSpacing(), 12U);
    QCOMPARE(client.revision(), 7ULL);
    QCOMPARE(sharedSpacingChanged.count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
  }

  void ownerReplacementGetAllCannotRollBackEstablishedRevision() {
    QTemporaryDir establishedRoot;
    QTemporaryDir lowerRoot;
    QVERIFY(establishedRoot.isValid());
    QVERIFY(lowerRoot.isValid());

    HyprShelld::ConfigClient client(bus_, nullptr);
    QVERIFY2(startService(establishedRoot.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    client.setBarHeight(60U);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 1ULL, 3000);
    client.setSharedBorder(false, 7U, 12U, false);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 2ULL, 3000);
    client.setSharedSpacing(0U, 32U, false);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 3ULL, 3000);
    QCOMPARE(client.barHeight(), 60U);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY2(startService(lowerRoot.path()), qPrintable(processError_));
    // The fresh owner publishes a complete, internally valid revision-0
    // GetAll. It must not rewind the retained revision-3 ConfigState.
    QTest::qWait(250);
    QCOMPARE(client.available(), false);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(client.barHeight(), 60U);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY2(startService(establishedRoot.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(client.barHeight(), 60U);
    QCOMPARE(client.shellBorderEnabled(), false);
    QCOMPARE(client.shellBorderWidth(), 7U);
    QCOMPARE(client.shellBorderRadius(), 12U);
    QCOMPARE(client.syncHyprlandWindowBorders(), false);
    QCOMPARE(client.shellInnerSpacing(), 0U);
    QCOMPARE(client.shellOuterSpacing(), 32U);
    QCOMPARE(client.syncHyprlandWindowSpacing(), false);
  }

  void tracksLauncherFavoritesWithRevisionCoherence() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(client.revision(), 0ULL);

    QSignalSpy favoritesChanged(
        &client, &HyprShelld::ConfigClient::launcherFavoritesChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);
    const QStringList ordered{
        QStringLiteral("missing.desktop"),
        QStringLiteral("present.desktop"),
        QStringLiteral("another-missing.desktop"),
    };
    client.setLauncherFavoriteDesktopIds(ordered);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.launcherFavoriteDesktopIds(), ordered,
                              3000);
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(favoritesChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 1);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setLauncherFavoriteDesktopIds(
        {QStringLiteral("same.desktop"), QStringLiteral("same.desktop")});
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.lastErrorName(),
             QStringLiteral(
                 "org.hyprshelld.Config1.Error.InvalidLauncherFavorites"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("launcher-favorites"));
    QCOMPARE(client.launcherFavoriteDesktopIds(), ordered);
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(favoritesChanged.count(), 1);

    client.setLauncherFavoriteDesktopIds(ordered);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(favoritesChanged.count(), 1);
    QVERIFY(client.lastErrorName().isEmpty());

    const QStringList reordered{
        QStringLiteral("present.desktop"),
        QStringLiteral("missing.desktop"),
    };
    QDBusInterface external(busName, objectPath, interfaceName, bus_);
    QDBusPendingReply<qulonglong> externalChange = external.asyncCall(
        QStringLiteral("SetLauncherFavoriteDesktopIds"), reordered);
    externalChange.waitForFinished();
    QVERIFY2(!externalChange.isError(),
             qPrintable(externalChange.error().message()));
    QCOMPARE(externalChange.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(client.launcherFavoriteDesktopIds(), reordered,
                              3000);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(favoritesChanged.count(), 2);
    QCOMPARE(revisionChanged.count(), 2);

    const QStringList noInvalidatedProperties;
    const auto inject =
        [&client, &noInvalidatedProperties](const QVariantMap &properties) {
          return QMetaObject::invokeMethod(
              &client, "propertiesChanged", Qt::DirectConnection,
              Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, properties),
              Q_ARG(QStringList, noInvalidatedProperties));
        };
    const auto verifyRejectedAndRefreshed = [&client, &reordered] {
      QCOMPARE(client.available(), false);
      QCOMPARE(client.launcherFavoriteDesktopIds(), reordered);
      QCOMPARE(client.revision(), 2ULL);
      QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    };

    QVERIFY(inject({
        {QStringLiteral("LauncherFavoriteDesktopIds"), reordered},
    }));
    verifyRejectedAndRefreshed();

    QVERIFY(inject({
        {QStringLiteral("LauncherFavoriteDesktopIds"),
         QVariantList{QStringLiteral("wrong-wire-type.desktop")}},
        {QStringLiteral("Revision"), qulonglong(3)},
    }));
    verifyRejectedAndRefreshed();

    QString unmatchedSurrogate;
    unmatchedSurrogate.append(QChar(0xd800));
    auto control = QStringLiteral("control.desktop");
    control.append(QChar::Null);
    QStringList tooMany;
    for (int index = 0; index < 65; ++index) {
      tooMany.append(QStringLiteral("app-%1.desktop").arg(index));
    }
    const QList<QStringList> malformedFavorites{
        {QString()},
        {QString(513, QLatin1Char('x'))},
        {QStringLiteral("same.desktop"), QStringLiteral("same.desktop")},
        {control},
        tooMany,
        {unmatchedSurrogate},
    };
    for (const auto &malformed : malformedFavorites) {
      QVERIFY(inject({
          {QStringLiteral("LauncherFavoriteDesktopIds"), malformed},
          {QStringLiteral("Revision"), qulonglong(3)},
      }));
      verifyRejectedAndRefreshed();
    }

    const QStringList different{QStringLiteral("different.desktop")};
    QVERIFY(inject({
        {QStringLiteral("LauncherFavoriteDesktopIds"), different},
        {QStringLiteral("Revision"), qulonglong(1)},
    }));
    verifyRejectedAndRefreshed();

    QVERIFY(inject({
        {QStringLiteral("LauncherFavoriteDesktopIds"), different},
        {QStringLiteral("Revision"), qulonglong(2)},
    }));
    verifyRejectedAndRefreshed();

    QVERIFY(inject({
        {QStringLiteral("LauncherFavoriteDesktopIds"), reordered},
        {QStringLiteral("Revision"), qulonglong(2)},
    }));
    QCOMPARE(client.available(), true);
    QCOMPARE(client.launcherFavoriteDesktopIds(), reordered);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(favoritesChanged.count(), 2);
    QCOMPARE(revisionChanged.count(), 2);

    client.resetLauncherFavoriteDesktopIds();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.launcherFavoriteDesktopIds(),
                              QStringList(), 3000);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(favoritesChanged.count(), 3);
    QCOMPARE(revisionChanged.count(), 3);

    client.resetLauncherFavoriteDesktopIds();
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(favoritesChanged.count(), 3);

    client.setLauncherFavoriteDesktopIds(ordered);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.launcherFavoriteDesktopIds(), ordered,
                              3000);
    QCOMPARE(client.revision(), 4ULL);
    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QCOMPARE(client.launcherFavoriteDesktopIds(), ordered);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.launcherFavoriteDesktopIds(), ordered);
    QCOMPARE(client.revision(), 4ULL);
  }

  void tracksSearchSettingsWithStrictRevisionedProjections() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.searchDefaultSurfaceMode(),
             QStringLiteral("full-launcher"));
    QCOMPARE(client.searchApplicationResultsEnabled(), true);
    QCOMPARE(client.searchWebResultsEnabled(), true);
    QCOMPARE(client.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(client.searchFilesystemEnabled(), false);
    QCOMPARE(client.searchFilesystemRoots(), QVariantList());
    QCOMPARE(client.searchFilesystemIncludeHidden(), false);
    QCOMPARE(client.searchFilesystemFollowSymlinks(), false);
    QCOMPARE(client.searchFilesystemIncludeNestedMounts(), false);
    QCOMPARE(client.searchFilesystemAllowRemoteFilesystems(), false);
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), false);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), false);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), false);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), false);
    QCOMPARE(client.revision(), 0ULL);

    QSignalSpy experienceChanged(
        &client, &HyprShelld::ConfigClient::searchExperienceChanged);
    QSignalSpy filesystemChanged(
        &client, &HyprShelld::ConfigClient::searchFilesystemChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);

    client.setSearchExperience(QStringLiteral("search-bar"), false, false,
                               QStringLiteral("brave"));
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchDefaultSurfaceMode(),
                              QStringLiteral("search-bar"), 3000);
    QCOMPARE(client.searchApplicationResultsEnabled(), false);
    QCOMPARE(client.searchWebResultsEnabled(), false);
    QCOMPARE(client.searchWebEngine(), QStringLiteral("brave"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(experienceChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 1);

    client.setSearchExperience(QStringLiteral("launcher"), false, false,
                               QStringLiteral("brave"));
    QCOMPARE(client.busy(), false);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchExperience"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("search-experience"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(experienceChanged.count(), 1);

    client.setSearchExperience(QStringLiteral("search-bar"), false, false,
                               QStringLiteral("custom"));
    QCOMPARE(client.busy(), false);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchExperience"));
    QCOMPARE(client.revision(), 1ULL);

    const QVariantList requestedRoots{
        QVariantMap{
            {QStringLiteral("path"),
             QStringLiteral("/home/example/../user/Documents")},
            {QStringLiteral("excludedRelativePathPrefixes"),
             QStringList{QStringLiteral("Private"),
                         QStringLiteral("Projects/generated")}},
        },
        QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/srv/reference")},
            {QStringLiteral("excludedRelativePathPrefixes"), QVariantList{}},
        },
    };
    const QVariantList expectedRoots{
        QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/home/user/Documents")},
            {QStringLiteral("excludedRelativePathPrefixes"),
             QStringList{QStringLiteral("Private"),
                         QStringLiteral("Projects/generated")}},
        },
        QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/srv/reference")},
            {QStringLiteral("excludedRelativePathPrefixes"), QStringList{}},
        },
    };
    client.setSearchFilesystem(true, requestedRoots, true, true, true, true);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchFilesystemRoots().size(), 2, 3000);
    const auto observedRoots = client.searchFilesystemRoots();
    const auto observedDocuments = observedRoots.at(0).toMap();
    QCOMPARE(observedDocuments.size(), 2);
    QCOMPARE(observedDocuments.value(QStringLiteral("path")).toString(),
             QStringLiteral("/home/user/Documents"));
    QCOMPARE(
        observedDocuments.value(QStringLiteral("excludedRelativePathPrefixes"))
            .toStringList(),
        QStringList(
            {QStringLiteral("Private"), QStringLiteral("Projects/generated")}));
    const auto observedReference = observedRoots.at(1).toMap();
    QCOMPARE(observedReference.size(), 2);
    QCOMPARE(observedReference.value(QStringLiteral("path")).toString(),
             QStringLiteral("/srv/reference"));
    QCOMPARE(
        observedReference.value(QStringLiteral("excludedRelativePathPrefixes"))
            .toStringList(),
        QStringList());
    QCOMPARE(observedRoots, expectedRoots);
    QCOMPARE(client.searchFilesystemEnabled(), true);
    QCOMPARE(client.searchFilesystemIncludeHidden(), true);
    QCOMPARE(client.searchFilesystemFollowSymlinks(), true);
    QCOMPARE(client.searchFilesystemIncludeNestedMounts(), true);
    QCOMPARE(client.searchFilesystemAllowRemoteFilesystems(), true);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(filesystemChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 2);
    QVERIFY(client.lastErrorName().isEmpty());

    const QList<QVariantList> malformedRoots{
        QVariantList{},
        {QStringLiteral("not-a-map")},
        {QVariantMap{{QStringLiteral("path"), QStringLiteral("/root")}}},
        {QVariantMap{
            {QStringLiteral("path"), QStringLiteral("relative")},
            {QStringLiteral("excludedRelativePathPrefixes"), QStringList{}},
        }},
        {QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/root")},
            {QStringLiteral("excludedRelativePathPrefixes"), QVariantList{1}},
        }},
        {QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/root")},
            {QStringLiteral("excludedRelativePathPrefixes"),
             QStringList{QStringLiteral("a/../b")}},
        }},
    };
    for (const auto &malformed : malformedRoots) {
      client.setSearchFilesystem(true, malformed, false, false, false, false);
      QCOMPARE(client.busy(), false);
      QCOMPARE(client.lastErrorName(),
               QStringLiteral(
                   "org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
      QCOMPARE(client.lastErrorOperation(),
               QStringLiteral("search-filesystem"));
      QCOMPARE(client.searchFilesystemRoots(), expectedRoots);
      QCOMPARE(client.revision(), 2ULL);
      QCOMPARE(filesystemChanged.count(), 1);
    }

    const QStringList noInvalidatedProperties;
    const auto inject =
        [&client, &noInvalidatedProperties](const QVariantMap &properties) {
          return QMetaObject::invokeMethod(
              &client, "propertiesChanged", Qt::DirectConnection,
              Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, properties),
              Q_ARG(QStringList, noInvalidatedProperties));
        };
    const auto verifyRejectedAndRefreshed = [&client, &expectedRoots] {
      QCOMPARE(client.available(), false);
      QCOMPARE(client.searchDefaultSurfaceMode(), QStringLiteral("search-bar"));
      QCOMPARE(client.searchFilesystemRoots(), expectedRoots);
      QCOMPARE(client.revision(), 2ULL);
      QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    };

    QVERIFY(inject({
        {QStringLiteral("SearchDefaultSurfaceMode"),
         QStringLiteral("full-launcher")},
        {QStringLiteral("Revision"), qulonglong(3)},
    }));
    verifyRejectedAndRefreshed();

    QVERIFY(inject({
        {QStringLiteral("SearchDefaultSurfaceMode"),
         QStringLiteral("launcher")},
        {QStringLiteral("SearchApplicationResultsEnabled"), true},
        {QStringLiteral("SearchWebResultsEnabled"), true},
        {QStringLiteral("SearchWebEngine"), QStringLiteral("duckduckgo")},
        {QStringLiteral("Revision"), qulonglong(3)},
    }));
    verifyRejectedAndRefreshed();

    const QVariantMap malformedFilesystemProjection{
        {QStringLiteral("SearchFilesystemEnabled"), false},
        {QStringLiteral("SearchFilesystemRoots"), expectedRoots},
        {QStringLiteral("SearchFilesystemIncludeHidden"), false},
        {QStringLiteral("SearchFilesystemFollowSymlinks"), false},
        {QStringLiteral("SearchFilesystemIncludeNestedMounts"), false},
        {QStringLiteral("SearchFilesystemAllowRemoteFilesystems"), false},
        {QStringLiteral("Revision"), qulonglong(3)},
    };
    QVERIFY(inject(malformedFilesystemProjection));
    verifyRejectedAndRefreshed();

    const HyprShelld::SearchFilesystemRoots duplicateRoots{
        {.path = QStringLiteral("/same")},
        {.path = QStringLiteral("/same/.")},
    };
    auto duplicateProjection = malformedFilesystemProjection;
    duplicateProjection.insert(
        QStringLiteral("SearchFilesystemRoots"),
        QVariant::fromValue<HyprShelld::SearchFilesystemRoots>(duplicateRoots));
    QVERIFY(inject(duplicateProjection));
    verifyRejectedAndRefreshed();

    auto enabledWithoutRootsProjection = malformedFilesystemProjection;
    enabledWithoutRootsProjection.insert(
        QStringLiteral("SearchFilesystemEnabled"), true);
    enabledWithoutRootsProjection.insert(
        QStringLiteral("SearchFilesystemRoots"),
        QVariant::fromValue<HyprShelld::SearchFilesystemRoots>({}));
    QVERIFY(inject(enabledWithoutRootsProjection));
    verifyRejectedAndRefreshed();

    const HyprShelld::SearchFilesystemRoots typedExpectedRoots{
        {
            .path = QStringLiteral("/home/user/Documents"),
            .excludedRelativePathPrefixes =
                {
                    QStringLiteral("Private"),
                    QStringLiteral("Projects/generated"),
                },
        },
        {.path = QStringLiteral("/srv/reference")},
    };
    const QVariantMap differentAtSameRevision{
        {QStringLiteral("SearchFilesystemEnabled"), false},
        {QStringLiteral("SearchFilesystemRoots"),
         QVariant::fromValue<HyprShelld::SearchFilesystemRoots>(
             typedExpectedRoots)},
        {QStringLiteral("SearchFilesystemIncludeHidden"), false},
        {QStringLiteral("SearchFilesystemFollowSymlinks"), false},
        {QStringLiteral("SearchFilesystemIncludeNestedMounts"), false},
        {QStringLiteral("SearchFilesystemAllowRemoteFilesystems"), false},
        {QStringLiteral("Revision"), qulonglong(2)},
    };
    QVERIFY(inject(differentAtSameRevision));
    verifyRejectedAndRefreshed();

    client.resetSearchFilesystem();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchFilesystemRoots(), QVariantList(),
                              3000);
    QCOMPARE(client.searchFilesystemEnabled(), false);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(filesystemChanged.count(), 2);

    client.resetSearchExperience();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchDefaultSurfaceMode(),
                              QStringLiteral("full-launcher"), 3000);
    QCOMPARE(client.searchApplicationResultsEnabled(), true);
    QCOMPARE(client.searchWebResultsEnabled(), true);
    QCOMPARE(client.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(experienceChanged.count(), 2);

    client.setSearchExperience(QStringLiteral("search-bar"), true, true,
                               QStringLiteral("kagi"));
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchWebEngine(), QStringLiteral("kagi"),
                              3000);
    client.setSearchFilesystem(true, expectedRoots, false, false, true, false);
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchFilesystemRoots(), expectedRoots,
                              3000);
    QCOMPARE(client.revision(), 6ULL);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QCOMPARE(client.searchWebEngine(), QStringLiteral("kagi"));
    QCOMPARE(client.searchFilesystemRoots(), expectedRoots);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.searchDefaultSurfaceMode(), QStringLiteral("search-bar"));
    QCOMPARE(client.searchWebEngine(), QStringLiteral("kagi"));
    QCOMPARE(client.searchFilesystemEnabled(), true);
    QCOMPARE(client.searchFilesystemRoots(), expectedRoots);
    QCOMPARE(client.searchFilesystemIncludeNestedMounts(), true);
    QCOMPARE(client.revision(), 6ULL);
  }

  void tracksAdvancedFilesystemIndexingAndPreservesItAcrossBaselineSaves() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), false);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), false);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), false);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), false);

    QSignalSpy filesystemChanged(
        &client, &HyprShelld::ConfigClient::searchFilesystemChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);

    client.setSearchFilesystemIndexing(true, false, false, false, false, false,
                                       false, 2U, false);
    QCOMPARE(client.busy(), false);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    QCOMPARE(client.lastErrorOperation(),
             QStringLiteral("search-filesystem-indexing"));
    QCOMPARE(client.revision(), 0ULL);
    QCOMPARE(filesystemChanged.count(), 0);

    client.clearError();
    client.setSearchFilesystemIndexing(false, false, false, false, false, false,
                                       false, 5U, true);
    QCOMPARE(client.busy(), false);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    QCOMPARE(client.revision(), 0ULL);

    client.clearError();
    client.setSearchFilesystemIndexing(false, false, false, false, false, true,
                                       false, 5U, false);
    QCOMPARE(client.busy(), false);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    QCOMPARE(client.revision(), 0ULL);

    client.clearError();
    client.setSearchFilesystemIndexing(true, false, true, true, true, true,
                                       true, 10U, true);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(
        client.searchFilesystemSearchTextAndMarkupContents(), true, 3000);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), true);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), true);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), true);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), true);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), true);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 10U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), true);
    QCOMPARE(client.searchFilesystemEnabled(), false);
    QCOMPARE(client.searchFilesystemRoots(), QVariantList());
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(filesystemChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 1);

    const QVariantList roots{
        QVariantMap{
            {QStringLiteral("path"), QStringLiteral("/home/example/Documents")},
            {QStringLiteral("excludedRelativePathPrefixes"), QStringList{}},
        },
    };
    client.setSearchFilesystem(true, roots, false, false, false, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.searchFilesystemEnabled(), true, 3000);
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), true);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), true);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), true);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), true);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), true);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), true);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 10U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), true);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(filesystemChanged.count(), 2);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), true);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), true);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), true);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), true);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), true);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), true);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 10U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), true);
    QCOMPARE(client.revision(), 2ULL);

    client.resetSearchFilesystem();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.searchFilesystemEnabled(), false);
    QCOMPARE(client.searchFilesystemRoots(), QVariantList());
    QCOMPARE(client.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(client.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(client.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(client.searchFilesystemSearchMediaMetadata(), false);
    QCOMPARE(client.searchFilesystemSearchEmbeddedGpsLocation(), false);
    QCOMPARE(client.searchFilesystemSearchUserExtendedAttributes(), false);
    QCOMPARE(client.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(client.searchFilesystemShowMatchedExcerpts(), false);
    QCOMPARE(client.revision(), 3ULL);
  }

  void tracksAppearanceModeAndRejectsMalformedProjections() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.defaultAppearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), 0ULL);

    QSignalSpy appearanceModeChanged(
        &client, &HyprShelld::ConfigClient::appearanceModeChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);

    client.setAppearanceMode(QStringLiteral("light"));
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.appearanceMode(), QStringLiteral("light"),
                              3000);
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(appearanceModeChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 1);

    client.setAppearanceMode(QStringLiteral("system"));
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(
        client.lastErrorName(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidAppearanceMode"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("appearance-mode"));
    QCOMPARE(client.appearanceMode(), QStringLiteral("light"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(appearanceModeChanged.count(), 1);

    client.setAppearanceMode(QStringLiteral("automatic"));
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.appearanceMode(),
                              QStringLiteral("automatic"), 3000);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(appearanceModeChanged.count(), 2);

    client.resetAppearanceMode();
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.appearanceMode(), QStringLiteral("dark"),
                              3000);
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(appearanceModeChanged.count(), 3);

    const QStringList noInvalidatedProperties;
    const auto inject =
        [&client, &noInvalidatedProperties](const QVariantMap &properties) {
          return QMetaObject::invokeMethod(
              &client, "propertiesChanged", Qt::DirectConnection,
              Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, properties),
              Q_ARG(QStringList, noInvalidatedProperties));
        };

    QVERIFY(inject({
        {QStringLiteral("AppearanceMode"), QStringLiteral("light")},
    }));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), 3ULL);
    QCOMPARE(appearanceModeChanged.count(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    QVERIFY(inject({
        {QStringLiteral("AppearanceMode"), 1U},
        {QStringLiteral("Revision"), qulonglong(4)},
    }));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), 3ULL);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    QVERIFY(inject({
        {QStringLiteral("AppearanceMode"), QStringLiteral("system")},
        {QStringLiteral("Revision"), qulonglong(4)},
    }));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), 3ULL);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    QVERIFY(inject({
        {QStringLiteral("AppearanceMode"), QStringLiteral("light")},
        {QStringLiteral("Revision"), qulonglong(3)},
    }));
    QCOMPARE(client.available(), false);
    QCOMPARE(client.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.revision(), 3ULL);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    QDBusInterface external(busName, objectPath, interfaceName, bus_);
    QDBusPendingReply<qulonglong> changed = external.asyncCall(
        QStringLiteral("SetAppearanceMode"), QStringLiteral("light"));
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 4ULL);
    QTRY_COMPARE_WITH_TIMEOUT(client.appearanceMode(), QStringLiteral("light"),
                              3000);
    QCOMPARE(client.revision(), 4ULL);
    QCOMPARE(appearanceModeChanged.count(), 4);

    const QStringList invalidatedAppearance{
        QStringLiteral("AppearanceMode"),
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, QVariantMap()),
        Q_ARG(QStringList, invalidatedAppearance)));
    QCOMPARE(client.available(), false);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.appearanceMode(), QStringLiteral("light"));
    QCOMPARE(client.revision(), 4ULL);
  }

  void olderServiceCanStillPublishBasicNightLightSettings() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QDBusInterface properties(busName, objectPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus_);
    const QDBusReply<QVariantMap> snapshot = properties.call(QStringLiteral("GetAll"), interfaceName);
    QVERIFY(snapshot.isValid());
    auto previous = snapshot.value();
    previous.remove(QStringLiteral("NightLightBrightness"));
    previous.remove(QStringLiteral("NightLightTwilight"));
    previous.remove(QStringLiteral("NightLightCurrentBrightness"));
    previous.remove(QStringLiteral("NightLightOverride"));
    stopService();
    LegacyTimePropertiesFixture fixture(bus_, previous);
    QVERIFY(fixture.start());
    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY(client.available());
    QCOMPARE(client.nightLightTemperature(), 4000U);
    QVERIFY(!client.nightLightRoutineSupported());
    client.setNightLightEnabled(true);
    client.setNightLightTemperature(3900);
    client.setNightLightDimming(75);
    client.setNightLightTwilight(true);
    client.setNightLightOverride(QStringLiteral("pause"));
    client.applySunsetRoutine();
    QVERIFY(!client.busy());
    QCOMPARE(client.lastErrorName(), QStringLiteral("org.hyprshelld.Config1.Error.Unavailable"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("night-light"));
    QCOMPARE(fixture.unexpectedCalls, 0);
  }

  void sunsetPreferencesStayInSyncAndSurviveRestart() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    HyprShelld::ConfigClient settings(bus_, nullptr);
    HyprShelld::ConfigClient bar(bus_, nullptr);
    QTRY_VERIFY(settings.nightLightRoutineSupported() && bar.nightLightRoutineSupported());
    QCOMPARE(settings.nightLightBrightness(), 100U);
    QVERIFY(!settings.nightLightTwilight());
    QCOMPARE(settings.nightLightOverride(), QStringLiteral("auto"));

    settings.setNightLightDimming(80);
    QTRY_VERIFY(!settings.busy());
    QTRY_COMPARE(bar.nightLightBrightness(), 80U);
    bar.setNightLightTwilight(true);
    QTRY_VERIFY(!bar.busy());
    QTRY_VERIFY(settings.nightLightTwilight());
    settings.setNightLightSettings(false, true, QStringLiteral("time"), 1260, 420,
                                   QStringLiteral("manual"), false, 0, 0, 3800, 6400, true);
    QTRY_VERIFY(!settings.busy());
    QTRY_COMPARE(bar.nightLightTemperature(), 3800U);
    QCOMPARE(bar.nightLightBrightness(), 80U);
    QVERIFY(bar.nightLightTwilight());
    const auto revision = bar.revision();
    bar.setNightLightDimming(49);
    QTRY_VERIFY(!bar.busy());
    QCOMPARE(bar.lastErrorOperation(), QStringLiteral("night-light"));
    QCOMPARE(bar.nightLightBrightness(), 80U);
    QCOMPARE(bar.revision(), revision);

    stopService();
    QTRY_VERIFY(!bar.nightLightRoutineSupported() && !settings.nightLightRoutineSupported());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY(bar.nightLightRoutineSupported() && settings.nightLightRoutineSupported());
    QCOMPARE(bar.revision(), revision);
    QCOMPARE(bar.nightLightBrightness(), 80U);
    QVERIFY(bar.nightLightTwilight());
    bar.resetNightLightSettings();
    QTRY_VERIFY(!bar.busy());
    QTRY_COMPARE(settings.nightLightBrightness(), 100U);
    QVERIFY(!settings.nightLightTwilight());
  }

  void tracksAppearanceAutomationAndNightLightConfiguration() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.revision(), 0ULL);
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.appearanceDarkStartMinute(), 18U * 60U);
    QCOMPARE(client.appearanceLightStartMinute(), 6U * 60U);
    QCOMPARE(client.appearanceLocationSource(), QStringLiteral("manual"));
    QCOMPARE(client.appearanceHasLocation(), false);
    QCOMPARE(client.nightLightEnabled(), false);
    QCOMPARE(client.nightLightAutomatic(), true);
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.nightLightDarkStartMinute(), 20U * 60U);
    QCOMPARE(client.nightLightLightStartMinute(), 6U * 60U);
    QCOMPARE(client.nightLightTemperature(), 4000U);
    QCOMPARE(client.nightLightDayTemperature(), 6500U);
    QCOMPARE(client.nightLightGradual(), true);

    QSignalSpy appearanceAutomationChanged(
        &client, &HyprShelld::ConfigClient::appearanceAutomationChanged);
    client.setAppearanceAutomation(
        QStringLiteral("schedule"), QStringLiteral("location"), 19U * 60U,
        6U * 60U + 30U, QStringLiteral("manual"), true, 51.5074, -0.1278);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(appearanceAutomationChanged.count(), 1, 3000);
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("schedule"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("location"));
    QCOMPARE(client.appearanceDarkStartMinute(), 19U * 60U);
    QCOMPARE(client.appearanceLightStartMinute(), 6U * 60U + 30U);
    QCOMPARE(client.appearanceLocationSource(), QStringLiteral("manual"));
    QCOMPARE(client.appearanceHasLocation(), true);
    QCOMPARE(client.appearanceLatitude(), 51.5074);
    QCOMPARE(client.appearanceLongitude(), -0.1278);
    QCOMPARE(client.revision(), 1ULL);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setAppearanceAutomation(QStringLiteral("schedule"),
                                   QStringLiteral("time"), 6U * 60U, 6U * 60U,
                                   QStringLiteral("manual"), false, 0.0, 0.0);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.lastErrorName(),
             QStringLiteral(
                 "org.hyprshelld.Config1.Error.InvalidAppearanceAutomation"));
    QCOMPARE(client.lastErrorOperation(),
             QStringLiteral("appearance-automation"));
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("schedule"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("location"));
    QCOMPARE(client.revision(), 1ULL);
    QCOMPARE(appearanceAutomationChanged.count(), 1);

    QSignalSpy nightLightChanged(&client,
                                 &HyprShelld::ConfigClient::nightLightChanged);
    client.setNightLightSettings(false, false, QStringLiteral("location"),
                                 21U * 60U, 7U * 60U, QStringLiteral("manual"),
                                 true, 35.6762, 139.6503, 3300U, 6800U, false);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(nightLightChanged.count(), 1, 3000);
    QCOMPARE(client.nightLightEnabled(), false);
    QCOMPARE(client.nightLightAutomatic(), false);
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("location"));
    QCOMPARE(client.nightLightDarkStartMinute(), 21U * 60U);
    QCOMPARE(client.nightLightLightStartMinute(), 7U * 60U);
    QCOMPARE(client.nightLightLocationSource(), QStringLiteral("manual"));
    QCOMPARE(client.nightLightHasLocation(), true);
    QCOMPARE(client.nightLightLatitude(), 35.6762);
    QCOMPARE(client.nightLightLongitude(), 139.6503);
    QCOMPARE(client.nightLightTemperature(), 3300U);
    QCOMPARE(client.nightLightDayTemperature(), 6800U);
    QCOMPARE(client.nightLightGradual(), false);
    QCOMPARE(client.revision(), 2ULL);
    QVERIFY(client.lastErrorName().isEmpty());

    client.setNightLightSettings(false, true, QStringLiteral("time"), 20U * 60U,
                                 6U * 60U, QStringLiteral("manual"), false, 0.0,
                                 0.0, 6001U, 6500U, true);
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QCOMPARE(client.lastErrorName(),
             QStringLiteral(
                 "org.hyprshelld.Config1.Error.InvalidNightLightSettings"));
    QCOMPARE(client.lastErrorOperation(), QStringLiteral("night-light"));
    QCOMPARE(client.nightLightTemperature(), 3300U);
    QCOMPARE(client.nightLightDayTemperature(), 6800U);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(nightLightChanged.count(), 1);

    stopService();
    QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
    QCOMPARE(client.revision(), 2ULL);
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("schedule"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("location"));
    QCOMPARE(client.appearanceLatitude(), 51.5074);
    QCOMPARE(client.appearanceLongitude(), -0.1278);
    QCOMPARE(client.nightLightAutomatic(), false);
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("location"));
    QCOMPARE(client.nightLightLatitude(), 35.6762);
    QCOMPARE(client.nightLightLongitude(), 139.6503);
    QCOMPARE(client.nightLightTemperature(), 3300U);
    QCOMPARE(client.nightLightDayTemperature(), 6800U);

    client.resetAppearanceAutomation();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 3ULL, 3000);
    QCOMPARE(client.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(client.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.appearanceDarkStartMinute(), 18U * 60U);
    QCOMPARE(client.appearanceLightStartMinute(), 6U * 60U);
    QCOMPARE(client.appearanceHasLocation(), false);
    QCOMPARE(client.appearanceLatitude(), 0.0);
    QCOMPARE(client.appearanceLongitude(), 0.0);

    client.resetNightLightSettings();
    QVERIFY(client.busy());
    QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(client.revision(), 4ULL, 3000);
    QCOMPARE(client.nightLightEnabled(), false);
    QCOMPARE(client.nightLightAutomatic(), true);
    QCOMPARE(client.nightLightScheduleMode(), QStringLiteral("time"));
    QCOMPARE(client.nightLightDarkStartMinute(), 20U * 60U);
    QCOMPARE(client.nightLightLightStartMinute(), 6U * 60U);
    QCOMPARE(client.nightLightHasLocation(), false);
    QCOMPARE(client.nightLightLatitude(), 0.0);
    QCOMPARE(client.nightLightLongitude(), 0.0);
    QCOMPARE(client.nightLightTemperature(), 4000U);
    QCOMPARE(client.nightLightDayTemperature(), 6500U);
    QCOMPARE(client.nightLightGradual(), true);

    QSignalSpy appearanceRuntimeChanged(
        &client, &HyprShelld::ConfigClient::appearanceRuntimeChanged);
    QSignalSpy nightLightRuntimeChanged(
        &client, &HyprShelld::ConfigClient::nightLightRuntimeChanged);
    QSignalSpy revisionChanged(&client,
                               &HyprShelld::ConfigClient::revisionChanged);
    const auto revisionBeforeRuntime = client.revision();
    const QStringList noInvalidatedProperties;
    const QVariantMap appearanceRuntime{
        {QStringLiteral("ScheduledAppearanceMode"), QStringLiteral("dark")},
        {QStringLiteral("AppearanceNextTransition"),
         QStringLiteral("2030-01-02T06:00:00-05:00")},
        {QStringLiteral("AppearanceSunrise"),
         QStringLiteral("2030-01-02T07:23:00-05:00")},
        {QStringLiteral("AppearanceSunset"),
         QStringLiteral("2030-01-02T17:11:00-05:00")},
        {QStringLiteral("AppearanceAutomationStatus"),
         QStringLiteral("test-schedule")},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, appearanceRuntime),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), true);
    QCOMPARE(client.scheduledAppearanceMode(), QStringLiteral("dark"));
    QCOMPARE(client.appearanceNextTransition(),
             QStringLiteral("2030-01-02T06:00:00-05:00"));
    QCOMPARE(client.appearanceAutomationStatus(),
             QStringLiteral("test-schedule"));
    QCOMPARE(client.revision(), revisionBeforeRuntime);
    QCOMPARE(appearanceRuntimeChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 0);

    const QVariantMap nightLightRuntime{
        {QStringLiteral("HyprsunsetAvailable"), false},
        {QStringLiteral("NightLightRuntimeState"),
         QStringLiteral("test-running")},
        {QStringLiteral("NightLightCurrentTemperature"), 4321U},
        {QStringLiteral("NightLightCurrentBrightness"), 87U},
        {QStringLiteral("NightLightOverride"), QStringLiteral("warm")},
        {QStringLiteral("NightLightNextTransition"),
         QStringLiteral("2030-01-02T07:00:00-05:00")},
        {QStringLiteral("NightLightSunrise"),
         QStringLiteral("2030-01-02T07:23:00-05:00")},
        {QStringLiteral("NightLightSunset"),
         QStringLiteral("2030-01-02T17:11:00-05:00")},
        {QStringLiteral("NightLightStatus"), QStringLiteral("test-status")},
    };
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, nightLightRuntime),
        Q_ARG(QStringList, noInvalidatedProperties)));
    QCOMPARE(client.available(), true);
    QCOMPARE(client.hyprsunsetAvailable(), false);
    QCOMPARE(client.nightLightRuntimeState(), QStringLiteral("test-running"));
    QCOMPARE(client.nightLightCurrentTemperature(), 4321U);
    QCOMPARE(client.nightLightCurrentBrightness(), 87U);
    QCOMPARE(client.nightLightOverride(), QStringLiteral("warm"));
    QCOMPARE(client.nightLightNextTransition(),
             QStringLiteral("2030-01-02T07:00:00-05:00"));
    QCOMPARE(client.nightLightStatus(), QStringLiteral("test-status"));
    QCOMPARE(client.revision(), revisionBeforeRuntime);
    QCOMPARE(nightLightRuntimeChanged.count(), 1);
    QCOMPARE(revisionChanged.count(), 0);
  }

  void exposesAnExactRevisionTokenBeyondQmlIntegerPrecision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    HyprShelld::ConfigClient client(bus_, nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);

    constexpr qulonglong exactRevision = 9'007'199'254'740'993ULL;
    const QVariantMap revisionChange{
        {QStringLiteral("Revision"),
         QVariant::fromValue<qulonglong>(exactRevision)},
    };
    const QStringList noInvalidatedProperties;
    QVERIFY(QMetaObject::invokeMethod(
        &client, "propertiesChanged", Qt::DirectConnection,
        Q_ARG(QString, interfaceName), Q_ARG(QVariantMap, revisionChange),
        Q_ARG(QStringList, noInvalidatedProperties)));

    QCOMPARE(client.revision(), exactRevision);
    QCOMPARE(client.revisionToken(), QStringLiteral("9007199254740993"));
  }

private:
  static bool installClockSchema(const QString &root) {
    const auto dir = root + "/data/glib-2.0/schemas";
    if (!QDir().mkpath(dir)) return false;
    QFile file(dir + "/clock.gschema.xml");
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(R"(<schemalist>
      <schema id="org.gnome.desktop.interface" path="/org/gnome/desktop/interface/">
        <key name="clock-format" type="s">
          <choices><choice value="12h"/><choice value="24h"/></choices>
          <default>'24h'</default>
        </key>
      </schema>
    </schemalist>)");
    file.close();
    return QProcess::execute("/usr/bin/glib-compile-schemas", {"--strict", dir}) == 0;
  }

  QByteArray clockSetting(const QString &value = {}) const {
    QProcess tool;
    auto environment = process_.processEnvironment();
    if (environment.value("GSETTINGS_BACKEND") != "keyfile") return "unsafe backend";
    tool.setProcessEnvironment(environment);
    QStringList arguments{value.isEmpty() ? "get" : "set", "org.gnome.desktop.interface", "clock-format"};
    if (!value.isEmpty()) arguments << value;
    tool.start("/usr/bin/gsettings", arguments);
    if (!tool.waitForFinished(3000) || tool.exitStatus() != QProcess::NormalExit || tool.exitCode())
      return "failed";
    return tool.readAllStandardOutput().trimmed();
  }

  bool startService(const QString &root, const QString &settingsBackend = {}) {
    stopService();
    processError_.clear();

    auto environment = QProcessEnvironment::systemEnvironment();
    if (!settingsBackend.isEmpty()) {
      environment.insert("GSETTINGS_BACKEND", settingsBackend);
      environment.insert("XDG_DATA_DIRS", root + "/data");
      environment.remove("GSETTINGS_SCHEMA_DIR");
    }
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"),
                       root + QStringLiteral("/config"));
    environment.insert(QStringLiteral("XDG_STATE_HOME"),
                       root + QStringLiteral("/state"));
    environment.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"),
                       environment.value(QStringLiteral("DBUS_SESSION_BUS_ADDRESS")));
    environment.insert(QStringLiteral("XDG_DATA_HOME"), root + QStringLiteral("/data"));
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), root + QStringLiteral("/cache"));
    const auto runtime = root + QStringLiteral("/runtime");
    if (!QDir().mkpath(runtime) ||
        !QFile::setPermissions(runtime, QFileDevice::ReadOwner |
                              QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
      processError_ = QStringLiteral("Cannot create private test runtime");
      return false;
    }
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);

    process_.setProcessEnvironment(environment);
    process_.setProgram(executable_);
    process_.setProcessChannelMode(QProcess::MergedChannels);
    process_.start();
    if (!process_.waitForStarted(3000)) {
      processError_ = process_.errorString();
      return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
      if (process_.state() == QProcess::NotRunning) {
        processError_ = QString::fromUtf8(process_.readAll());
        return false;
      }

      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (registered.isValid() && registered.value()) {
        return true;
      }
      QTest::qWait(20);
    }

    processError_ = QStringLiteral("Timed out waiting for Config1 service");
    return false;
  }

  void stopService() {
    if (process_.state() != QProcess::NotRunning) {
      process_.terminate();
      if (!process_.waitForFinished(3000)) {
        process_.kill();
        process_.waitForFinished(3000);
      }
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1000) {
      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (!registered.isValid() || !registered.value()) {
        break;
      }
      QTest::qWait(10);
    }
  }

  QString executable_;
  QString processError_;
  QProcess process_;
  QDBusConnection bus_ = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(ConfigClientTest)

#include "config_client_test.moc"
