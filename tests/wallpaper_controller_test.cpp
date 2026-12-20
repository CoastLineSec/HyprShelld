#include "wallpaper/wallpaper_controller.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDBusVariant>
#include "wallpaper/transition_policy.h"
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUuid>
#include <QtTest>

#include <optional>

using namespace HyprShelld;

namespace {
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString systemdName = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString targetPath =
    managerPath + QStringLiteral("/unit/hyprshelld_2etarget");
const QString paperPath =
    managerPath + QStringLiteral("/unit/hyprshelld_2dhyprpaper_2eservice");

class FakeWallpaperServices final : public QDBusVirtualObject {
  Q_OBJECT
public:
  WallpaperConfig config;
  quint64 revision = 0;
  QVariant effectiveMode;
  QString target = QStringLiteral("inactive");
  QString paper = QStringLiteral("inactive");
  uint pid = 0;
  int starts = 0;
  int stops = 0;
  QStringList controlledUnits;
  int targetReads = 0;
  bool echoTarget = false;
  bool holdTarget = false;
  bool stopStalls = false;
  bool transitionRules = true;
  bool holdPresentation = false;
  bool rejectPresentation = false;
  int prepareCount = 0;
  int beginCount = 0;
  int cancelCount = 0;
  QJsonObject presentation;
  std::optional<QDBusMessage> heldTarget;
  QDBusConnection bus = QDBusConnection::sessionBus();

  QString introspect(const QString &) const override { return {}; }
  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &connection) override {
    if (message.member() == "Get" && message.path() == "/org/hyprshelld/Compositor1") {
      connection.send(message.createReply(QVariantList{QVariant::fromValue(QDBusVariant(transitionRules))}));
      return true;
    }
    if (message.path() == wallpaperPresentationPath) {
      if (message.member() == "Prepare") {
        ++prepareCount;
        presentation = QJsonDocument::fromJson(message.arguments().first().toString().toUtf8()).object();
        connection.send(message.createReply(QVariantList{true}));
        if (!holdPresentation) presentationSignal("Ready", !rejectPresentation);
      } else if (message.member() == "Begin") {
        ++beginCount; connection.send(message.createReply(QVariantList{true}));
        presentationSignal("Finished", true);
      } else if (message.member() == "Cancel") {
        ++cancelCount; connection.send(message.createReply());
      } else return false;
      return true;
    }
    if (message.member() == QStringLiteral("GetAll")) {
      QVariantMap values;
      if (message.path() == configPath) {
        values = {
            {QStringLiteral("WallpaperJson"), wallpaperConfigToJson(config)},
            {QStringLiteral("Revision"),
             QVariant::fromValue<qulonglong>(revision)}};
        if (effectiveMode.isValid())
          values.insert(QStringLiteral("EffectiveAppearanceMode"),
                        effectiveMode);
      } else if (message.path() == targetPath) {
        ++targetReads;
        if (holdTarget) {
          message.setDelayedReply(true);
          heldTarget = message;
          return true;
        }
        values = {{QStringLiteral("ActiveState"), target}};
      } else if (message.path() == paperPath) {
        if (echoTarget && targetReads < 20) publishTarget();
        values = message.arguments().value(0).toString() ==
                         QStringLiteral("org.freedesktop.systemd1.Service")
                     ? QVariantMap{{QStringLiteral("MainPID"), pid}}
                     : QVariantMap{{QStringLiteral("ActiveState"), paper}};
      } else
        return false;
      connection.send(message.createReply(QVariantList{values}));
      return true;
    }
    if (message.path() == managerPath &&
        (message.member() == QStringLiteral("StartUnit") ||
         message.member() == QStringLiteral("StopUnit"))) {
      controlledUnits.append(message.arguments().value(0).toString());
      if (message.member() == QStringLiteral("StartUnit")) {
        ++starts;
        paper = QStringLiteral("activating");
      } else {
        ++stops;
        if (!stopStalls) {
          paper = QStringLiteral("inactive");
          pid = 0;
        }
      }
      connection.send(message.createReply(QVariantList{QVariant::fromValue(
          QDBusObjectPath(managerPath + QStringLiteral("/job/1")))}));
      return true;
    }
    return false;
  }
  void presentationSignal(const QString &signalName, bool success, const QString &token = {}) {
    auto signal = QDBusMessage::createSignal(wallpaperPresentationPath, wallpaperPresentationService, signalName);
    signal.setArguments({token.isEmpty() ? presentation.value("token").toString() : token,
        success, success ? QString{} : QStringLiteral("Synthetic presentation rejected")});
    bus.send(signal);
  }
  void publishTarget() {
    auto signal = QDBusMessage::createSignal(
        targetPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal.setArguments({QStringLiteral("org.freedesktop.systemd1.Unit"),
                         QVariantMap{{QStringLiteral("ActiveState"), target}},
                         QStringList{QStringLiteral("After")}});
    bus.send(signal);
  }
  void publishConfig() {
    auto signal = QDBusMessage::createSignal(
        configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal.setArguments(
        {configName,
         QVariantMap{
             {QStringLiteral("WallpaperJson"), wallpaperConfigToJson(config)},
             {QStringLiteral("Revision"),
              QVariant::fromValue<qulonglong>(++revision)}},
         QStringList{}});
    bus.send(signal);
  }
  void releaseTarget(const QString &observed) {
    holdTarget = false;
    if (!heldTarget)
      return;
    bus.send(heldTarget->createReply(
        QVariantList{QVariantMap{{QStringLiteral("ActiveState"), observed}}}));
    heldTarget.reset();
  }
  void publishMode(const QVariant &mode) {
    effectiveMode = mode;
    auto signal = QDBusMessage::createSignal(
        configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal.setArguments(
        {configName,
         mode.isValid()
             ? QVariantMap{{QStringLiteral("EffectiveAppearanceMode"), mode}}
             : QVariantMap{},
         mode.isValid()
             ? QStringList{}
             : QStringList{QStringLiteral("EffectiveAppearanceMode")}});
    bus.send(signal);
  }
};

QString status(const WallpaperController &controller) {
  return QJsonDocument::fromJson(controller.snapshotJson().toUtf8())
      .object()
      .value(QStringLiteral("status"))
      .toString();
}
} // namespace

class WallpaperControllerTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() {
    QVERIFY(bus_.isConnected());
    const auto names = bus_.interface()->activatableServiceNames();
    QVERIFY(names.isValid());
    QCOMPARE(names.value(),
             QStringList{QStringLiteral("org.freedesktop.DBus")});
    originalRuntime_ = qgetenv("XDG_RUNTIME_DIR");
    originalInstance_ = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
    QVERIFY(directory_.isValid());
    qputenv("XDG_RUNTIME_DIR", directory_.path().toUtf8());
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "wallpaper_controller_test");
    QVERIFY(QDir().mkpath(
        directory_.filePath(QStringLiteral("hypr/wallpaper_controller_test"))));
  }
  void init() {
    clientConnectionName_ = QStringLiteral("wallpaper-controller-test-") +
                            QUuid::createUuid().toString(QUuid::WithoutBraces);
    clientBus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                               clientConnectionName_);
    QVERIFY(clientBus_->isConnected());
    QVERIFY(clientBus_->baseService() != bus_.baseService());
    fake_ = std::make_unique<FakeWallpaperServices>();
    QVERIFY(bus_.registerService(configName));
    QVERIFY(bus_.registerService(systemdName));
    QVERIFY(bus_.registerVirtualObject(configPath, fake_.get()));
    QVERIFY(bus_.registerVirtualObject(managerPath, fake_.get(),
                                       QDBusConnection::SubPath));
  }
  void cleanup() {
    controller_.reset();
    clientBus_.reset();
    QDBusConnection::disconnectFromBus(clientConnectionName_);
    bus_.unregisterObject(configPath);
    bus_.unregisterObject(managerPath, QDBusConnection::UnregisterTree);
    bus_.unregisterService(configName);
    bus_.unregisterService(systemdName);
    bus_.unregisterObject(wallpaperPresentationPath);
    bus_.unregisterObject("/org/hyprshelld/Compositor1");
    bus_.unregisterService(wallpaperPresentationService);
    bus_.unregisterService("org.hyprshelld.Compositor1");
    fake_.reset();
    QFile::remove(socketPath());
  }
  void cleanupTestCase() {
    if (originalRuntime_.isNull())
      qunsetenv("XDG_RUNTIME_DIR");
    else
      qputenv("XDG_RUNTIME_DIR", originalRuntime_);
    if (originalInstance_.isNull())
      qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    else
      qputenv("HYPRLAND_INSTANCE_SIGNATURE", originalInstance_);
  }
  void offNeverStartsACompanion() {
    fake_->target = QStringLiteral("active");
    start();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("off"),
                              3000);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
  }
  void unchangedTargetNotificationsDoNotRetriggerUnitLookup() {
    fake_->echoTarget = true;
    enable();
    start();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("shell-stopped"), 3000);
    QTest::qWait(100);
    QCOMPARE(fake_->targetReads, 1);
    fake_->target = QStringLiteral("active");
    fake_->publishTarget();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->starts, 1, 3000);
    QTest::qWait(100);
    QCOMPARE(fake_->targetReads, 3);
    QCOMPARE(fake_->starts, 1);
  }
  void savedWhileTargetStoppedDoesNotActivate() {
    enable();
    start();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_),
                              QStringLiteral("shell-stopped"), 3000);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
  }
  void existingSocketBlocksStartupWithoutRemovingIt() {
    enable();
    fake_->target = QStringLiteral("active");
    QFile sentinel(socketPath());
    QVERIFY(sentinel.open(QIODevice::WriteOnly));
    QCOMPARE(sentinel.write("foreign-owner"), 13);
    sentinel.close();
    start();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_),
                              QStringLiteral("external-owner"), 3000);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
    QVERIFY(sentinel.open(QIODevice::ReadOnly));
    QCOMPARE(sentinel.readAll(), QByteArrayLiteral("foreign-owner"));
  }
  void disablingStopsOnlyTheOwnedUnit() {
    fake_->target = QStringLiteral("active");
    fake_->paper = QStringLiteral("active");
    fake_->pid = 12345;
    start();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->stops, 1, 3000);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->controlledUnits,
             QStringList{QStringLiteral("hyprshelld-hyprpaper.service")});
  }
  void latestDisabledPlanWinsOverDelayedTargetReply() {
    enable();
    fake_->target = QStringLiteral("active");
    fake_->holdTarget = true;
    start();
    QTRY_VERIFY_WITH_TIMEOUT(fake_->heldTarget.has_value(), 3000);
    fake_->config.enabled = false;
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value(QStringLiteral("revision"))
            .toString(),
        QStringLiteral("1"), 3000);
    fake_->releaseTarget(QStringLiteral("active"));
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("off"),
                              3000);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
  }
  void configOwnerLossPreventsDelayedStartup() {
    enable();
    fake_->target = QStringLiteral("active");
    fake_->holdTarget = true;
    start();
    QTRY_VERIFY_WITH_TIMEOUT(fake_->heldTarget.has_value(), 3000);
    bus_.unregisterService(configName);
    QTRY_VERIFY_WITH_TIMEOUT(
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value(QStringLiteral("message"))
            .toString()
            .contains(QStringLiteral("existing wallpaper is retained")),
        3000);
    fake_->releaseTarget(QStringLiteral("active"));
    QTest::qWait(50);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
  }
  void startingDeadlineIsTerminalWithoutRepeatedStarts() {
    enable();
    fake_->target = QStringLiteral("active");
    start();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->starts, 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("failed"),
                              7000);
    QTest::qWait(100);
    QCOMPARE(fake_->starts, 1);
  }
  void stoppingDeadlineIsTerminalWithoutRepeatedStops() {
    QVERIFY(makeHelpers());
    fake_->target = QStringLiteral("active");
    fake_->paper = QStringLiteral("active");
    fake_->pid = 12345;
    fake_->stopStalls = true;
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->stops, 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("failed"),
                              7000);
    QTest::qWait(100);
    QCOMPARE(fake_->stops, 1);
    QCOMPARE(fake_->starts, 0);
    fake_->stopStalls = false;
    controller_->Retry();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->stops, 2, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("off"),
                              3000);
  }
  void appliesDefaultsAndOverridesWithoutDiscoveryReconnectLoop() {
    QVERIFY(makeHelpers());
    enableOwned();
    fake_->config.defaultAssignment.path =
        QStringLiteral("/synthetic/雪, blue.png");
    fake_->config.outputs.insert(
        QStringLiteral("DP-2"),
        {QStringLiteral("/synthetic/other.jpg"), QStringLiteral("tile")});
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    QCOMPARE(applied[0].toObject().value(QStringLiteral("path")).toString(),
             fake_->config.defaultAssignment.path);
    QCOMPARE(applied[1].toObject().value(QStringLiteral("monitor")).toString(),
             QStringLiteral("DP-2"));
    QCOMPARE(applied[1].toObject().value(QStringLiteral("fit")).toString(),
             QStringLiteral("tile"));
    const auto requests = readArray(QStringLiteral("requests.json"));
    QVERIFY(requests.size() <= 4);
    QTest::qWait(200);
    QCOMPARE(readArray(QStringLiteral("requests.json")).size(),
             requests.size());
    controller_->RefreshDisplays();
    QTest::qWait(200);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
  }
  void folderOnlySaveDoesNotReapplyOrControlTheRenderer_data() {
    QTest::addColumn<bool>("paired");
    QTest::newRow("static-ready") << false;
    QTest::newRow("paired-ready") << true;
  }
  void folderOnlySaveDoesNotReapplyOrControlTheRenderer() {
    QFETCH(bool, paired);
    QVERIFY(makeHelpers());
    enableOwned();
    if (paired)
      pairDefault();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    const auto requests = readArray(QStringLiteral("requests.json"));
    const auto starts = fake_->starts;
    const auto stops = fake_->stops;
    fake_->config.folders = {QStringLiteral("/offline/wallpapers")};
    fake_->publishConfig();
    QTRY_COMPARE(QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
                     .object().value(QStringLiteral("revision")).toString(),
                 QStringLiteral("1"));
    QTest::qWait(150);
    QCOMPARE(status(*controller_), QStringLiteral("ready"));
    QCOMPARE(readArray(QStringLiteral("applied.json")), applied);
    QCOMPARE(readArray(QStringLiteral("requests.json")), requests);
    QCOMPARE(fake_->starts, starts);
    QCOMPARE(fake_->stops, stops);
  }
  void pairedFolderOnlySaveDoesNotRetryFailedConnection() {
    QVERIFY(makeHelpers());
    auto ipc = readBytes(QStringLiteral("ipc-worker"));
    ipc.replace("active=json.loads",
                "if r['kind']=='status':\n"
                "    print(json.dumps({'success':False,'error':"
                "'Synthetic connection failure'}))\n"
                "    sys.exit(0)\n"
                "active=json.loads");
    QVERIFY(writeData(QStringLiteral("ipc-worker"), ipc, true));
    enableOwned();
    pairDefault();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("failed"),
                              5000);
    // Initial display discovery may invalidate the startup plan once. Let
    // that settle before measuring whether the unrelated save retries it.
    QTest::qWait(300);
    QCOMPARE(status(*controller_), QStringLiteral("failed"));
    const auto requests = readArray(QStringLiteral("requests.json"));
    QVERIFY(!requests.isEmpty());
    const auto starts = fake_->starts;
    const auto stops = fake_->stops;
    fake_->config.folders = {QStringLiteral("/offline/wallpapers")};
    fake_->publishConfig();
    QTRY_COMPARE(QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
                     .object().value(QStringLiteral("revision")).toString(),
                 QStringLiteral("1"));
    QTest::qWait(250);
    QCOMPARE(status(*controller_), QStringLiteral("failed"));
    QCOMPARE(readArray(QStringLiteral("requests.json")), requests);
    QVERIFY(readArray(QStringLiteral("applied.json")).isEmpty());
    QCOMPARE(fake_->starts, starts);
    QCOMPARE(fake_->stops, stops);

    controller_->Retry();
    QTRY_VERIFY_WITH_TIMEOUT(
        readArray(QStringLiteral("requests.json")).size() > requests.size(),
        3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("failed"),
                              3000);
    QVERIFY(readArray(QStringLiteral("applied.json")).isEmpty());
  }
  void rotatedOutputPreviewUsesTransformedDimensions() {
    QVERIFY(makeHelpers());
    enableOwned();
    auto topology = readArray(QStringLiteral("displays.json"));
    auto first = topology[0].toObject();
    first["transform"] = 1;
    topology[0] = first;
    QVERIFY(writeData(QStringLiteral("displays.json"),
                      QJsonDocument(topology).toJson()));
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto displays =
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value("displays")
            .toArray();
    QCOMPARE(displays[0].toObject().value("width").toInt(), 1080);
    QCOMPARE(displays[0].toObject().value("height").toInt(), 1920);
    QCOMPARE(displays[1].toObject().value("width").toInt(), 1920);
  }
  void unavailableOverrideUsesDefaultOnlyWithoutExistingWallpaper() {
    QVERIFY(makeHelpers());
    enableOwned();
    fake_->config.outputs.insert(
        QStringLiteral("DP-1"),
        {QStringLiteral("/synthetic/missing.png"), QStringLiteral("tile")});
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("partial"),
                              5000);
    const auto rows =
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value(QStringLiteral("outputs"))
            .toArray();
    QCOMPARE(rows[0].toObject().value(QStringLiteral("status")).toString(),
             QStringLiteral("fallback"));
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    QCOMPARE(applied[0].toObject().value(QStringLiteral("path")).toString(),
             fake_->config.defaultAssignment.path);
    QCOMPARE(applied[0].toObject().value(QStringLiteral("fit")).toString(),
             QStringLiteral("cover"));
  }
  void badReplacementPreservesPreviouslyReportedImage() {
    QVERIFY(makeHelpers());
    enableOwned();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    fake_->config.outputs.insert(
        QStringLiteral("DP-1"),
        {QStringLiteral("/synthetic/missing.png"), QStringLiteral("cover")});
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("partial"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 3);
    QCOMPARE(
        applied.last().toObject().value(QStringLiteral("monitor")).toString(),
        QStringLiteral("DP-2"));
    const auto rows =
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value(QStringLiteral("outputs"))
            .toArray();
    QCOMPARE(rows[0].toObject().value(QStringLiteral("status")).toString(),
             QStringLiteral("missing-image"));
    QCOMPARE(
        rows[0].toObject().value(QStringLiteral("reportedPath")).toString(),
        fake_->config.defaultAssignment.path);
  }
  void newerSelectionCancelsOldImagePreparation() {
    QVERIFY(makeHelpers());
    enableOwned();
    fake_->config.defaultAssignment.path =
        QStringLiteral("/synthetic/slow.png");
    startWithHelpers();
    QTRY_VERIFY_WITH_TIMEOUT(
        readBytes(QStringLiteral("validating")).contains("slow.png"), 5000);
    fake_->config.defaultAssignment.path =
        QStringLiteral("/synthetic/latest.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    for (const auto &request : applied)
      QCOMPARE(request.toObject().value(QStringLiteral("path")).toString(),
               QStringLiteral("/synthetic/latest.png"));
  }
  void hotplugReappliesRetainedConnectorOverride() {
    QVERIFY(makeHelpers());
    enableOwned();
    fake_->config.outputs.insert(
        QStringLiteral("DP-2"),
        {QStringLiteral("/synthetic/override.png"), QStringLiteral("contain")});
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    auto topology = readArray(QStringLiteral("displays.json"));
    const auto second = topology.takeAt(1);
    QVERIFY(writeData(QStringLiteral("displays.json"),
                      QJsonDocument(topology).toJson()));
    controller_->RefreshDisplays();
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              3, 5000);
    topology.append(second);
    QVERIFY(writeData(QStringLiteral("displays.json"),
                      QJsonDocument(topology).toJson()));
    controller_->RefreshDisplays();
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              5, 5000);
    QCOMPARE(readArray(QStringLiteral("applied.json"))
                 .last()
                 .toObject()
                 .value(QStringLiteral("path"))
                 .toString(),
             QStringLiteral("/synthetic/override.png"));
  }
  void selectedSourceReplacementReappliesWithoutDirectoryScanning() {
    QVERIFY(makeHelpers());
    enableOwned();
    QVERIFY(writeData(QStringLiteral("selected.png"), "first image"));
    fake_->config.defaultAssignment.path =
        directory_.filePath(QStringLiteral("selected.png"));
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QVERIFY(writeData(QStringLiteral("unrelated.txt"), "not an image"));
    QTest::qWait(350);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QVERIFY(writeData(QStringLiteral("selected.png"), "second selected image"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto source = directory_.filePath(QStringLiteral("selected.png"));
    QVERIFY(QFile::rename(source,
                          directory_.filePath(QStringLiteral("former.png"))));
    QVERIFY(writeData(QStringLiteral("selected.png"), "replacement image"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              6, 5000);
    QVERIFY(QFile::remove(source));
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("partial"),
                              5000);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 6);
    QVERIFY(writeData(QStringLiteral("selected.png"), "recreated image"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              8, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    fake_->config.enabled = false;
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->stops, 1, 3000);
    const auto before = readArray(QStringLiteral("applied.json")).size();
    QVERIFY(
        writeData(QStringLiteral("selected.png"), "disabled source change"));
    QTest::qWait(350);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), before);
  }
  void pairedDefaultFollowsSharedModeWithoutWritingOrRestarting() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    fake_->config.outputs.insert(
        QStringLiteral("DP-2"),
        {QStringLiteral("/synthetic/fixed.png"), QStringLiteral("tile")});
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    QCOMPARE(applied[0].toObject().value("path").toString(),
             fake_->config.defaultAssignment.lightPath);
    QCOMPARE(applied[1].toObject().value("path").toString(),
             QStringLiteral("/synthetic/fixed.png"));
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied[2].toObject().value("path").toString(),
             fake_->config.defaultAssignment.darkPath);
    QCOMPARE(applied[2].toObject().value("fit").toString(),
             QStringLiteral("contain"));
    QCOMPARE(applied[3].toObject().value("path").toString(),
             QStringLiteral("/synthetic/fixed.png"));
    QCOMPARE(applied[3].toObject().value("fit").toString(),
             QStringLiteral("tile"));
    QCOMPARE(fake_->revision, 0);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
    fake_->publishMode(QStringLiteral("light"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              6, 5000);
    QCOMPARE(readArray(QStringLiteral("applied.json"))[4]
                 .toObject()
                 .value("path")
                 .toString(),
             fake_->config.defaultAssignment.lightPath);
  }
  void staticAssignmentsIgnoreAppearanceChanges() {
    QVERIFY(makeHelpers());
    enableOwned();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto requests = readArray(QStringLiteral("requests.json")).size();
    fake_->publishMode(QStringLiteral("light"));
    QTest::qWait(400);
    QCOMPARE(readArray(QStringLiteral("requests.json")).size(), requests);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QCOMPARE(status(*controller_), QStringLiteral("ready"));
  }
  void pairedModeUnavailableDoesNotStartRenderer() {
    enable();
    pairDefault();
    fake_->effectiveMode.clear();
    fake_->target = QStringLiteral("active");
    start();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_),
                              QStringLiteral("unavailable"), 3000);
    QTest::qWait(200);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(fake_->stops, 0);
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(fake_->starts, 1, 3000);
  }
  void invalidatedAppearanceRetainsImageAndRecovers() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    fake_->publishMode(QVariant{});
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_),
                              QStringLiteral("unavailable"), 3000);
    QTest::qWait(250);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QCOMPARE(fake_->stops, 0);
    fake_->publishMode(2u);
    QTest::qWait(250);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QCOMPARE(status(*controller_), QStringLiteral("unavailable"));
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    QCOMPARE(readArray(QStringLiteral("applied.json"))[2]
                 .toObject()
                 .value("path")
                 .toString(),
             fake_->config.defaultAssignment.darkPath);
  }
  void modeChangeCancelsPreviousImagePreparation() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    fake_->config.defaultAssignment.lightPath =
        QStringLiteral("/synthetic/slow.png");
    startWithHelpers();
    QTRY_VERIFY_WITH_TIMEOUT(
        readBytes(QStringLiteral("validating")).contains("slow.png"), 5000);
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    for (const auto &request : applied)
      QCOMPARE(request.toObject().value("path").toString(),
               fake_->config.defaultAssignment.darkPath);
  }
  void missingPairedImageRetainsLastReportedImage() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    fake_->config.defaultAssignment.darkPath =
        QStringLiteral("/synthetic/missing.png");
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("partial"),
                              5000);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    const auto rows =
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value("outputs")
            .toArray();
    for (const auto &value : rows) {
      const auto row = value.toObject();
      QCOMPARE(row.value("status").toString(), QStringLiteral("missing-image"));
      QCOMPARE(row.value("path").toString(),
               fake_->config.defaultAssignment.darkPath);
      QCOMPARE(row.value("reportedPath").toString(),
               fake_->config.defaultAssignment.lightPath);
    }
    fake_->publishMode(QStringLiteral("light"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
  }
  void unavailableOverrideUsesAppearanceMatchedDefault() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    fake_->effectiveMode = QStringLiteral("dark");
    auto override = fake_->config.defaultAssignment;
    override.darkPath = QStringLiteral("/synthetic/missing.png");
    fake_->config.outputs.insert(QStringLiteral("DP-1"), override);
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("partial"),
                              5000);
    const auto applied = readArray(QStringLiteral("applied.json"));
    QCOMPARE(applied.size(), 2);
    QCOMPARE(applied[0].toObject().value("path").toString(),
             fake_->config.defaultAssignment.darkPath);
    const auto rows =
        QJsonDocument::fromJson(controller_->snapshotJson().toUtf8())
            .object()
            .value("outputs")
            .toArray();
    QCOMPARE(rows[0].toObject().value("status").toString(),
             QStringLiteral("fallback"));
  }
  void pairedSourceWatchesTrackOnlyCurrentAppearance() {
    QVERIFY(makeHelpers());
    enableOwned();
    pairDefault();
    QVERIFY(writeData(QStringLiteral("light-source.png"), "light1"));
    QVERIFY(writeData(QStringLiteral("dark-source.png"), "dark1"));
    fake_->config.defaultAssignment.lightPath =
        directory_.filePath(QStringLiteral("light-source.png"));
    fake_->config.defaultAssignment.darkPath =
        directory_.filePath(QStringLiteral("dark-source.png"));
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    QVERIFY(writeData(QStringLiteral("dark-source.png"), "dark2"));
    QTest::qWait(350);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 2);
    QVERIFY(writeData(QStringLiteral("light-source.png"), "light2"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    fake_->publishMode(QStringLiteral("dark"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              6, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"),
                              5000);
    QVERIFY(writeData(QStringLiteral("light-source.png"), "light3"));
    QTest::qWait(350);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 6);
    QVERIFY(writeData(QStringLiteral("dark-source.png"), "dark3"));
    QTRY_COMPARE_WITH_TIMEOUT(readArray(QStringLiteral("applied.json")).size(),
                              8, 5000);
  }
  void pairTransitionsRespectDisabledAndStoppedStates() {
    QVERIFY(makeHelpers());
    enable();
    pairDefault();
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_),
                              QStringLiteral("shell-stopped"), 3000);
    fake_->publishMode(QStringLiteral("dark"));
    QTest::qWait(250);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 0);
    fake_->config.enabled = false;
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("off"),
                              3000);
    fake_->publishMode(QStringLiteral("light"));
    QTest::qWait(250);
    QCOMPARE(fake_->starts, 0);
    QCOMPARE(readArray(QStringLiteral("applied.json")).size(), 0);
  }

  void rotationManualStepsUseRevisionAndRetainStaticOverrides() {
    QVERIFY(makeHelpers()); enableOwned();
    QTemporaryDir album;
    QVERIFY(makeRotationAlbum(album.path()));
    rotateDefault(album.path());
    fake_->config.outputs.insert("DP-2", {QStringLiteral("/synthetic/fixed.png"), QStringLiteral("tile")});
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    QCOMPARE(readArray("applied.json").size(), 2);
    QCOMPARE(rotationRow().value("path").toString(), album.filePath("a.png"));
    QVERIFY(!controller_->StepRotation({}, 1, "999"));
    QVERIFY(!controller_->StepRotation({}, 0, "0"));
    QVERIFY(!controller_->StepRotation("DP-2", 1, "0"));
    QVERIFY(controller_->StepRotation({}, 1, "0"));
    QVERIFY(!controller_->StepRotation({}, 1, "0"));
    QTRY_COMPARE_WITH_TIMEOUT(rotationRow().value("path").toString(), album.filePath("b.png"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    QCOMPARE(readArray("applied.json").size(), 3);
    QCOMPARE(readArray("applied.json").last().toObject().value("monitor").toString(), QStringLiteral("DP-1"));
    QVERIFY(controller_->StepRotation({}, -1, "0"));
    QTRY_COMPARE_WITH_TIMEOUT(rotationRow().value("path").toString(), album.filePath("a.png"), 5000);
    QCOMPARE(readArray("applied.json").size(), 4);
    QCOMPARE(fake_->revision, 0); QCOMPARE(fake_->starts, 0); QCOMPARE(fake_->stops, 0);
  }
  void rotationPauseScheduleResumeAndStoppedGuards() {
    QVERIFY(makeHelpers()); enableOwned();
    QTemporaryDir album;
    QVERIFY(makeRotationAlbum(album.path())); rotateDefault(album.path());
    auto now = QDateTime(QDate(2026, 9, 9), QTime(8, 0), QTimeZone::utc());
    startWithHelpers([&] { return now; });
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    const auto requests = readArray("requests.json").size();
    fake_->config.defaultAssignment.rotation.paused = true;
    fake_->config.defaultAssignment.rotation.intervalMinutes = 10;
    fake_->publishConfig();
    QTRY_VERIFY(rotationRow().value("paused").toBool());
    QTest::qWait(100);
    QCOMPARE(readArray("requests.json").size(), requests);
    QVERIFY(!controller_->StepRotation({}, 1, "0"));
    QVERIFY(controller_->StepRotation({}, 1, "1"));
    QTRY_COMPARE_WITH_TIMEOUT(rotationRow().value("path").toString(), album.filePath("b.png"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    auto *rotation = controller_->findChild<WallpaperRotationController *>();
    QVERIFY(rotation);
    now = now.addSecs(7200); rotation->checkSchedule();
    QTest::qWait(100); QCOMPARE(readArray("applied.json").size(), 4);
    fake_->config.defaultAssignment.rotation.paused = false;
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(rotationRow().value("path").toString(), album.filePath("a.png"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    QCOMPARE(readArray("applied.json").size(), 6);
    rotation->checkSchedule(); QTest::qWait(100);
    QCOMPARE(readArray("applied.json").size(), 6);
    fake_->config.enabled = false; fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("off"), 5000);
    QVERIFY(!controller_->StepRotation({}, 1, QString::number(fake_->revision)));
    now = now.addDays(1); rotation->checkSchedule(); QTest::qWait(100);
    QCOMPARE(readArray("applied.json").size(), 6);
  }
  void rotationFolderChangeCancelsStaleEnumeration() {
    QVERIFY(makeHelpers()); enableOwned();
    QTemporaryDir slow(QDir::tempPath() + "/hsd-rotation-slow-XXXXXX"), current;
    QVERIFY(makeRotationAlbum(slow.path())); QVERIFY(makeRotationAlbum(current.path()));
    rotateDefault(slow.path()); startWithHelpers();
    QTRY_VERIFY_WITH_TIMEOUT(readBytes("validating").contains(slow.path().toUtf8()), 5000);
    fake_->config.defaultAssignment.rotation.folder = current.path();
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    const auto applied = readArray("applied.json");
    QCOMPARE(applied.size(), 2);
    for (const auto &value : applied)
      QCOMPARE(value.toObject().value("path").toString(), current.filePath("a.png"));
    QCOMPARE(rotationRow().value("path").toString(), current.filePath("a.png"));
  }
  void rotationStartupKeepsAuthenticatedReportedAlbumSelection() {
    QVERIFY(makeHelpers()); enableOwned();
    QTemporaryDir album;
    QVERIFY(makeRotationAlbum(album.path())); rotateDefault(album.path());
    QVERIFY(writeData("active.json", QJsonDocument(QJsonObject{{"DP-1", album.filePath("b.png")},
        {"DP-2", album.filePath("b.png")}}).toJson()));
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    QCOMPARE(readArray("applied.json").size(), 2);
    for (const auto &value : readArray("applied.json"))
      QCOMPARE(value.toObject().value("path").toString(), album.filePath("b.png"));
    QCOMPARE(rotationRow().value("path").toString(), album.filePath("b.png"));
  }
  void rotationOfflineOverrideAndStoppedTargetDoNotScan() {
    QVERIFY(makeHelpers()); enable();
    fake_->config.defaultAssignment.mode = "rotation";
    fake_->config.defaultAssignment.rotation.folder = "/not-read-while-stopped";
    auto offline = fake_->config.defaultAssignment;
    offline.rotation.folder = "/not-read-disconnected";
    fake_->config.outputs.insert("DP-99", offline);
    startWithHelpers();
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("shell-stopped"), 5000);
    QVERIFY(readBytes("validating").isEmpty());
    QVERIFY(!controller_->StepRotation({}, 1, "0"));
    QVERIFY(!controller_->StepRotation("DP-99", 1, "0"));
    QCOMPARE(rotationRow("DP-99").value("status").toString(), QStringLiteral("inactive"));
  }

  void transitionUsesSavedEffectAndSerialHandoff() {
    QVERIFY(startTransitionBaseline());
    fake_->config.transition = {.effect = "slide", .durationMs = 700, .direction = "down"};
    fake_->config.defaultAssignment.path = directory_.filePath("transition-new.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->beginCount, 2, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
    QCOMPARE(fake_->prepareCount, 2);
    QCOMPARE(fake_->presentation.value("effect").toString(), QStringLiteral("slide"));
    QCOMPARE(fake_->presentation.value("durationMs").toInt(), 700);
    QCOMPARE(fake_->presentation.value("direction").toString(), QStringLiteral("down"));
    QCOMPARE(fake_->presentation.value("width").toInt(), 1920);
    QCOMPARE(fake_->presentation.value("height").toInt(), 1080);
    QCOMPARE(fake_->presentation.value("scale").toDouble(), 1.0);
    QCOMPARE(readArray("applied.json").size(), 4);
    QCOMPARE(QJsonDocument::fromJson(controller_->snapshotJson().toUtf8()).object().value("transitionStatus").toString(), QStringLiteral("complete"));
  }
  void absentManagedRulesAndRejectedPresentationFallBack() {
    QVERIFY(startTransitionBaseline());
    fake_->transitionRules = false;
    fake_->config.defaultAssignment.path = directory_.filePath("transition-new.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(readArray("applied.json").size(), 4, 5000);
    QCOMPARE(fake_->prepareCount, 0);
    fake_->transitionRules = true; fake_->rejectPresentation = true;
    fake_->config.defaultAssignment.path = directory_.filePath("transition-old.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(readArray("applied.json").size(), 6, 5000);
    QCOMPARE(fake_->prepareCount, 2); QCOMPARE(fake_->beginCount, 0);
  }
  void transitionOnlySaveDoesNotReapplyAndNoneIsImmediate() {
    QVERIFY(startTransitionBaseline());
    fake_->config.transition = {.effect = "none", .durationMs = 1200, .direction = "right"};
    fake_->publishConfig(); QTest::qWait(300);
    QCOMPARE(readArray("applied.json").size(), 2);
    fake_->config.defaultAssignment.path = directory_.filePath("transition-new.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(readArray("applied.json").size(), 4, 5000);
    QCOMPARE(fake_->prepareCount, 0);
  }
  void staleReadyCannotApplySupersededChoice() {
    QVERIFY(startTransitionBaseline());
    fake_->holdPresentation = true;
    fake_->config.defaultAssignment.path = directory_.filePath("transition-new.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->prepareCount, 1, 5000);
    const auto stale = fake_->presentation.value("token").toString();
    QCOMPARE(readArray("applied.json").size(), 2);
    fake_->config.transition.effect = "none";
    fake_->config.defaultAssignment.path = directory_.filePath("transition-old.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(readArray("applied.json").size(), 4, 5000);
    fake_->presentationSignal("Ready", true, stale); QTest::qWait(200);
    QCOMPARE(readArray("applied.json").size(), 4);
    QVERIFY(fake_->cancelCount > 0);
    QCOMPARE(fake_->beginCount, 0);
  }
  void scaleOnlyRefreshReplacesPreparedGeometry() {
    QVERIFY(startTransitionBaseline());
    fake_->holdPresentation = true;
    fake_->config.defaultAssignment.path = directory_.filePath("transition-new.png");
    fake_->publishConfig();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->prepareCount, 1, 5000);
    const auto oldToken = fake_->presentation.value("token").toString();
    auto displays = readArray("displays.json");
    auto first = displays[0].toObject(); first.insert("scale", 1.25); displays[0] = first;
    QVERIFY(writeData("displays.json", QJsonDocument(displays).toJson()));
    controller_->RefreshDisplays();
    QTRY_COMPARE_WITH_TIMEOUT(fake_->prepareCount, 2, 5000);
    QCOMPARE(fake_->presentation.value("scale").toDouble(), 1.25);
    QVERIFY(fake_->presentation.value("token").toString() != oldToken);
    fake_->presentationSignal("Ready", true, oldToken); QTest::qWait(100);
    QCOMPARE(readArray("applied.json").size(), 2);
    fake_->holdPresentation = false;
    fake_->presentationSignal("Ready", true);
    QTRY_COMPARE_WITH_TIMEOUT(readArray("applied.json").size(), 4, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(status(*controller_), QStringLiteral("ready"), 5000);
  }

private:
  static bool makeRotationAlbum(const QString &path) {
    QImage image(64, 48, QImage::Format_RGB32); image.fill(Qt::darkCyan);
    return !path.isEmpty() && image.save(QDir(path).filePath("a.png"), "PNG")
        && image.save(QDir(path).filePath("b.png"), "PNG");
  }
  void rotateDefault(const QString &folder) {
    fake_->config.defaultAssignment.mode = "rotation";
    fake_->config.defaultAssignment.rotation.folder = folder;
  }
  QJsonObject rotationRow(const QString &name = {}) const {
    const auto rows = QJsonDocument::fromJson(controller_->snapshotJson().toUtf8()).object().value("rotations").toArray();
    for (const auto &value : rows)
      if (value.toObject().value("name").toString() == name) return value.toObject();
    return {};
  }
  bool startTransitionBaseline() {
    if (!makeHelpers() || !writeData("transition-old.png", "old synthetic bytes")
        || !writeData("transition-new.png", "new synthetic bytes")
        || !bus_.registerService(wallpaperPresentationService)
        || !bus_.registerService("org.hyprshelld.Compositor1")
        || !bus_.registerVirtualObject(wallpaperPresentationPath, fake_.get())
        || !bus_.registerVirtualObject("/org/hyprshelld/Compositor1", fake_.get())) return false;
    enableOwned(); fake_->config.defaultAssignment.path = directory_.filePath("transition-old.png");
    startWithHelpers();
    QElapsedTimer wait; wait.start();
    while (status(*controller_) != "ready" && wait.elapsed() < 5000) QTest::qWait(20);
    return status(*controller_) == "ready" && readArray("applied.json").size() == 2;
  }
  void pairDefault() {
    fake_->config.defaultAssignment.mode = QStringLiteral("appearance");
    fake_->config.defaultAssignment.fit = QStringLiteral("contain");
    fake_->config.defaultAssignment.lightPath =
        QStringLiteral("/synthetic/day, 雪.png");
    fake_->config.defaultAssignment.darkPath =
        QStringLiteral("/synthetic/night.jpg");
    fake_->effectiveMode = QStringLiteral("light");
  }
  bool writeData(const QString &name, const QByteArray &data,
                 bool executable = false) {
    QFile file(directory_.filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(data) != data.size())
      return false;
    file.close();
    return !executable ||
           file.setPermissions(QFileDevice::ReadOwner |
                               QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  }
  QByteArray readBytes(const QString &name) const {
    QFile file(directory_.filePath(name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
  }
  QJsonArray readArray(const QString &name) const {
    return QJsonDocument::fromJson(readBytes(name)).array();
  }
  bool makeHelpers() {
    if (directory_.path().contains(QLatin1Char('\'')))
      return false;
    const auto preamble =
        QByteArrayLiteral("#!/usr/bin/python3\nimport "
                          "json,sys,time,pathlib\nroot=pathlib.Path('") +
        directory_.path().toUtf8() + QByteArrayLiteral("')\n");
    const auto ipc = preamble + QByteArrayLiteral(R"PY(
r=json.load(sys.stdin)
requests=json.loads((root/'requests.json').read_text())
requests.append(r)
(root/'requests.json').write_text(json.dumps(requests))
active=json.loads((root/'active.json').read_text())
if r['kind']=='status':
    time.sleep(.25)
else:
    active[r['monitor']]=r['path']
    (root/'active.json').write_text(json.dumps(active))
    applied=json.loads((root/'applied.json').read_text())
    applied.append(r)
    (root/'applied.json').write_text(json.dumps(applied))
print(json.dumps({'success':True,'error':'','peerPid':r['pid'],
    'active':[{'monitor':m,'path':p} for m,p in active.items()]}))
)PY");
    const auto media = preamble + QByteArrayLiteral("import os\nreal_worker=")
        + QJsonDocument(QJsonArray{QStringLiteral(WALLPAPER_IMAGE_HELPER)}).toJson(QJsonDocument::Compact)
        + QByteArrayLiteral(R"PY(
p=sys.argv[2]
(root/'validating').write_text(p)
if 'slow' in p: time.sleep(.7)
if sys.argv[1] in ('--list-folder','--validate-entry'):
    os.execv(real_worker[0], real_worker+sys.argv[1:])
valid='missing' not in p and (not p.startswith(str(root)+'/') or pathlib.Path(p).is_file())
print(json.dumps({'valid':valid,'message':'Synthetic validation result','width':64,'height':64}))
)PY");
    const auto discovery =
        preamble +
        QByteArrayLiteral("print((root/'displays.json').read_text())\n");
    QJsonArray displays;
    for (int index = 1; index <= 2; ++index) {
      displays.append(
          QJsonObject{{"id", index},
                      {"name", QStringLiteral("DP-%1").arg(index)},
                      {"description", "Synthetic display"},
                      {"make", "Test"},
                      {"model", "Test"},
                      {"serial", ""},
                      {"colorManagementPreset", "srgb"},
                      {"currentFormat", "XRGB8888"},
                      {"width", 1920},
                      {"height", 1080},
                      {"physicalWidth", 500},
                      {"physicalHeight", 300},
                      {"refreshRate", 60},
                      {"x", (index - 1) * 1920},
                      {"y", 0},
                      {"reserved", QJsonArray{0, 0, 0, 0}},
                      {"scale", 1},
                      {"transform", 0},
                      {"sdrBrightness", 1},
                      {"sdrSaturation", 1},
                      {"sdrMinLuminance", 0},
                      {"sdrMaxLuminance", 200},
                      {"focused", index == 1},
                      {"dpmsStatus", true},
                      {"vrr", false},
                      {"disabled", false},
                      {"mirrorOf", "none"},
                      {"availableModes", QJsonArray{"1920x1080@60.00Hz"}}});
    }
    return writeData(QStringLiteral("ipc-worker"), ipc, true) &&
           writeData(QStringLiteral("image-worker"), media, true) &&
           writeData(QStringLiteral("display-worker"), discovery, true) &&
           writeData(QStringLiteral("displays.json"),
                     QJsonDocument(displays).toJson()) &&
           writeData(QStringLiteral("requests.json"), "[]") &&
           writeData(QStringLiteral("applied.json"), "[]") &&
           writeData(QStringLiteral("active.json"), "{}") &&
           writeData(QStringLiteral("validating"), "");
  }
  void enableOwned() {
    enable();
    fake_->target = QStringLiteral("active");
    fake_->paper = QStringLiteral("active");
    fake_->pid = 12345;
  }
  void startWithHelpers(WallpaperRotationController::Clock clock = {}) {
    controller_ = std::make_unique<WallpaperController>(
        *clientBus_, nullptr, directory_.filePath(QStringLiteral("ipc-worker")),
        directory_.filePath(QStringLiteral("image-worker")),
        directory_.filePath(QStringLiteral("display-worker")), std::move(clock));
    controller_->start();
  }
  void enable() {
    fake_->config.enabled = true;
    fake_->config.defaultAssignment.path =
        QStringLiteral("/synthetic/not-read.png");
  }
  void start() {
    controller_ = std::make_unique<WallpaperController>(*clientBus_);
    controller_->start();
  }
  QString socketPath() const {
    return directory_.filePath(
        QStringLiteral("hypr/wallpaper_controller_test/.hyprpaper.sock"));
  }
  QDBusConnection bus_ = QDBusConnection::sessionBus();
  std::optional<QDBusConnection> clientBus_;
  QString clientConnectionName_;
  QTemporaryDir directory_;
  QByteArray originalRuntime_;
  QByteArray originalInstance_;
  std::unique_ptr<FakeWallpaperServices> fake_;
  std::unique_ptr<WallpaperController> controller_;
};

QTEST_GUILESS_MAIN(WallpaperControllerTest)
#include "wallpaper_controller_test.moc"
