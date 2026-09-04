#include "launchd/application_record.h"
#include "launchd/launcher1_dbus_types.h"
#include "launchd/launcher_core.h"
#include "launchd/launcher_service.h"
#include "launcher1_adaptor.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>
#include <QXmlStreamReader>
#include <QtTest>

#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

using namespace HyprShelld::Launchd;

namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Launcher1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Launcher1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Launcher1");
const QString introspectionInterface =
    QStringLiteral("org.freedesktop.DBus.Introspectable");

const QString invalidRequestError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.InvalidRequest");
const QString staleCatalogError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.StaleCatalog");
const QString entryUnavailableError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.EntryUnavailable");
const QString requestAlreadyActiveError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.RequestAlreadyActive");
const QString requestCanceledError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.RequestCanceled");
const QString tooManyRequestsError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.TooManyRequests");

constexpr qulonglong catalogGeneration = 73;

const QString privateIconPath =
    QStringLiteral("/home/private/.local/share/icons/private.png");
const QString privateDiagnostic =
    QStringLiteral("/home/private/.local/share/applications/private.desktop: "
                   "Exec=sh -c hidden-secret");

[[nodiscard]] ApplicationRecord
application(QString desktopId, QString name, QString genericName,
            QString comment, QStringList keywords, QString iconName,
            QStringList categories, QVector<ApplicationAction> actions = {},
            const bool terminal = false, const bool dbusActivatable = false) {
  ApplicationRecordData data;
  data.desktopId = std::move(desktopId);
  data.name = std::move(name);
  data.genericName = std::move(genericName);
  data.comment = std::move(comment);
  data.keywords = std::move(keywords);
  data.iconName = std::move(iconName);
  data.freedesktopCategories = std::move(categories);
  data.actions = std::move(actions);
  data.terminal = terminal;
  data.dbusActivatable = dbusActivatable;
  return ApplicationRecord(std::move(data));
}

[[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
fixtureSnapshot(const quint64 generation = catalogGeneration) {
  QVector<ApplicationRecord> applications{
      application(QStringLiteral("org.example.Omitted.desktop"), {}, {}, {}, {},
                  privateIconPath, {QStringLiteral("Utility")}),
      application(QStringLiteral("org.example.Alpha.desktop"),
                  QStringLiteral("Alpha Editor"), QStringLiteral("Text Editor"),
                  QStringLiteral("Edit notes"), {QStringLiteral("writer")},
                  QStringLiteral("alpha-symbolic"),
                  {QStringLiteral("Development"), QStringLiteral("Utility")},
                  {
                      ApplicationAction(QStringLiteral("new-window"),
                                        QStringLiteral("New Window"),
                                        QStringLiteral("window-new-symbolic")),
                      ApplicationAction(QStringLiteral("private-mode"),
                                        QStringLiteral("Private Mode"),
                                        privateIconPath),
                      ApplicationAction(QStringLiteral("nameless"), {},
                                        QStringLiteral("must-not-be-exposed")),
                  },
                  true, true),
      application(QStringLiteral("org.example.Beta.desktop"),
                  QStringLiteral("Beta Browser"), QStringLiteral("Web Browser"),
                  QStringLiteral("Browse the web"),
                  {QStringLiteral("internet")}, privateIconPath,
                  {QStringLiteral("Network")}),
      application(
          QStringLiteral("org.example.Delta.desktop"),
          QStringLiteral("Delta Writer"), QStringLiteral("Office Writer"),
          QStringLiteral("Write documents"), {},
          QStringLiteral("document-edit-symbolic"), {QStringLiteral("Office")}),
      application(QStringLiteral("org.example.Epsilon.desktop"),
                  QStringLiteral("Epsilon Painter"),
                  QStringLiteral("Image Editor"),
                  QStringLiteral("Paint images"), {},
                  QStringLiteral("image-x-generic-symbolic"),
                  {QStringLiteral("Graphics")}),
      application(QStringLiteral("org.example.Eta.desktop"),
                  QStringLiteral("Eta Settings"),
                  QStringLiteral("System Settings"),
                  QStringLiteral("Configure the system"), {},
                  QStringLiteral("preferences-system-symbolic"),
                  {QStringLiteral("Settings")}),
      application(QStringLiteral("org.example.Gamma.desktop"),
                  QStringLiteral("Gamma Player"),
                  QStringLiteral("Media Player"), QStringLiteral("Play media"),
                  {}, QStringLiteral("multimedia-player-symbolic"),
                  {QStringLiteral("AudioVideo")}),
      application(QStringLiteral("org.example.Theta.desktop"),
                  QStringLiteral("Theta Misc"), QStringLiteral("Miscellaneous"),
                  QStringLiteral("Unclassified application"), {},
                  QStringLiteral("application-x-executable-symbolic"), {}),
      application(QStringLiteral("org.example.Zeta.desktop"),
                  QStringLiteral("Zeta Game"), QStringLiteral("Game"),
                  QStringLiteral("Play a game"), {},
                  QStringLiteral("applications-games-symbolic"),
                  {QStringLiteral("Game")}),
  };

  auto created =
      ApplicationCatalogSnapshot::create(generation, std::move(applications));
  Q_ASSERT(created.has_value());
  return std::make_shared<ApplicationCatalogSnapshot>(
      std::move(created.value()));
}

class FakeCatalog final : public ApplicationCatalogSource {
public:
  void setSnapshot(std::shared_ptr<const ApplicationCatalogSnapshot> snapshot) {
    const QMutexLocker locker(&mutex_);
    snapshot_ = std::move(snapshot);
    snapshotCalls_ = 0;
    switchBeforeCall_ = 0;
    switchedSnapshot_.reset();
  }

  void switchSnapshotBeforeCall(
      const int call,
      std::shared_ptr<const ApplicationCatalogSnapshot> snapshot) {
    const QMutexLocker locker(&mutex_);
    Q_ASSERT(call > 0);
    snapshotCalls_ = 0;
    switchBeforeCall_ = call;
    switchedSnapshot_ = std::move(snapshot);
  }

  void blockWorkerSnapshots() {
    const QMutexLocker locker(&mutex_);
    Q_ASSERT(waitingWorkers_ == 0);
    blockWorkerSnapshots_ = true;
  }

  void releaseWorkerSnapshots() {
    const QMutexLocker locker(&mutex_);
    blockWorkerSnapshots_ = false;
    releaseCondition_.wakeAll();
  }

  [[nodiscard]] int waitingWorkers() const {
    const QMutexLocker locker(&mutex_);
    return waitingWorkers_;
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    QMutexLocker locker(&mutex_);
    if (blockWorkerSnapshots_ && QCoreApplication::instance() != nullptr &&
        QThread::currentThread() != QCoreApplication::instance()->thread()) {
      ++waitingWorkers_;
      while (blockWorkerSnapshots_) {
        releaseCondition_.wait(&mutex_);
      }
      --waitingWorkers_;
    }
    ++snapshotCalls_;
    if (switchBeforeCall_ == snapshotCalls_) {
      snapshot_ = std::move(switchedSnapshot_);
      switchBeforeCall_ = 0;
    }
    return snapshot_;
  }

private:
  mutable QMutex mutex_;
  mutable QWaitCondition releaseCondition_;
  mutable int waitingWorkers_ = 0;
  mutable int snapshotCalls_ = 0;
  mutable int switchBeforeCall_ = 0;
  bool blockWorkerSnapshots_ = false;
  mutable std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
  mutable std::shared_ptr<const ApplicationCatalogSnapshot> switchedSnapshot_;
};

class FakeActivation final : public ApplicationActivationBackend {
public:
  void setResult(const ApplicationActivationStatus status,
                 QString diagnostic = privateDiagnostic) {
    const QMutexLocker locker(&mutex_);
    status_ = status;
    diagnostic_ = std::move(diagnostic);
  }

  void clearCalls() {
    const QMutexLocker locker(&mutex_);
    calls_.clear();
  }

  void blockActivations() {
    const QMutexLocker locker(&mutex_);
    Q_ASSERT(waitingActivations_ == 0);
    blockActivations_ = true;
  }

  void releaseActivations() {
    const QMutexLocker locker(&mutex_);
    blockActivations_ = false;
    releaseCondition_.wakeAll();
  }

  [[nodiscard]] int waitingActivations() const {
    const QMutexLocker locker(&mutex_);
    return waitingActivations_;
  }

  [[nodiscard]] QVector<ApplicationActivationRequest> calls() const {
    const QMutexLocker locker(&mutex_);
    return calls_;
  }

  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &request) override {
    QMutexLocker locker(&mutex_);
    calls_.append(request);
    ++waitingActivations_;
    while (blockActivations_)
      releaseCondition_.wait(&mutex_);
    --waitingActivations_;
    return ApplicationActivationResult(status_, diagnostic_);
  }

private:
  mutable QMutex mutex_;
  mutable QWaitCondition releaseCondition_;
  QVector<ApplicationActivationRequest> calls_;
  int waitingActivations_ = 0;
  bool blockActivations_ = false;
  ApplicationActivationStatus status_ = ApplicationActivationStatus::Accepted;
  QString diagnostic_ = privateDiagnostic;
};

class ScopedBusConnections final {
public:
  ~ScopedBusConnections() {
    connections_.clear();
    for (const auto &name : names_) {
      QDBusConnection::disconnectFromBus(name);
    }
  }

  [[nodiscard]] QDBusConnection add(const QString &name) {
    names_.append(name);
    connections_.append(
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, name));
    return connections_.last();
  }

private:
  QStringList names_;
  QVector<QDBusConnection> connections_;
};

[[nodiscard]] QDBusMessage
methodCall(const QDBusConnection &connection, const QString &method,
           const QVariantList &arguments = {},
           const QString &requestedInterface = interfaceName) {
  auto request = QDBusMessage::createMethodCall(serviceName, objectPath,
                                                requestedInterface, method);
  request.setArguments(arguments);
  QDBusPendingCallWatcher watcher(connection.asyncCall(request, 5000));
  QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
  if (!watcher.isFinished()) {
    static_cast<void>(finished.wait(6000));
  }
  return watcher.reply();
}

[[nodiscard]] QDBusMessage launcherCall(const QDBusConnection &connection,
                                        const QString &method,
                                        const QVariantList &arguments = {}) {
  return methodCall(connection, method, arguments, interfaceName);
}

[[nodiscard]] QDBusMessage
queryRequest(const QString &requestId,
             const QString &query = QStringLiteral("alpha editor"),
             const QString &category = QStringLiteral("all"),
             const uint limit = 8,
             const qulonglong expectedGeneration = catalogGeneration) {
  auto request =
      QDBusMessage::createMethodCall(serviceName, objectPath, interfaceName,
                                     QStringLiteral("QueryApplications"));
  request.setArguments({
      requestId,
      QVariant::fromValue<qulonglong>(expectedGeneration),
      query,
      category,
      limit,
  });
  return request;
}

[[nodiscard]] QDBusMessage
activationRequest(const qulonglong expectedGeneration = catalogGeneration) {
  auto request = QDBusMessage::createMethodCall(
      serviceName, objectPath, interfaceName, QStringLiteral("Activate"));
  request.setArguments({
      QVariant::fromValue<qulonglong>(expectedGeneration),
      QStringLiteral("org.example.Alpha.desktop"),
      QString(),
      QStringLiteral("quota-token"),
  });
  return request;
}

[[nodiscard]] bool waitForFinished(QDBusPendingCallWatcher &watcher,
                                   const int timeout = 5000) {
  if (watcher.isFinished())
    return true;
  QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
  return watcher.isFinished() || finished.wait(timeout);
}

[[nodiscard]] QStringList
applicationIds(const HyprShelld::Launcher1::ApplicationRows &rows) {
  QStringList result;
  result.reserve(rows.size());
  for (const auto &row : rows)
    result.append(row.desktopId);
  return result;
}

[[nodiscard]] QString attribute(const QXmlStreamReader &xml,
                                const QStringView name) {
  return xml.attributes().value(name).toString();
}

[[nodiscard]] QStringList describeLauncherInterface(const QString &xmlText,
                                                    QString &error) {
  QXmlStreamReader xml(xmlText);
  QStringList description;
  QString memberKind;
  QString memberName;
  bool insideTarget = false;

  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const auto element = xml.name();
      if (element == u"interface") {
        insideTarget = attribute(xml, u"name") == interfaceName;
        if (insideTarget) {
          description.append(QStringLiteral("interface=") + interfaceName);
        }
      } else if (insideTarget &&
                 (element == u"method" || element == u"signal")) {
        memberKind = element.toString();
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("%1=%2").arg(memberKind, memberName));
      } else if (insideTarget && element == u"arg") {
        description.append(
            QStringLiteral("arg=%1:%2:%3:%4:%5")
                .arg(memberKind, memberName, attribute(xml, u"name"),
                     attribute(xml, u"type"), attribute(xml, u"direction")));
      } else if (insideTarget && element == u"annotation") {
        description.append(QStringLiteral("annotation=%1:%2:%3:%4")
                               .arg(memberKind, memberName,
                                    attribute(xml, u"name"),
                                    attribute(xml, u"value")));
      }
    } else if (xml.isEndElement()) {
      const auto element = xml.name();
      if (insideTarget && (element == u"method" || element == u"signal")) {
        memberKind.clear();
        memberName.clear();
      } else if (element == u"interface" && insideTarget) {
        insideTarget = false;
      }
    }
  }

  if (xml.hasError())
    error = xml.errorString();
  description.sort();
  return description;
}

[[nodiscard]] QString readTextFile(const QString &path, QString &error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }
  return QString::fromUtf8(file.readAll());
}

class CatalogSignalRecorder final : public QObject {
  Q_OBJECT

public slots:
  void catalogChanged(const QString &status, const qulonglong generation,
                      const QString &errorCode) {
    emit observed(status, generation, errorCode);
  }

signals:
  void observed(const QString &status, qulonglong generation,
                const QString &errorCode);
};

} // namespace

class LaunchdDbusTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    fixture_ = fixtureSnapshot();
    catalog_.setSnapshot(fixture_);
    core_ = std::make_unique<LauncherCore>(catalog_, activation_);

    serviceBus_ = QDBusConnection::sessionBus();
    QVERIFY2(serviceBus_.isConnected(),
             qPrintable(serviceBus_.lastError().message()));
    service_ = std::make_unique<LauncherService>(
        *core_, serviceBus_,
        QStringList{
            QStringLiteral("org.example.Beta.desktop"),
            QStringLiteral("org.example.Missing.desktop"),
            QStringLiteral("org.example.Alpha.desktop"),
        });
    adaptor_ = std::make_unique<Launcher1Adaptor>(service_.get());
    QVERIFY2(serviceBus_.registerObject(objectPath, service_.get(),
                                        QDBusConnection::ExportAdaptors),
             qPrintable(serviceBus_.lastError().message()));
    QVERIFY2(serviceBus_.registerService(serviceName),
             qPrintable(serviceBus_.lastError().message()));

    clientA_ = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus,
        QStringLiteral("hyprshelld-launchd-dbus-client-a"));
    clientB_ = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus,
        QStringLiteral("hyprshelld-launchd-dbus-client-b"));
    QVERIFY2(clientA_.isConnected(),
             qPrintable(clientA_.lastError().message()));
    QVERIFY2(clientB_.isConnected(),
             qPrintable(clientB_.lastError().message()));
    QVERIFY(!clientA_.baseService().isEmpty());
    QVERIFY(!clientB_.baseService().isEmpty());
    QVERIFY(clientA_.baseService() != clientB_.baseService());
  }

  void cleanup() {
    catalog_.releaseWorkerSnapshots();
    activation_.releaseActivations();
    while (!pendingRefreshCompletions_.isEmpty()) {
      auto completion = pendingRefreshCompletions_.takeFirst();
      completion(QStringLiteral("ready"), catalogGeneration,
                 QStringLiteral("none"));
    }
    QCoreApplication::processEvents();
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 0, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(activation_.waitingActivations(), 0, 3000);
    catalog_.setSnapshot(fixture_);
    activation_.setResult(ApplicationActivationStatus::Accepted);
    activation_.clearCalls();
    service_->setCatalogRefreshRequester({});
    QVERIFY(service_->applyCatalogState(
        QStringLiteral("ready"), catalogGeneration, QStringLiteral("none")));
  }

  void cleanupTestCase() {
    catalog_.releaseWorkerSnapshots();
    serviceBus_.unregisterService(serviceName);
    serviceBus_.unregisterObject(objectPath);
    adaptor_.reset();
    service_.reset();
    core_.reset();
    QDBusConnection::disconnectFromBus(
        QStringLiteral("hyprshelld-launchd-dbus-client-a"));
    QDBusConnection::disconnectFromBus(
        QStringLiteral("hyprshelld-launchd-dbus-client-b"));
  }

  void liveIntrospectionMatchesTheFrozenXml() {
    const auto reply = methodCall(clientA_, QStringLiteral("Introspect"), {},
                                  introspectionInterface);
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 1);

    QString sourceError;
    const auto sourceXml =
        readTextFile(QStringLiteral(HYPRSHELLD_LAUNCHER1_XML), sourceError);
    QVERIFY2(sourceError.isEmpty(), qPrintable(sourceError));

    QString expectedError;
    QString liveError;
    const auto expected = describeLauncherInterface(sourceXml, expectedError);
    const auto live = describeLauncherInterface(
        reply.arguments().first().toString(), liveError);
    QVERIFY2(expectedError.isEmpty(), qPrintable(expectedError));
    QVERIFY2(liveError.isEmpty(), qPrintable(liveError));
    QCOMPARE(live, expected);

    QVERIFY(expected.contains(QStringLiteral(
        "arg=method:ListApplications:applications:a(sssssb):out")));
    QVERIFY(expected.contains(QStringLiteral(
        "arg=method:QueryApplications:applications:a(sssssbss):out")));
    QVERIFY(expected.contains(
        QStringLiteral("arg=method:ListActions:actions:a(sss):out")));
    QVERIFY(
        expected.contains(QStringLiteral("arg=method:Activate:status:s:out")));

    const QStringList forbiddenNames{
        QStringLiteral("terminal"),   QStringLiteral("dbusactivatable"),
        QStringLiteral("diagnostic"), QStringLiteral("exec"),
        QStringLiteral("sourcepath"), QStringLiteral("workingdirectory"),
    };
    for (const auto &entry : expected) {
      for (const auto &forbidden : forbiddenNames) {
        QVERIFY2(!entry.contains(forbidden, Qt::CaseInsensitive),
                 qPrintable(entry));
      }
    }
  }

  void catalogStateAndSignalUseClosedValues() {
    auto state = launcherCall(clientA_, QStringLiteral("GetCatalogState"));
    QCOMPARE(state.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(state.arguments().size(), 3);
    QCOMPARE(state.arguments().at(0).toString(), QStringLiteral("ready"));
    QCOMPARE(state.arguments().at(1).toULongLong(), catalogGeneration);
    QCOMPARE(state.arguments().at(2).toString(), QStringLiteral("none"));

    CatalogSignalRecorder recorder;
    QSignalSpy observed(&recorder, &CatalogSignalRecorder::observed);
    QVERIFY(
        clientA_.connect(serviceName, objectPath, interfaceName,
                         QStringLiteral("CatalogChanged"), &recorder,
                         SLOT(catalogChanged(QString, qulonglong, QString))));

    QVERIFY(service_->applyCatalogState(QStringLiteral("degraded"),
                                        catalogGeneration,
                                        QStringLiteral("source-unavailable")));
    QTRY_COMPARE_WITH_TIMEOUT(observed.count(), 1, 3000);
    const auto arguments = observed.takeFirst();
    QCOMPARE(arguments.at(0).toString(), QStringLiteral("degraded"));
    QCOMPARE(arguments.at(1).toULongLong(), catalogGeneration);
    QCOMPARE(arguments.at(2).toString(), QStringLiteral("source-unavailable"));

    state = launcherCall(clientA_, QStringLiteral("GetCatalogState"));
    QCOMPARE(state.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(state.arguments().at(0).toString(), QStringLiteral("degraded"));
    QCOMPARE(state.arguments().at(1).toULongLong(), catalogGeneration);
    QCOMPARE(state.arguments().at(2).toString(),
             QStringLiteral("source-unavailable"));
  }

  void favoriteProjectionValidationIsAtomic() {
    FakeCatalog catalog;
    FakeActivation activation;
    catalog.setSnapshot(fixtureSnapshot());
    LauncherCore core(catalog, activation);
    LauncherService service(core, serviceBus_,
                            {QStringLiteral("org.example.Beta.desktop")});
    QSignalSpy changed(&service, &LauncherService::CatalogChanged);

    QStringList tooMany;
    tooMany.reserve(maximumLauncherFavoriteDesktopIds + 1);
    for (qsizetype index = 0; index <= maximumLauncherFavoriteDesktopIds;
         ++index) {
      tooMany.append(QStringLiteral("org.example.%1.desktop").arg(index));
    }
    const QList<QStringList> invalidProjections{
        {QString()},
        {QString(513, QLatin1Char('x'))},
        {QString(1, QChar(0x0001))},
        {QString(1, QChar(0xd800))},
        {
            QStringLiteral("org.example.Alpha.desktop"),
            QStringLiteral("org.example.Alpha.desktop"),
        },
        tooMany,
    };
    for (const auto &invalid : invalidProjections) {
      QVERIFY(!service.replaceFavoriteDesktopIds(invalid));
      QCOMPARE(service.catalogGeneration(), catalogGeneration);
      QCOMPARE(service.catalogStatus(), QStringLiteral("ready"));
      QCOMPARE(service.catalogError(), QStringLiteral("none"));
      QCOMPARE(changed.count(), 0);
    }

    const QStringList maximumLengthMissingId{QString(512, QLatin1Char('x'))};
    QVERIFY(service.replaceFavoriteDesktopIds(maximumLengthMissingId));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 1);
    QCOMPARE(changed.count(), 1);
    QVERIFY(service.replaceFavoriteDesktopIds(maximumLengthMissingId));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 1);
    QCOMPARE(changed.count(), 1);

    const auto maximumCountProjection =
        tooMany.sliced(0, maximumLauncherFavoriteDesktopIds);
    QCOMPARE(maximumCountProjection.size(), maximumLauncherFavoriteDesktopIds);
    QVERIFY(service.replaceFavoriteDesktopIds(maximumCountProjection));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 2);
    QCOMPARE(changed.count(), 2);

    const QStringList replacement{
        QStringLiteral("org.example.Missing.desktop"),
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Beta.desktop"),
    };
    QVERIFY(service.replaceFavoriteDesktopIds(replacement));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 3);
    QCOMPARE(changed.count(), 3);

    QVERIFY(service.replaceFavoriteDesktopIds(replacement));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 3);
    QCOMPARE(changed.count(), 3);

    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Missing.desktop"),
        QStringLiteral("org.example.Beta.desktop"),
        QStringLiteral("org.example.Alpha.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 4);
    QCOMPARE(changed.count(), 4);
  }

  void publicGenerationTracksCatalogAndFavoriteProjection() {
    FakeCatalog catalog;
    FakeActivation activation;
    LauncherCore core(catalog, activation);
    LauncherService service(core, serviceBus_,
                            {QStringLiteral("org.example.Beta.desktop")});
    QSignalSpy changed(&service, &LauncherService::CatalogChanged);

    QCOMPARE(service.catalogStatus(), QStringLiteral("initializing"));
    QCOMPARE(service.catalogGeneration(), qulonglong{0});
    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Beta.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), qulonglong{0});
    QCOMPARE(changed.count(), 0);

    catalog.setSnapshot(fixtureSnapshot(catalogGeneration));
    QVERIFY(service.applyCatalogState(
        QStringLiteral("ready"), catalogGeneration, QStringLiteral("none")));
    QCOMPARE(service.catalogGeneration(), catalogGeneration);
    QCOMPARE(changed.count(), 1);
    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Beta.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), catalogGeneration);
    QCOMPARE(changed.count(), 1);

    QVERIFY(service.applyCatalogState(QStringLiteral("degraded"),
                                      catalogGeneration,
                                      QStringLiteral("source-unavailable")));
    QCOMPARE(service.catalogGeneration(), catalogGeneration);
    QCOMPARE(changed.count(), 2);
    QVERIFY(service.applyCatalogState(
        QStringLiteral("ready"), catalogGeneration, QStringLiteral("none")));
    QCOMPARE(service.catalogGeneration(), catalogGeneration);
    QCOMPARE(changed.count(), 3);

    constexpr qulonglong laterSourceGeneration = 900;
    catalog.setSnapshot(fixtureSnapshot(laterSourceGeneration));
    QVERIFY(service.applyCatalogState(QStringLiteral("ready"),
                                      laterSourceGeneration,
                                      QStringLiteral("none")));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 1);
    QCOMPARE(changed.count(), 4);

    QCOMPARE(service.Activate(catalogGeneration + 1,
                              QStringLiteral("org.example.Alpha.desktop"),
                              QString(), QString()),
             QStringLiteral("accepted"));
    const auto activationCalls = activation.calls();
    QCOMPARE(activationCalls.size(), 1);
    QCOMPARE(activationCalls.first().catalogGeneration(),
             laterSourceGeneration);

    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Beta.desktop"),
        QStringLiteral("org.example.Alpha.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 2);
    QCOMPARE(changed.count(), 5);

    QVERIFY(service.applyCatalogState(QStringLiteral("degraded"),
                                      laterSourceGeneration,
                                      QStringLiteral("monitor-unavailable")));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 2);
    QCOMPARE(changed.count(), 6);

    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Beta.desktop"),
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Missing.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 3);
    QCOMPARE(changed.count(), 7);
    QVERIFY(service.replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Beta.desktop"),
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Missing.desktop"),
    }));
    QCOMPARE(service.catalogGeneration(), catalogGeneration + 3);
    QCOMPARE(changed.count(), 7);
  }

  void publicGenerationOverflowRetainsTheLastUsableProjection() {
    FakeCatalog catalog;
    FakeActivation activation;
    constexpr auto maximumGeneration = std::numeric_limits<qulonglong>::max();
    catalog.setSnapshot(fixtureSnapshot(maximumGeneration));
    LauncherCore core(catalog, activation);
    LauncherService service(core, serviceBus_,
                            {QStringLiteral("org.example.Beta.desktop")});
    QSignalSpy changed(&service, &LauncherService::CatalogChanged);

    QCOMPARE(service.catalogGeneration(), maximumGeneration);
    QVERIFY(!service.replaceFavoriteDesktopIds(
        {QStringLiteral("org.example.Alpha.desktop")}));
    QCOMPARE(service.catalogStatus(), QStringLiteral("degraded"));
    QCOMPARE(service.catalogGeneration(), maximumGeneration);
    QCOMPARE(service.catalogError(), QStringLiteral("generation-exhausted"));
    QCOMPARE(changed.count(), 1);

    QVERIFY(service.replaceFavoriteDesktopIds(
        {QStringLiteral("org.example.Beta.desktop")}));
    QCOMPARE(service.catalogGeneration(), maximumGeneration);
    QCOMPARE(changed.count(), 1);
  }

  void browseRowsUseTheExactSafeProjection() {
    const auto reply =
        launcherCall(clientA_, QStringLiteral("ListApplications"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration),
                         QStringLiteral("all"),
                         1U,
                         2U,
                     });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 4);
    const auto rows = qdbus_cast<HyprShelld::Launcher1::ApplicationRows>(
        reply.arguments().at(0));
    QCOMPARE(rows.size(), 2);

    const auto &alpha = rows.at(0);
    QCOMPARE(alpha.desktopId, QStringLiteral("org.example.Alpha.desktop"));
    QCOMPARE(alpha.name, QStringLiteral("Alpha Editor"));
    QCOMPARE(alpha.genericName, QStringLiteral("Text Editor"));
    QCOMPARE(alpha.comment, QStringLiteral("Edit notes"));
    QCOMPARE(alpha.iconName, QStringLiteral("alpha-symbolic"));
    QVERIFY(alpha.hasActions);

    const auto &beta = rows.at(1);
    QCOMPARE(beta.desktopId, QStringLiteral("org.example.Beta.desktop"));
    QCOMPARE(beta.name, QStringLiteral("Beta Browser"));
    QCOMPARE(beta.genericName, QStringLiteral("Web Browser"));
    QCOMPARE(beta.comment, QStringLiteral("Browse the web"));
    QVERIFY(beta.iconName.isEmpty());
    QVERIFY(!beta.hasActions);

    for (const auto &row : rows) {
      const QStringList wireFields{
          row.desktopId, row.name, row.genericName, row.comment, row.iconName,
      };
      for (const auto &field : wireFields) {
        QVERIFY(!field.contains(privateIconPath));
        QVERIFY(!field.contains(QStringLiteral("Exec=")));
      }
    }
    QCOMPARE(reply.arguments().at(1).toULongLong(), catalogGeneration);
    QCOMPARE(reply.arguments().at(2).toUInt(), 3U);
    QVERIFY(reply.arguments().at(3).toBool());
  }

  void listsEveryClosedCategory_data() {
    QTest::addColumn<QString>("category");
    QTest::addColumn<QStringList>("expectedIds");
    QTest::addColumn<uint>("expectedNextOffset");

    QTest::newRow("all")
            << QStringLiteral("all")
            << QStringList{
                   QStringLiteral("org.example.Alpha.desktop"),
                   QStringLiteral("org.example.Beta.desktop"),
                   QStringLiteral("org.example.Delta.desktop"),
                   QStringLiteral("org.example.Epsilon.desktop"),
                   QStringLiteral("org.example.Eta.desktop"),
                   QStringLiteral("org.example.Gamma.desktop"),
                   QStringLiteral("org.example.Theta.desktop"),
                   QStringLiteral("org.example.Zeta.desktop"),
               }
            << 9U;
    QTest::newRow("favorites")
            << QStringLiteral("favorites")
            << QStringList{
                   QStringLiteral("org.example.Beta.desktop"),
                   QStringLiteral("org.example.Alpha.desktop"),
               }
            << 2U;
    QTest::newRow("development")
        << QStringLiteral("development")
        << QStringList{QStringLiteral("org.example.Alpha.desktop")} << 1U;
    QTest::newRow("internet")
        << QStringLiteral("internet")
        << QStringList{QStringLiteral("org.example.Beta.desktop")} << 1U;
    QTest::newRow("office")
        << QStringLiteral("office")
        << QStringList{QStringLiteral("org.example.Delta.desktop")} << 1U;
    QTest::newRow("graphics")
        << QStringLiteral("graphics")
        << QStringList{QStringLiteral("org.example.Epsilon.desktop")} << 1U;
    QTest::newRow("audio-video")
        << QStringLiteral("audio-video")
        << QStringList{QStringLiteral("org.example.Gamma.desktop")} << 1U;
    QTest::newRow("games") << QStringLiteral("games")
                           << QStringList{QStringLiteral(
                                  "org.example.Zeta.desktop")}
                           << 1U;
    QTest::newRow("system")
        << QStringLiteral("system")
        << QStringList{QStringLiteral("org.example.Eta.desktop")} << 1U;
    QTest::newRow("utilities")
        << QStringLiteral("utilities")
        << QStringList{QStringLiteral("org.example.Alpha.desktop")} << 2U;
    QTest::newRow("other") << QStringLiteral("other")
                           << QStringList{QStringLiteral(
                                  "org.example.Theta.desktop")}
                           << 1U;
  }

  void listsEveryClosedCategory() {
    QFETCH(QString, category);
    QFETCH(QStringList, expectedIds);
    QFETCH(uint, expectedNextOffset);

    const auto reply =
        launcherCall(clientA_, QStringLiteral("ListApplications"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration),
                         category,
                         0U,
                         64U,
                     });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 4);
    const auto rows = qdbus_cast<HyprShelld::Launcher1::ApplicationRows>(
        reply.arguments().at(0));
    QCOMPARE(applicationIds(rows), expectedIds);
    QCOMPARE(reply.arguments().at(1).toULongLong(), catalogGeneration);
    QCOMPARE(reply.arguments().at(2).toUInt(), expectedNextOffset);
    QVERIFY(!reply.arguments().at(3).toBool());
  }

  void paginationConsumesOmittedRowsAndRejectsStaleCatalogs() {
    auto reply =
        launcherCall(clientA_, QStringLiteral("ListApplications"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration),
                         QStringLiteral("utilities"),
                         0U,
                         1U,
                     });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    const auto omitted = qdbus_cast<HyprShelld::Launcher1::ApplicationRows>(
        reply.arguments().at(0));
    QVERIFY(omitted.isEmpty());
    QCOMPARE(reply.arguments().at(2).toUInt(), 1U);
    QVERIFY(reply.arguments().at(3).toBool());

    reply = launcherCall(clientA_, QStringLiteral("ListApplications"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("utilities"),
                             1U,
                             1U,
                         });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    const auto next = qdbus_cast<HyprShelld::Launcher1::ApplicationRows>(
        reply.arguments().at(0));
    QCOMPARE(applicationIds(next),
             QStringList{QStringLiteral("org.example.Alpha.desktop")});
    QCOMPARE(reply.arguments().at(2).toUInt(), 2U);
    QVERIFY(!reply.arguments().at(3).toBool());

    reply =
        launcherCall(clientA_, QStringLiteral("ListApplications"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration - 1),
                         QStringLiteral("all"),
                         0U,
                         1U,
                     });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), staleCatalogError);

    reply = launcherCall(clientA_, QStringLiteral("ListApplications"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("not-a-category"),
                             0U,
                             1U,
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);
  }

  void declaredActionsUseTheExactSafeProjection() {
    auto reply =
        launcherCall(clientA_, QStringLiteral("ListActions"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration),
                         QStringLiteral("org.example.Alpha.desktop"),
                     });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 2);
    const auto rows =
        qdbus_cast<HyprShelld::Launcher1::ActionRows>(reply.arguments().at(0));
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).id, QStringLiteral("new-window"));
    QCOMPARE(rows.at(0).name, QStringLiteral("New Window"));
    QCOMPARE(rows.at(0).iconName, QStringLiteral("window-new-symbolic"));
    QCOMPARE(rows.at(1).id, QStringLiteral("private-mode"));
    QCOMPARE(rows.at(1).name, QStringLiteral("Private Mode"));
    QVERIFY(rows.at(1).iconName.isEmpty());
    QCOMPARE(reply.arguments().at(1).toULongLong(), catalogGeneration);

    reply = launcherCall(clientA_, QStringLiteral("ListActions"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Unknown.desktop"),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), entryUnavailableError);

    reply =
        launcherCall(clientA_, QStringLiteral("ListActions"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration + 1),
                         QStringLiteral("org.example.Alpha.desktop"),
                     });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), staleCatalogError);
  }

  void queryReplyIsDelayedAndUsesTheExactProjection() {
    catalog_.blockWorkerSnapshots();
    QDBusPendingCallWatcher watcher(clientA_.asyncCall(
        queryRequest(QStringLiteral("query-projection")), 5000));
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 1, 3000);
    QVERIFY(!watcher.isFinished());
    catalog_.releaseWorkerSnapshots();
    QVERIFY(waitForFinished(watcher));

    const auto reply = watcher.reply();
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 2);
    const auto rows =
        qdbus_cast<HyprShelld::Launcher1::QueryRows>(reply.arguments().at(0));
    QCOMPARE(rows.size(), 1);
    const auto &row = rows.first();
    QCOMPARE(row.desktopId, QStringLiteral("org.example.Alpha.desktop"));
    QCOMPARE(row.name, QStringLiteral("Alpha Editor"));
    QCOMPARE(row.genericName, QStringLiteral("Text Editor"));
    QCOMPARE(row.comment, QStringLiteral("Edit notes"));
    QCOMPARE(row.iconName, QStringLiteral("alpha-symbolic"));
    QVERIFY(row.hasActions);
    QCOMPARE(row.matchClass, QStringLiteral("exact-name"));
    QCOMPARE(row.matchField, QStringLiteral("name"));
    QCOMPARE(reply.arguments().at(1).toULongLong(), catalogGeneration);
  }

  void duplicateIdsAndCancellationAreScopedToTheSender() {
    catalog_.blockWorkerSnapshots();
    QDBusPendingCallWatcher original(
        clientA_.asyncCall(queryRequest(QStringLiteral("sender-owned")), 5000));
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 1, 3000);
    QVERIFY(!original.isFinished());

    auto duplicate =
        methodCall(clientA_, QStringLiteral("QueryApplications"),
                   queryRequest(QStringLiteral("sender-owned")).arguments());
    QCOMPARE(duplicate.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(duplicate.errorName(), requestAlreadyActiveError);

    const auto foreignCancel =
        launcherCall(clientB_, QStringLiteral("CancelQuery"),
                     {QStringLiteral("sender-owned")});
    QCOMPARE(foreignCancel.type(), QDBusMessage::ReplyMessage);
    QVERIFY(!original.isFinished());

    QElapsedTimer cancellationTimer;
    cancellationTimer.start();
    const auto ownerCancel =
        launcherCall(clientA_, QStringLiteral("CancelQuery"),
                     {QStringLiteral("sender-owned")});
    QCOMPARE(ownerCancel.type(), QDBusMessage::ReplyMessage);
    QVERIFY(waitForFinished(original));
    const auto cancellationMilliseconds = cancellationTimer.elapsed();
    QVERIFY2(cancellationMilliseconds < 100,
             qPrintable(
                 QStringLiteral(
                     "Cancellation took %1 ms; accepted bound is under 100 ms.")
                     .arg(cancellationMilliseconds)));
    QCOMPARE(original.reply().type(), QDBusMessage::ErrorMessage);
    QCOMPARE(original.reply().errorName(), requestCanceledError);

    catalog_.releaseWorkerSnapshots();
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 0, 3000);
  }

  void canceledQueriesRetainPhysicalWorkerReservations() {
    catalog_.blockWorkerSnapshots();
    QDBusPendingCallWatcher first(
        clientA_.asyncCall(queryRequest(QStringLiteral("quota-first")), 5000));
    QDBusPendingCallWatcher second(
        clientA_.asyncCall(queryRequest(QStringLiteral("quota-second")), 5000));
    QDBusPendingCallWatcher third(
        clientA_.asyncCall(queryRequest(QStringLiteral("quota-third")), 5000));
    QDBusPendingCallWatcher fourth(
        clientA_.asyncCall(queryRequest(QStringLiteral("quota-fourth")), 5000));
    const QList<QDBusPendingCallWatcher *> pending{
        &first,
        &second,
        &third,
        &fourth,
    };
    const QStringList requestIds{
        QStringLiteral("quota-first"),
        QStringLiteral("quota-second"),
        QStringLiteral("quota-third"),
        QStringLiteral("quota-fourth"),
    };

    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 2, 3000);
    for (const auto &requestId : requestIds) {
      const auto canceled =
          launcherCall(clientA_, QStringLiteral("CancelQuery"), {requestId});
      QCOMPARE(canceled.type(), QDBusMessage::ReplyMessage);
    }
    for (auto *watcher : pending) {
      QVERIFY(waitForFinished(*watcher));
      QCOMPARE(watcher->reply().type(), QDBusMessage::ErrorMessage);
      QCOMPARE(watcher->reply().errorName(), requestCanceledError);
    }

    QDBusPendingCallWatcher saturated(clientA_.asyncCall(
        queryRequest(QStringLiteral("quota-saturated")), 5000));
    QVERIFY(waitForFinished(saturated, 1000));
    QCOMPARE(saturated.reply().type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.reply().errorName(), tooManyRequestsError);

    catalog_.releaseWorkerSnapshots();
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 0, 3000);

    QDBusPendingCallWatcher recovered(clientA_.asyncCall(
        queryRequest(QStringLiteral("quota-recovered")), 5000));
    QVERIFY(waitForFinished(recovered));
    QCOMPARE(recovered.reply().type(), QDBusMessage::ReplyMessage);
    QCOMPARE(recovered.reply().arguments().at(1).toULongLong(),
             catalogGeneration);
  }

  void globalQueryQuotaIsSharedAcrossDistinctCallersUntilRetirement() {
    ScopedBusConnections callers;
    QVector<QDBusConnection> connections;
    connections.reserve(17);
    for (int index = 0; index < 17; ++index) {
      const auto connection = callers.add(
          QStringLiteral("hyprshelld-launchd-global-quota-%1").arg(index));
      QVERIFY2(connection.isConnected(),
               qPrintable(connection.lastError().message()));
      connections.append(connection);
    }

    catalog_.blockWorkerSnapshots();
    std::vector<std::unique_ptr<QDBusPendingCallWatcher>> admitted;
    admitted.reserve(16);
    for (int index = 0; index < 16; ++index) {
      const auto requestId = QStringLiteral("global-quota-%1").arg(index);
      admitted.push_back(std::make_unique<QDBusPendingCallWatcher>(
          connections.at(index).asyncCall(queryRequest(requestId), 5000)));

      // Same-connection message ordering makes the duplicate reply an
      // acknowledgement that this caller's physical work was reserved.
      const auto duplicate = launcherCall(connections.at(index),
                                          QStringLiteral("QueryApplications"),
                                          queryRequest(requestId).arguments());
      QCOMPARE(duplicate.type(), QDBusMessage::ErrorMessage);
      QCOMPARE(duplicate.errorName(), requestAlreadyActiveError);
    }
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 2, 3000);

    auto saturated = launcherCall(
        connections.last(), QStringLiteral("QueryApplications"),
        queryRequest(QStringLiteral("global-quota-16")).arguments());
    QCOMPARE(saturated.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.errorName(), tooManyRequestsError);

    for (int index = 0; index < 16; ++index) {
      const auto canceled =
          launcherCall(connections.at(index), QStringLiteral("CancelQuery"),
                       {QStringLiteral("global-quota-%1").arg(index)});
      QCOMPARE(canceled.type(), QDBusMessage::ReplyMessage);
      QVERIFY(waitForFinished(*admitted.at(index)));
      QCOMPARE(
          admitted.at(static_cast<std::size_t>(index))->reply().errorName(),
          requestCanceledError);
    }

    // Cancellation retires the public request but intentionally retains
    // its bounded physical-work reservation until the worker finishes.
    saturated = launcherCall(
        connections.last(), QStringLiteral("QueryApplications"),
        queryRequest(QStringLiteral("global-quota-16")).arguments());
    QCOMPARE(saturated.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.errorName(), tooManyRequestsError);

    catalog_.releaseWorkerSnapshots();
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 0, 3000);

    QDBusMessage recovered;
    for (int attempt = 0; attempt < 50; ++attempt) {
      recovered = launcherCall(
          connections.last(), QStringLiteral("QueryApplications"),
          queryRequest(QStringLiteral("global-quota-recovered")).arguments());
      if (recovered.type() == QDBusMessage::ReplyMessage)
        break;
      QCOMPARE(recovered.errorName(), tooManyRequestsError);
      QTest::qWait(10);
    }
    QCOMPARE(recovered.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(recovered.arguments().at(1).toULongLong(), catalogGeneration);
  }

  void activationQuotaRecoversAfterPhysicalWorkRetires() {
    activation_.blockActivations();
    std::vector<std::unique_ptr<QDBusPendingCallWatcher>> admitted;
    admitted.reserve(8);
    for (int index = 0; index < 8; ++index) {
      admitted.push_back(std::make_unique<QDBusPendingCallWatcher>(
          clientA_.asyncCall(activationRequest(), 5000)));
    }

    const auto saturated = launcherCall(clientA_, QStringLiteral("Activate"),
                                        activationRequest().arguments());
    QCOMPARE(saturated.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.errorName(), tooManyRequestsError);
    QTRY_COMPARE_WITH_TIMEOUT(activation_.waitingActivations(), 2, 3000);

    activation_.releaseActivations();
    QVERIFY(waitForFinished(*admitted.front()));
    QCOMPARE(admitted.front()->reply().type(), QDBusMessage::ReplyMessage);

    const auto recovered = launcherCall(clientA_, QStringLiteral("Activate"),
                                        activationRequest().arguments());
    QCOMPARE(recovered.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(recovered.arguments().first().toString(),
             QStringLiteral("accepted"));
    for (const auto &watcher : admitted) {
      QVERIFY(waitForFinished(*watcher));
      QCOMPARE(watcher->reply().type(), QDBusMessage::ReplyMessage);
    }
    QCOMPARE(activation_.calls().size(), 9);
  }

  void activationReturnsEveryClosedStatusWithoutDiagnostics() {
    struct BackendCase final {
      ApplicationActivationStatus status;
      const char *wireStatus;
    };
    const BackendCase backendCases[]{
        {ApplicationActivationStatus::Accepted, "accepted"},
        {
            ApplicationActivationStatus::TerminalUnavailable,
            "terminal-unavailable",
        },
        {
            ApplicationActivationStatus::ActivationContextUnavailable,
            "activation-context-unavailable",
        },
        {
            ApplicationActivationStatus::LaunchRejected,
            "launch-rejected",
        },
    };

    for (const auto &testCase : backendCases) {
      activation_.setResult(testCase.status, privateDiagnostic);
      const auto reply =
          launcherCall(clientA_, QStringLiteral("Activate"),
                       {
                           QVariant::fromValue<qulonglong>(catalogGeneration),
                           QStringLiteral("org.example.Alpha.desktop"),
                           QString(),
                           QStringLiteral("wayland-activation-token"),
                       });
      QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
      QCOMPARE(reply.arguments().size(), 1);
      QCOMPARE(reply.arguments().first().toString(),
               QString::fromLatin1(testCase.wireStatus));
      QVERIFY(
          !reply.arguments().first().toString().contains(privateDiagnostic));
      QVERIFY(!reply.errorMessage().contains(privateDiagnostic));
    }

    auto reply =
        launcherCall(clientA_, QStringLiteral("Activate"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration - 1),
                         QStringLiteral("org.example.Alpha.desktop"),
                         QString(),
                         QString(),
                     });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().first().toString(),
             QStringLiteral("stale-catalog"));

    reply = launcherCall(clientA_, QStringLiteral("Activate"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Unknown.desktop"),
                             QString(),
                             QString(),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().first().toString(),
             QStringLiteral("entry-unavailable"));

    reply = launcherCall(clientA_, QStringLiteral("Activate"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Alpha.desktop"),
                             QStringLiteral("unknown-action"),
                             QString(),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().first().toString(),
             QStringLiteral("action-unavailable"));

    catalog_.setSnapshot({});
    reply = launcherCall(clientA_, QStringLiteral("Activate"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Alpha.desktop"),
                             QString(),
                             QString(),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().first().toString(),
             QStringLiteral("catalog-unavailable"));
    catalog_.setSnapshot(fixture_);

    activation_.setResult(ApplicationActivationStatus::Accepted);
    reply = launcherCall(clientA_, QStringLiteral("Activate"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Alpha.desktop"),
                             QStringLiteral("new-window"),
                             QStringLiteral("typed-token"),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().first().toString(), QStringLiteral("accepted"));
    const auto calls = activation_.calls();
    QCOMPARE(calls.size(), 5);
    QCOMPARE(calls.last().desktopId(),
             QStringLiteral("org.example.Alpha.desktop"));
    QVERIFY(calls.last().actionId().has_value());
    QCOMPARE(*calls.last().actionId(), QStringLiteral("new-window"));
    QCOMPARE(calls.last().activationToken(), QStringLiteral("typed-token"));
  }

  void refreshUsesOneDelayedClosedReply() {
    service_->setCatalogRefreshRequester(
        [service = service_.get()](
            LauncherService::CatalogRefreshCompletion completion) {
          QTimer::singleShot(
              0, service, [completion = std::move(completion)]() mutable {
                completion(QStringLiteral("degraded"), catalogGeneration,
                           QStringLiteral("source-unavailable"));
              });
          return true;
        });

    const auto reply = launcherCall(clientA_, QStringLiteral("RefreshCatalog"));
    QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(reply.arguments().size(), 3);
    QCOMPARE(reply.arguments().at(0).toString(), QStringLiteral("degraded"));
    QCOMPARE(reply.arguments().at(1).toULongLong(), catalogGeneration);
    QCOMPARE(reply.arguments().at(2).toString(),
             QStringLiteral("source-unavailable"));
  }

  void refreshQuotaRecoversAfterCompletion() {
    int acceptedCount = 0;
    service_->setCatalogRefreshRequester(
        [this,
         &acceptedCount](LauncherService::CatalogRefreshCompletion completion) {
          ++acceptedCount;
          pendingRefreshCompletions_.append(std::move(completion));
          return true;
        });

    std::vector<std::unique_ptr<QDBusPendingCallWatcher>> admitted;
    admitted.reserve(8);
    for (int index = 0; index < 8; ++index) {
      auto request =
          QDBusMessage::createMethodCall(serviceName, objectPath, interfaceName,
                                         QStringLiteral("RefreshCatalog"));
      admitted.push_back(std::make_unique<QDBusPendingCallWatcher>(
          clientA_.asyncCall(request, 5000)));
      QTRY_COMPARE_WITH_TIMEOUT(acceptedCount, index + 1, 3000);
    }

    const auto saturated =
        launcherCall(clientA_, QStringLiteral("RefreshCatalog"));
    QCOMPARE(saturated.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.errorName(), tooManyRequestsError);
    QCOMPARE(acceptedCount, 8);

    auto firstCompletion = pendingRefreshCompletions_.takeFirst();
    firstCompletion(QStringLiteral("ready"), catalogGeneration,
                    QStringLiteral("none"));
    QVERIFY(waitForFinished(*admitted.front()));
    QCOMPARE(admitted.front()->reply().type(), QDBusMessage::ReplyMessage);

    auto recoveryRequest =
        QDBusMessage::createMethodCall(serviceName, objectPath, interfaceName,
                                       QStringLiteral("RefreshCatalog"));
    QDBusPendingCallWatcher recovered(
        clientA_.asyncCall(recoveryRequest, 5000));
    QTRY_COMPARE_WITH_TIMEOUT(acceptedCount, 9, 3000);

    while (!pendingRefreshCompletions_.isEmpty()) {
      auto completion = pendingRefreshCompletions_.takeFirst();
      completion(QStringLiteral("ready"), catalogGeneration,
                 QStringLiteral("none"));
    }
    for (const auto &watcher : admitted) {
      QVERIFY(waitForFinished(*watcher));
      QCOMPARE(watcher->reply().type(), QDBusMessage::ReplyMessage);
    }
    QVERIFY(waitForFinished(recovered));
    QCOMPARE(recovered.reply().type(), QDBusMessage::ReplyMessage);
  }

  void rejectsRequestsOutsideEveryPublicBound() {
    auto reply =
        launcherCall(clientA_, QStringLiteral("ListApplications"),
                     {
                         QVariant::fromValue<qulonglong>(catalogGeneration),
                         QStringLiteral("all"),
                         65536U,
                         1U,
                     });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);

    reply = launcherCall(clientA_, QStringLiteral("ListApplications"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("all"),
                             0U,
                             65U,
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);

    reply = launcherCall(clientA_, QStringLiteral("QueryApplications"),
                         {
                             QString(129, QLatin1Char('r')),
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("alpha"),
                             QStringLiteral("all"),
                             1U,
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);

    reply = launcherCall(clientA_, QStringLiteral("QueryApplications"),
                         {
                             QStringLiteral("blank-query"),
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("   "),
                             QStringLiteral("all"),
                             1U,
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);

    reply = launcherCall(clientA_, QStringLiteral("ListActions"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QString(513, QLatin1Char('d')),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);

    reply = launcherCall(clientA_, QStringLiteral("Activate"),
                         {
                             QVariant::fromValue<qulonglong>(catalogGeneration),
                             QStringLiteral("org.example.Alpha.desktop"),
                             QString(),
                             QString(4097, QLatin1Char('t')),
                         });
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);
  }

  // Keep this last: it intentionally advances the public Favorites
  // generation after an activation has crossed the side-effect boundary.
  void completedActivationIsNeverRelabeledStaleAfterItsSideEffect() {
    activation_.blockActivations();
    QDBusPendingCallWatcher pending(
        clientA_.asyncCall(activationRequest(), 5000));
    QTRY_COMPARE_WITH_TIMEOUT(activation_.waitingActivations(), 1, 3000);

    const auto admittedGeneration = service_->catalogGeneration();
    QVERIFY(service_->replaceFavoriteDesktopIds({
        QStringLiteral("org.example.Alpha.desktop"),
        QStringLiteral("org.example.Beta.desktop"),
    }));
    QCOMPARE(service_->catalogGeneration(), admittedGeneration + 1);

    activation_.releaseActivations();
    QVERIFY(waitForFinished(pending));
    QCOMPARE(pending.reply().type(), QDBusMessage::ReplyMessage);
    QCOMPARE(pending.reply().arguments().first().toString(),
             QStringLiteral("accepted"));
    QCOMPARE(activation_.calls().size(), 1);
  }

private:
  FakeCatalog catalog_;
  FakeActivation activation_;
  std::shared_ptr<const ApplicationCatalogSnapshot> fixture_;
  std::unique_ptr<LauncherCore> core_;
  std::unique_ptr<LauncherService> service_;
  std::unique_ptr<Launcher1Adaptor> adaptor_;
  QDBusConnection serviceBus_{QStringLiteral("launchd-test-service")};
  QDBusConnection clientA_{QStringLiteral("launchd-test-client-a")};
  QDBusConnection clientB_{QStringLiteral("launchd-test-client-b")};
  QVector<LauncherService::CatalogRefreshCompletion> pendingRefreshCompletions_;
};

QTEST_GUILESS_MAIN(LaunchdDbusTest)

#include "launchd_dbus_test.moc"
