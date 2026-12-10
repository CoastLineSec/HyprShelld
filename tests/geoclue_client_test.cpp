#include "configd/automatic_time_zone.h"
#include "configd/geoclue_client.h"
#include "configd/config_service.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDateTime>
#include <QDBusObjectPath>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace {

using GeoTimestamp = std::pair<quint64, quint64>;
const QString timeService = QStringLiteral("org.freedesktop.timedate1");
const QString timePath = QStringLiteral("/org/freedesktop/timedate1");
const QString service = QStringLiteral("org.freedesktop.GeoClue2");
const QString managerPath = QStringLiteral("/org/freedesktop/GeoClue2/Manager");
const QString clientPath = QStringLiteral("/org/freedesktop/GeoClue2/Client/1");
const QString validLocationPath =
    QStringLiteral("/org/freedesktop/GeoClue2/Location/valid");
const QString invalidLocationPath =
    QStringLiteral("/org/freedesktop/GeoClue2/Location/invalid");
const QString clientInterface =
    QStringLiteral("org.freedesktop.GeoClue2.Client");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");
const QString settingsDesktopId =
    QStringLiteral("io.github.CoastLineSec.HyprShelld.Settings");
constexpr quint32 cityAccuracyLevel = 4;

class FakeGeoClueManager final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.GeoClue2.Manager")

public:
  int getClientCalls = 0;
  int deleteClientCalls = 0;
  int failingGetClientCalls = 0;

public slots:
  QDBusObjectPath GetClient() {
    ++getClientCalls;
    if (failingGetClientCalls > 0) {
      --failingGetClientCalls;
      return QDBusObjectPath(QStringLiteral("/"));
    }
    return QDBusObjectPath(clientPath);
  }

  void DeleteClient(const QDBusObjectPath &path) {
    if (path.path() == clientPath) {
      ++deleteClientCalls;
    }
  }
};

class FakeGeoClueClient final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.GeoClue2.Client")
  Q_PROPERTY(QString DesktopId READ desktopId WRITE setDesktopId)
  Q_PROPERTY(quint32 RequestedAccuracyLevel READ requestedAccuracyLevel WRITE
                 setRequestedAccuracyLevel)
  Q_PROPERTY(bool Active READ active)
  Q_PROPERTY(QDBusObjectPath Location READ location)

public:
  explicit FakeGeoClueClient(QDBusConnection connection)
      : connection_(std::move(connection)) {}

  [[nodiscard]] QString desktopId() const { return desktopId_; }
  void setDesktopId(const QString &desktopId) { desktopId_ = desktopId; }
  [[nodiscard]] quint32 requestedAccuracyLevel() const {
    return requestedAccuracyLevel_;
  }
  void setRequestedAccuracyLevel(const quint32 accuracyLevel) {
    requestedAccuracyLevel_ = accuracyLevel;
  }
  [[nodiscard]] bool active() const { return active_; }
  [[nodiscard]] QDBusObjectPath location() const { return QDBusObjectPath(validLocationPath); }

  int startCalls = 0;
  int stopCalls = 0;
  int startReplyDelayMs = 0;
  bool permissionDenied = false;

  void publishActive(const bool active, const bool invalidate = false) {
    active_ = active;
    auto signal = QDBusMessage::createSignal(
        clientPath, propertiesInterface, QStringLiteral("PropertiesChanged"));
    signal.setArguments({
        clientInterface,
        invalidate ? QVariantMap()
                   : QVariantMap{{QStringLiteral("Active"), active}},
        invalidate ? QStringList{QStringLiteral("Active")} : QStringList(),
    });
    QVERIFY(connection_.send(signal));
  }

  void publishLocation(const QString &path) {
    emit LocationUpdated(QDBusObjectPath(QStringLiteral("/")),
                         QDBusObjectPath(path));
  }

public slots:
  void Start() {
    ++startCalls;
    if (permissionDenied) {
      sendErrorReply(QDBusError::AccessDenied,
                     QStringLiteral("Location permission denied"));
      return;
    }
    if (desktopId_ != settingsDesktopId ||
        requestedAccuracyLevel_ != cityAccuracyLevel) {
      sendErrorReply(QDBusError::InvalidArgs,
                     QStringLiteral("GeoClue client is not configured"));
      return;
    }
    active_ = true;
    if (startReplyDelayMs <= 0) {
      return;
    }

    setDelayedReply(true);
    const auto reply = message().createReply();
    QTimer::singleShot(
        startReplyDelayMs, this,
        [connection = connection_, reply] { connection.send(reply); });
  }

  void Stop() {
    ++stopCalls;
    active_ = false;
  }

signals:
  void LocationUpdated(const QDBusObjectPath &oldLocation,
                       const QDBusObjectPath &newLocation);

private:
  QDBusConnection connection_;
  QString desktopId_;
  quint32 requestedAccuracyLevel_ = 0;
  bool active_ = false;
};

class FakeTimedate final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.timedate1")
  Q_PROPERTY(QString Timezone MEMBER zone)

public:
  QString zone = QStringLiteral("Etc/UTC");
  bool deny = false;
  bool interactive = false;
  bool delay = false;
  int writes = 0;

public slots:
  void SetTimezone(const QString &target, bool prompt) {
    ++writes;
    interactive |= prompt || message().isInteractiveAuthorizationAllowed();
    if (deny) {
      sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Permission required"));
      return;
    }
    zone = target;
    if (delay) {
      setDelayedReply(true);
      QTimer::singleShot(250, this, [bus = connection(), reply = message().createReply()] {
        bus.send(reply);
      });
    }
  }
};

class ValidLocation final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.GeoClue2.Location")
  Q_PROPERTY(double Latitude READ latitude CONSTANT)
  Q_PROPERTY(double Longitude READ longitude CONSTANT)

public:
  Q_PROPERTY(double Accuracy MEMBER accuracy)
  Q_PROPERTY(GeoTimestamp Timestamp READ timestamp)
  double accuracy = 1500;
  qint64 seconds = 0;
  [[nodiscard]] GeoTimestamp timestamp() const { return {quint64(seconds), 0}; }
  [[nodiscard]] double latitude() const { return 40.7128; }
  [[nodiscard]] double longitude() const { return -74.0060; }
};

class InvalidLocation final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.GeoClue2.Location")
  Q_PROPERTY(QString Latitude READ latitude CONSTANT)
  Q_PROPERTY(double Longitude READ longitude CONSTANT)

public:
  [[nodiscard]] QString latitude() const { return QStringLiteral("40.7128"); }
  [[nodiscard]] double longitude() const { return -74.0060; }
};

HyprShelld::GeoClueClient::Options fastOptions(const int maximumAttempts = 3) {
  return {
      .maximumAttempts = maximumAttempts,
      .retryBaseDelayMs = 5,
      .maximumRetryDelayMs = 20,
  };
}

} // namespace

class GeoClueClientTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void init();
  void cleanup();

  void retriesToBoundAndLatchesUntilRetried();
  void configuresCityAccuracyBeforeStarting();
  void automaticZoneRequiresFreshConsentedLocation();
  void automaticZoneNeverPromptsOrOverridesExternalChanges();
  void expiredMeasurementRefreshesWithoutRestartingLocation();
  void permissionDenialRequiresDeliberateRetryWithSameOwner();
  void missingServiceIsUnavailableAndRetryable();
  void configServicePreservesLocationFailureAndManualSchedules();
  void stoppingWhileStartIsInFlightCleansServerClient();
  void rejectsCoordinatesWithWrongDbusTypes();
  void followsActiveChangesAndReacquiresAfterServiceRestart();

private:
  QDBusConnection bus_ = QDBusConnection::sessionBus();
  FakeGeoClueManager manager_;
  FakeGeoClueClient client_{bus_};
  FakeTimedate timedate_;
  ValidLocation validLocation_;
  InvalidLocation invalidLocation_;
};

void GeoClueClientTest::initTestCase() {
  QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
  qDBusRegisterMetaType<GeoTimestamp>();
  QVERIFY(bus_.registerObject(timePath, &timedate_, QDBusConnection::ExportAllSlots |
                                                   QDBusConnection::ExportAllProperties));
  QVERIFY(bus_.registerService(timeService));
  QVERIFY(bus_.registerObject(managerPath, &manager_,
                              QDBusConnection::ExportAllSlots));
  QVERIFY(bus_.registerObject(clientPath, &client_,
                              QDBusConnection::ExportAllSlots |
                                  QDBusConnection::ExportAllSignals |
                                  QDBusConnection::ExportAllProperties));
  QVERIFY(bus_.registerObject(validLocationPath, &validLocation_,
                              QDBusConnection::ExportAllProperties));
  QVERIFY(bus_.registerObject(invalidLocationPath, &invalidLocation_,
                              QDBusConnection::ExportAllProperties));
}

void GeoClueClientTest::init() {
  validLocation_.seconds = QDateTime::currentSecsSinceEpoch();
  validLocation_.accuracy = 1500;
  timedate_.zone = QStringLiteral("Etc/UTC");
  timedate_.writes = 0;
  timedate_.interactive = false;
  timedate_.delay = false;
  timedate_.deny = false;
  manager_.getClientCalls = 0;
  manager_.deleteClientCalls = 0;
  manager_.failingGetClientCalls = 0;
  client_.startCalls = 0;
  client_.stopCalls = 0;
  client_.startReplyDelayMs = 0;
  client_.permissionDenied = false;
  client_.setDesktopId(QString());
  client_.setRequestedAccuracyLevel(0);
  QVERIFY(bus_.registerService(service));
}

void GeoClueClientTest::cleanup() {
  if (bus_.interface()->isServiceRegistered(service).value()) {
    QVERIFY(bus_.unregisterService(service));
  }
  QCoreApplication::processEvents();
}

void GeoClueClientTest::retriesToBoundAndLatchesUntilRetried() {
  manager_.failingGetClientCalls = 10;
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());
  QSignalSpy changed(&geoclue, &HyprShelld::GeoClueClient::changed);

  geoclue.start();
  QTRY_COMPARE_WITH_TIMEOUT(manager_.getClientCalls, 3, 1000);
  QVERIFY(!geoclue.active());
  QVERIFY(!geoclue.available());
  QTRY_COMPARE(geoclue.status(), QStringLiteral("failed"));
  QVERIFY(changed.count() >= 2);

  QTest::qWait(100);
  QCOMPARE(manager_.getClientCalls, 3);
  geoclue.start();
  QTest::qWait(50);
  QCOMPARE(manager_.getClientCalls, 3);

  manager_.failingGetClientCalls = 0;
  geoclue.retry();
  QTRY_COMPARE_WITH_TIMEOUT(client_.startCalls, 1, 1000);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);
}

void GeoClueClientTest::permissionDenialRequiresDeliberateRetryWithSameOwner() {
  const auto owner = bus_.interface()->serviceOwner(service).value();
  client_.permissionDenied = true;
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());
  geoclue.start();
  QTRY_COMPARE(geoclue.status(), QStringLiteral("permission-denied"));
  QCOMPARE(client_.startCalls, 1);
  QTest::qWait(100);
  QCOMPARE(client_.startCalls, 1);

  client_.permissionDenied = false;
  geoclue.start();
  QTest::qWait(50);
  QCOMPARE(client_.startCalls, 1);
  geoclue.retry();
  geoclue.retry();
  QTRY_COMPARE(client_.startCalls, 2);
  QTRY_VERIFY(geoclue.active());
  QCOMPARE(geoclue.status(), QStringLiteral("locating"));
  client_.publishLocation(validLocationPath);
  QTRY_VERIFY(geoclue.available());
  QCOMPARE(geoclue.status(), QStringLiteral("ready"));
  QCOMPARE(bus_.interface()->serviceOwner(service).value(), owner);
  geoclue.retry();
  QTest::qWait(50);
  QCOMPARE(client_.startCalls, 2);
  geoclue.stop();
  geoclue.retry();
  QTest::qWait(50);
  QCOMPARE(geoclue.status(), QStringLiteral("idle"));
  QCOMPARE(client_.startCalls, 2);
}

void GeoClueClientTest::missingServiceIsUnavailableAndRetryable() {
  QVERIFY(bus_.unregisterService(service));
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions(1));
  geoclue.start();
  QTRY_COMPARE(geoclue.status(), QStringLiteral("unavailable"));
  geoclue.retry();
  QCOMPARE(geoclue.status(), QStringLiteral("locating"));
  QTRY_COMPARE(geoclue.status(), QStringLiteral("unavailable"));
  QCOMPARE(manager_.getClientCalls, 0);
}

void GeoClueClientTest::configServicePreservesLocationFailureAndManualSchedules() {
  QTemporaryDir directory;
  QVERIFY(directory.isValid());
  HyprShelld::ConfigStore store({directory.filePath("settings.json"),
                                directory.filePath("last-good.json")});
  auto loaded = store.load();
  QVERIFY(loaded.success);
  loaded.state.appearanceMode = QStringLiteral("automatic");
  loaded.state.appearanceAutomation.source = QStringLiteral("schedule");
  loaded.state.appearanceAutomation.schedule.mode = QStringLiteral("location");
  loaded.state.appearanceAutomation.schedule.locationSource =
      QStringLiteral("geoclue");
  loaded.state.nightLight.schedule = loaded.state.appearanceAutomation.schedule;
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());
  HyprShelld::ConfigService config(store, loaded, bus_);
  client_.permissionDenied = true;
  config.attachAppearanceRuntime(&geoclue, nullptr);
  QCOMPARE(config.appearanceAutomationStatus(), QStringLiteral("location-locating"));
  QTRY_COMPARE(config.appearanceAutomationStatus(),
               QStringLiteral("location-permission-denied"));
  QCOMPARE(config.nightLightStatus(), QStringLiteral("location-permission-denied"));
  QCOMPARE(config.nightLightRuntimeState(), QStringLiteral("disabled"));
  QCOMPARE(config.scheduledAppearanceMode(), QStringLiteral("unavailable"));
  QCOMPARE(config.RetryLocation(), loaded.state.revision);
  QTRY_COMPARE(client_.startCalls, 2);
  QTRY_COMPARE(config.appearanceAutomationStatus(),
               QStringLiteral("location-permission-denied"));
  QTest::qWait(100);
  QCOMPARE(client_.startCalls, 2);

  // Turning only the filter on/off preserves the still-needed dry schedule;
  // routine reconciliation must neither hide the failure nor request again.
  config.SetNightLightSettings(true, true, QStringLiteral("location"), 1080,
                              360, QStringLiteral("geoclue"), false, 0, 0,
                              4000, 6500, true);
  config.SetNightLightSettings(false, true, QStringLiteral("location"), 1080,
                              360, QStringLiteral("geoclue"), false, 0, 0,
                              4000, 6500, true);
  QTest::qWait(50);
  QCOMPARE(client_.startCalls, 2);
  QCOMPARE(config.nightLightStatus(), QStringLiteral("location-permission-denied"));
  client_.permissionDenied = false;
  const auto revision = config.revision();
  QCOMPARE(config.RetryLocation(), revision);
  QCOMPARE(config.RetryLocation(), revision);
  QTRY_VERIFY(geoclue.active());
  QCOMPARE(client_.startCalls, 3);
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(config.appearanceAutomationStatus(), QStringLiteral("ready"));
  QCOMPARE(config.nightLightStatus(), QStringLiteral("disabled"));
  QCOMPARE(config.revision(), revision);
  QVERIFY(!config.appearanceHasLocation());
  QVERIFY(!config.nightLightHasLocation());
  QCOMPARE(config.appearanceLatitude(), 0.0);

  config.SetAppearanceAutomation(QStringLiteral("schedule"),
                                 QStringLiteral("time"), 1080, 360,
                                 QStringLiteral("manual"), false, 0, 0);
  config.SetNightLightSettings(false, true, QStringLiteral("time"), 1200,
                              360, QStringLiteral("manual"), false, 0, 0,
                              4000, 6500, true);
  QCOMPARE(config.appearanceAutomationStatus(), QStringLiteral("ready"));
  QCOMPARE(geoclue.status(), QStringLiteral("idle"));
  const auto manualRevision = config.revision();
  QCOMPARE(config.RetryLocation(), manualRevision);
  QTest::qWait(50);
  QCOMPARE(client_.startCalls, 3);
  QCOMPARE(config.appearanceScheduleMode(), QStringLiteral("time"));
  QCOMPARE(config.nightLightScheduleMode(), QStringLiteral("time"));
  config.SetAppearanceAutomation(QStringLiteral("schedule"),
                                 QStringLiteral("location"), 1080, 360,
                                 QStringLiteral("manual"), true, 40.7128, -74.0060);
  QCOMPARE(config.appearanceAutomationStatus(), QStringLiteral("ready"));
  QVERIFY(config.appearanceHasLocation());
  QCOMPARE(config.appearanceLatitude(), 40.7128);
  QCOMPARE(config.appearanceLongitude(), -74.0060);
  QCOMPARE(geoclue.status(), QStringLiteral("idle"));
  QTest::qWait(50);
  QCOMPARE(client_.startCalls, 3);
}

void GeoClueClientTest::automaticZoneRequiresFreshConsentedLocation() {
  QTemporaryDir directory;
  HyprShelld::ConfigStore store({directory.filePath("settings.json"),
                                directory.filePath("recovery.json")});
  const auto loaded = store.load();
  QVERIFY(loaded.success);
  const auto clientBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                       QStringLiteral("zone-client"));
  QVERIFY(clientBus.isConnected());
  HyprShelld::GeoClueClient location(clientBus, fastOptions());
  HyprShelld::AutomaticTimeZone zone(location, clientBus);
  HyprShelld::ConfigService config(store, loaded, bus_);
  config.attachAppearanceRuntime(&location, nullptr, &zone);
  const auto status = [&] { return config.GetTimeZoneStatus().value("status").toString(); };
  QCOMPARE(status(), "off");
  QCOMPARE(manager_.getClientCalls, 0);
  const auto enabled = config.SetAutomaticTimeZone(true);
  QCOMPARE(enabled, loaded.state.revision + 1);
  QVERIFY(store.load().state.automaticTimeZone);
  QTRY_VERIFY(location.active());
  validLocation_.seconds -= 3600;
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(status(), "stale");
  QVERIFY(location.available());
  QVERIFY(!config.GetTimeZoneStatus().contains("latitude"));
  validLocation_.seconds = QDateTime::currentSecsSinceEpoch() + 120;
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(location.timestampMs(), validLocation_.seconds * 1000);
  QCOMPARE(status(), "stale");
  validLocation_.seconds = QDateTime::currentSecsSinceEpoch();
  validLocation_.accuracy = 25000;
  // The provider can update the measurement at the same path without sending
  // LocationUpdated. A deliberate retry must reread it without restarting.
  QCOMPARE(config.RetryAutomaticTimeZone(), enabled);
  QTRY_COMPARE(status(), "inaccurate");
  QCOMPARE(timedate_.writes, 0);
  timedate_.delay = true;
  validLocation_.accuracy = 500;
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(status(), "applying");
  QCOMPARE(config.SetAutomaticTimeZone(false), enabled);
  QVERIFY(config.GetTimeZoneStatus().value("enabled").toBool());
  QTRY_COMPARE(status(), "current");
  QCOMPARE(timedate_.writes, 1);
  QCOMPARE(timedate_.zone, "America/New_York");
  QVERIFY(!timedate_.interactive);
  QCOMPARE(config.GetTimeZoneStatus().value("latitude").toDouble(), 40.7);
  QCOMPARE(config.GetTimeZoneStatus().value("longitude").toDouble(), -74.0);
  QCOMPARE(config.revision(), enabled);
  config.SetNightLightSettings(false, true, QStringLiteral("location"), 1080,
                               360, QStringLiteral("geoclue"), false, 0, 0,
                               4000, 6500, true);
  config.SetAutomaticTimeZone(false);
  QCOMPARE(status(), "off");
  QVERIFY(!config.GetTimeZoneStatus().contains("latitude"));
  QVERIFY(!store.load().state.automaticTimeZone);
  QVERIFY(location.active());
  QCOMPARE(client_.stopCalls, 0);
  QCOMPARE(client_.startCalls, 1);
}

void GeoClueClientTest::expiredMeasurementRefreshesWithoutRestartingLocation() {
  const auto clientBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                       QStringLiteral("zone-expiry"));
  HyprShelld::GeoClueClient location(clientBus, fastOptions());
  HyprShelld::AutomaticTimeZone zone(location, clientBus);
  timedate_.zone = QStringLiteral("America/New_York");
  zone.setEnabled(true);
  location.start();
  QTRY_VERIFY(location.active());
  validLocation_.seconds = QDateTime::currentSecsSinceEpoch() - 898;
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(zone.snapshot().value("status").toString(), "current");
  // Change the object without emitting a signal. The old measurement must
  // expire, and the timer must fetch the new timestamp without a restart.
  validLocation_.seconds = QDateTime::currentSecsSinceEpoch();
  QTRY_COMPARE_WITH_TIMEOUT(location.timestampMs(), validLocation_.seconds * 1000, 4000);
  QTRY_COMPARE(zone.snapshot().value("status").toString(), "current");
  QCOMPARE(client_.startCalls, 1);
  QCOMPARE(client_.stopCalls, 0);
  QCOMPARE(timedate_.writes, 0);
}

void GeoClueClientTest::automaticZoneNeverPromptsOrOverridesExternalChanges() {
  const auto clientBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                       QStringLiteral("zone-denied"));
  HyprShelld::GeoClueClient location(clientBus, fastOptions());
  HyprShelld::AutomaticTimeZone zone(location, clientBus);
  const auto status = [&] { return zone.snapshot().value("status").toString(); };
  timedate_.deny = true;
  client_.permissionDenied = true;
  zone.setEnabled(true);
  location.start();
  QTRY_COMPARE(status(), "denied");
  QCOMPARE(timedate_.writes, 0);
  client_.permissionDenied = false;
  zone.retry();
  QTRY_VERIFY(location.active());
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(status(), "confirmation-required");
  QCOMPARE(zone.snapshot().value("zone").toString(), "America/New_York");
  QCOMPARE(timedate_.writes, 1);
  QVERIFY(!timedate_.interactive);
  auto external = [&](const QString &value) {
    timedate_.zone = value;
    auto signal = QDBusMessage::createSignal(timePath, propertiesInterface, "PropertiesChanged");
    signal.setArguments({timeService, QVariantMap{{"Timezone", value}}, QStringList{}});
    QVERIFY(bus_.send(signal));
  };
  external(QStringLiteral("America/New_York"));
  QTRY_COMPARE(status(), "current");
  external(QStringLiteral("Europe/London"));
  QTRY_COMPARE(status(), "confirmation-required");
  ++validLocation_.seconds;
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(location.timestampMs(), validLocation_.seconds * 1000);
  QCOMPARE(timedate_.writes, 1);
  client_.publishLocation(QStringLiteral("/"));
  QTRY_COMPARE(status(), "locating");
  QVERIFY(!zone.snapshot().value("hasLocation").toBool());
  client_.publishLocation(validLocationPath);
  QTRY_COMPARE(status(), "confirmation-required");
  QCOMPARE(timedate_.writes, 1);
  client_.publishActive(false);
  QTRY_COMPARE(status(), "unavailable");
  QVERIFY(!zone.snapshot().contains("longitude"));
  QVERIFY(zone.snapshot().value("zone").toString().isEmpty());
  QCOMPARE(timedate_.writes, 1);
}

void GeoClueClientTest::configuresCityAccuracyBeforeStarting() {
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());

  geoclue.start();
  QTRY_COMPARE_WITH_TIMEOUT(client_.startCalls, 1, 1000);
  QCOMPARE(client_.desktopId(), settingsDesktopId);
  QCOMPARE(client_.requestedAccuracyLevel(), cityAccuracyLevel);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);
}

void GeoClueClientTest::stoppingWhileStartIsInFlightCleansServerClient() {
  client_.startReplyDelayMs = 150;
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());

  geoclue.start();
  QTRY_COMPARE_WITH_TIMEOUT(client_.startCalls, 1, 1000);
  QVERIFY(client_.active());
  geoclue.stop();

  QTRY_COMPARE_WITH_TIMEOUT(client_.stopCalls, 1, 1000);
  QTRY_COMPARE_WITH_TIMEOUT(manager_.deleteClientCalls, 1, 1000);
  QVERIFY(!client_.active());
  QVERIFY(!geoclue.active());
  QVERIFY(!geoclue.available());
  QCOMPARE(geoclue.status(), QStringLiteral("idle"));

  QTest::qWait(200);
  QCOMPARE(manager_.getClientCalls, 1);
  QCOMPARE(geoclue.status(), QStringLiteral("idle"));
}

void GeoClueClientTest::rejectsCoordinatesWithWrongDbusTypes() {
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions(1));
  geoclue.start();
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);

  client_.publishLocation(invalidLocationPath);
  QTRY_COMPARE_WITH_TIMEOUT(manager_.deleteClientCalls, 1, 1000);
  QTRY_COMPARE_WITH_TIMEOUT(client_.stopCalls, 1, 1000);
  QVERIFY(!geoclue.active());
  QVERIFY(!geoclue.available());
  QCOMPARE(geoclue.status(), QStringLiteral("failed"));

  QTest::qWait(100);
  QCOMPARE(manager_.getClientCalls, 1);
}

void GeoClueClientTest::followsActiveChangesAndReacquiresAfterServiceRestart() {
  HyprShelld::GeoClueClient geoclue(bus_, fastOptions());
  geoclue.start();
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);
  client_.publishLocation(validLocationPath);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.available(), 1000);
  QCOMPARE(geoclue.latitude(), 40.7128);
  QCOMPARE(geoclue.longitude(), -74.0060);

  client_.publishActive(false, true);
  QTRY_COMPARE(geoclue.status(), QStringLiteral("unavailable"));
  QTest::qWait(100);
  QCOMPARE(client_.startCalls, 1);
  geoclue.retry();
  QTRY_VERIFY_WITH_TIMEOUT(client_.startCalls >= 2, 1000);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);
  QVERIFY(!geoclue.available());
  client_.publishLocation(validLocationPath);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.available(), 1000);

  const auto startsBeforeRestart = client_.startCalls;
  QVERIFY(bus_.unregisterService(service));
  QTRY_VERIFY_WITH_TIMEOUT(!geoclue.active(), 1000);
  QVERIFY(!geoclue.available());
  QCOMPARE(geoclue.status(), QStringLiteral("unavailable"));

  QVERIFY(bus_.registerService(service));
  QTRY_VERIFY_WITH_TIMEOUT(client_.startCalls > startsBeforeRestart, 1000);
  QTRY_VERIFY_WITH_TIMEOUT(geoclue.active(), 1000);
}

QTEST_GUILESS_MAIN(GeoClueClientTest)

#include "geoclue_client_test.moc"
