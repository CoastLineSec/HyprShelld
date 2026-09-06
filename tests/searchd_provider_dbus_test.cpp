#include "search1_adaptor.h"
#include "searchd/application_record.h"
#include "searchd/launcher_core.h"
#include "searchd/search1_dbus_types.h"
#include "searchd/search_service.h"
#include "searchd/search_settings_opener.h"
#include "searchd/search_uri_opener.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QWaitCondition>
#include <QtTest>

#include <array>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

using namespace HyprShelld;
using namespace HyprShelld::Searchd;

namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Search1");
const QString resultUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.ResultUnavailable");
const QString invalidRequestError =
    QStringLiteral("org.hyprshelld.Search1.Error.InvalidRequest");
const QString requestCanceledError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled");
const QString tooManyRequestsError =
    QStringLiteral("org.hyprshelld.Search1.Error.TooManyRequests");
const QString catalogUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.CatalogUnavailable");

[[nodiscard]] ApplicationRecord application() {
  ApplicationRecordData data;
  data.desktopId = QStringLiteral("org.example.Searchd.desktop");
  data.name = QStringLiteral("Searchd Fixture");
  data.freedesktopCategories = {QStringLiteral("Utility")};
  return ApplicationRecord(std::move(data));
}

class BlockingCatalog final : public ApplicationCatalogSource {
public:
  BlockingCatalog() {
    auto snapshot = ApplicationCatalogSnapshot::create(77, {application()});
    Q_ASSERT(snapshot.has_value());
    snapshot_ = std::make_shared<ApplicationCatalogSnapshot>(
        std::move(snapshot.value()));
  }

  void blockWorkerSnapshots() {
    const QMutexLocker lock(&mutex_);
    block_ = true;
  }

  void releaseWorkerSnapshots() {
    const QMutexLocker lock(&mutex_);
    block_ = false;
    released_.wakeAll();
  }

  [[nodiscard]] int waitingWorkers() const {
    const QMutexLocker lock(&mutex_);
    return waitingWorkers_;
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    QMutexLocker lock(&mutex_);
    if (block_ &&
        QThread::currentThread() != QCoreApplication::instance()->thread()) {
      ++waitingWorkers_;
      while (block_)
        released_.wait(&mutex_);
      --waitingWorkers_;
    }
    return snapshot_;
  }

private:
  mutable QMutex mutex_;
  mutable QWaitCondition released_;
  mutable int waitingWorkers_ = 0;
  bool block_ = false;
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class QueryWorkerGate final {
public:
  void block(const QString &provider, const bool honorCancellation = true) {
    const QMutexLocker lock(&mutex_);
    blocked_.insert(provider);
    if (honorCancellation)
      cancellationAware_.insert(provider);
    else
      cancellationAware_.remove(provider);
  }

  void release(const QString &provider) {
    const QMutexLocker lock(&mutex_);
    blocked_.remove(provider);
    cancellationAware_.remove(provider);
    released_.wakeAll();
  }

  void releaseAll() {
    const QMutexLocker lock(&mutex_);
    blocked_.clear();
    cancellationAware_.clear();
    released_.wakeAll();
  }

  void beforeQuery(const QString &provider,
                   const std::stop_token cancellation) {
    QMutexLocker lock(&mutex_);
    workerThreads_[provider] = QThread::currentThread();
    if (!blocked_.contains(provider))
      return;
    ++waiting_[provider];
    while (blocked_.contains(provider) &&
           (!cancellationAware_.contains(provider) ||
            !cancellation.stop_requested())) {
      released_.wait(&mutex_, 10);
    }
    if (--waiting_[provider] == 0)
      waiting_.remove(provider);
  }

  [[nodiscard]] int waiting(const QString &provider) const {
    const QMutexLocker lock(&mutex_);
    return waiting_.value(provider);
  }

  [[nodiscard]] int totalWaiting() const {
    const QMutexLocker lock(&mutex_);
    int result = 0;
    for (const auto count : waiting_)
      result += count;
    return result;
  }

  [[nodiscard]] QThread *workerThread(const QString &provider) const {
    const QMutexLocker lock(&mutex_);
    return workerThreads_.value(provider);
  }

private:
  mutable QMutex mutex_;
  QWaitCondition released_;
  QSet<QString> blocked_;
  QSet<QString> cancellationAware_;
  QHash<QString, int> waiting_;
  QHash<QString, QThread *> workerThreads_;
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  QueryWorkerGate *gate = nullptr;
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    if (gate)
      gate->beforeQuery(QStringLiteral("applications"), {});
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

class RecordingUriOpener final : public SearchUriOpener {
public:
  QueryWorkerGate *gate = nullptr;
  struct Call final {
    QString action;
    QUrl uri;
    QThread *thread = nullptr;
  };

  SearchUriOpenStatus open(const QUrl &uri) override {
    if (gate)
      gate->beforeQuery(uri.scheme() == QStringLiteral("https")
                            ? QStringLiteral("web") : QStringLiteral("filesystem"), {});
    const QMutexLocker lock(&mutex_);
    calls_.append({QStringLiteral("open"), uri, QThread::currentThread()});
    return SearchUriOpenStatus::Accepted;
  }

  SearchUriOpenStatus reveal(const QUrl &uri) override {
    if (gate)
      gate->beforeQuery(QStringLiteral("filesystem"), {});
    const QMutexLocker lock(&mutex_);
    calls_.append({QStringLiteral("reveal"), uri, QThread::currentThread()});
    return SearchUriOpenStatus::Accepted;
  }

  [[nodiscard]] QVector<Call> calls() const {
    const QMutexLocker lock(&mutex_);
    return calls_;
  }

  void clear() {
    const QMutexLocker lock(&mutex_);
    calls_.clear();
  }

private:
  mutable QMutex mutex_;
  QVector<Call> calls_;
};

class RecordingSettingsOpener final : public SearchSettingsOpener {
public:
  QueryWorkerGate *gate = nullptr;
  struct Call final {
    QString routeId;
    QString anchorId;
    QThread *thread = nullptr;
  };

  [[nodiscard]] SearchSettingsOpenStatus
  open(const QString &routeId, const QString &anchorId) override {
    if (gate)
      gate->beforeQuery(QStringLiteral("settings"), {});
    const QMutexLocker lock(&mutex_);
    calls_.append({routeId, anchorId, QThread::currentThread()});
    return SearchSettingsOpenStatus::Accepted;
  }

  [[nodiscard]] QVector<Call> calls() const {
    const QMutexLocker lock(&mutex_);
    return calls_;
  }

  void clear() {
    const QMutexLocker lock(&mutex_);
    calls_.clear();
  }

private:
  mutable QMutex mutex_;
  QVector<Call> calls_;
};

[[nodiscard]] bool writeFile(const QString &path,
                             const QByteArray &contents = "fixture") {
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QFile file(path);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
         file.write(contents) == contents.size();
}

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto encoded = QFile::encodeName(path);
  return std::filesystem::path(encoded.constData());
}

[[nodiscard]] QDBusMessage request(const QString &method,
                                   const QVariantList &arguments = {}) {
  auto message = QDBusMessage::createMethodCall(serviceName, objectPath,
                                                interfaceName, method);
  message.setArguments(arguments);
  return message;
}

[[nodiscard]] QDBusMessage call(const QDBusConnection &connection,
                                const QString &method,
                                const QVariantList &arguments = {}) {
  QDBusPendingCallWatcher watcher(
      connection.asyncCall(request(method, arguments), 5000));
  QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
  if (!watcher.isFinished())
    static_cast<void>(finished.wait(6000));
  return watcher.reply();
}

[[nodiscard]] bool waitForFinished(QDBusPendingCallWatcher &watcher,
                                   const int timeout = 6000) {
  if (watcher.isFinished())
    return true;
  QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
  return watcher.isFinished() || finished.wait(timeout);
}

[[nodiscard]] QDBusMessage filesystemQuery(const QString &requestId,
                                           const qulonglong generation,
                                           const QString &kind,
                                           const QString &queryText) {
  return request(QStringLiteral("QueryFilesystem"),
                 {requestId, QVariant::fromValue<qulonglong>(generation), kind,
                  queryText, 8U});
}

[[nodiscard]] QDBusMessage applicationQuery(const QString &requestId) {
  return request(QStringLiteral("QueryApplications"),
                 {requestId, QVariant::fromValue<qulonglong>(77),
                  QStringLiteral("Searchd"), QStringLiteral("all"), 8U});
}

struct FilesystemState final {
  QString status;
  qulonglong revision = 0;
  qulonglong generation = 0;
};

[[nodiscard]] FilesystemState
filesystemState(const QDBusConnection &connection) {
  const auto reply =
      call(connection, QStringLiteral("GetFilesystemIndexState"));
  if (reply.type() != QDBusMessage::ReplyMessage ||
      reply.arguments().size() != 12) {
    return {};
  }
  return {
      .status = reply.arguments().at(0).toString(),
      .revision = reply.arguments().at(1).toULongLong(),
      .generation = reply.arguments().at(2).toULongLong(),
  };
}

[[nodiscard]] bool usable(const FilesystemState &state) {
  return (state.status == QStringLiteral("ready") ||
          state.status == QStringLiteral("changes-delayed") ||
          state.status == QStringLiteral("partial")) &&
         state.generation != 0;
}

} // namespace

class SearchdProviderDbusTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    temporary_ = std::make_unique<QTemporaryDir>();
    QVERIFY(temporary_->isValid());
    root_ = temporary_->filePath(QStringLiteral("root"));
    database_ = temporary_->filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root_ + QStringLiteral("/Documents/Remote Notes.txt")));
    QVERIFY(QDir().mkpath(root_ + QStringLiteral("/Remote Folder")));

    serviceBus_ = QDBusConnection::sessionBus();
    QVERIFY2(serviceBus_.isConnected(),
             qPrintable(serviceBus_.lastError().message()));
    activation_.gate = &activationGate_;
    opener_.gate = &activationGate_;
    settingsOpener_.gate = &activationGate_;
    core_ = std::make_unique<LauncherCore>(catalog_, activation_);
    SearchServiceRuntimeLimits limits{
        .filesystemCapabilityLifetimeMilliseconds = 180,
        .settingsCapabilityLifetimeMilliseconds = 180,
    };
    limits.queryWorkerHook = [this](const QString &provider,
                                    const std::stop_token cancellation) {
      queryGate_.beforeQuery(provider, cancellation);
    };
    service_ = std::make_unique<SearchService>(*core_, serviceBus_,
                                               QStringList{}, limits);
    service_->setUriOpener(&opener_);
    service_->setSettingsOpener(&settingsOpener_);
    QVERIFY(service_->setFilesystemDatabasePath(nativePath(database_)));
    QVERIFY(applyBaseConfiguration());
    QTRY_VERIFY_WITH_TIMEOUT(usable(directState()), 10000);

    adaptor_ = std::make_unique<Search1Adaptor>(service_.get());
    QVERIFY2(serviceBus_.registerObject(objectPath, service_.get(),
                                        QDBusConnection::ExportAdaptors),
             qPrintable(serviceBus_.lastError().message()));
    QVERIFY2(serviceBus_.registerService(serviceName),
             qPrintable(serviceBus_.lastError().message()));

    clientA_ = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus,
        QStringLiteral("searchd-provider-dbus-client-a"));
    clientB_ = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus,
        QStringLiteral("searchd-provider-dbus-client-b"));
    QVERIFY(clientA_.isConnected());
    QVERIFY(clientB_.isConnected());
    QVERIFY(clientA_.baseService() != clientB_.baseService());
  }

  void cleanup() {
    activationGate_.releaseAll();
    QTRY_COMPARE_WITH_TIMEOUT(activationGate_.totalWaiting(), 0, 3000);
    queryGate_.releaseAll();
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.totalWaiting(), 0, 3000);
    catalog_.releaseWorkerSnapshots();
    QTRY_COMPARE_WITH_TIMEOUT(catalog_.waitingWorkers(), 0, 3000);
    opener_.clear();
    settingsOpener_.clear();
    QVERIFY(applyBaseConfiguration());
    QTRY_VERIFY_WITH_TIMEOUT(usable(directState()), 10000);
  }

  void cleanupTestCase() {
    activationGate_.releaseAll();
    queryGate_.releaseAll();
    catalog_.releaseWorkerSnapshots();
    serviceBus_.unregisterService(serviceName);
    serviceBus_.unregisterObject(objectPath);
    adaptor_.reset();
    service_.reset();
    core_.reset();
    QDBusConnection::disconnectFromBus(
        QStringLiteral("searchd-provider-dbus-client-a"));
    QDBusConnection::disconnectFromBus(
        QStringLiteral("searchd-provider-dbus-client-b"));
    temporary_.reset();
  }

  void blockedActionsDoNotStarveOtherProviders_data() {
    QTest::addColumn<QString>("blockedProvider");
    for (const auto &provider : {"applications", "filesystem", "settings", "web"})
      QTest::newRow(provider) << QString::fromLatin1(provider);
  }

  void blockedActionsDoNotStarveOtherProviders() {
    QFETCH(QString, blockedProvider);
    const auto state = filesystemState(clientA_);
    QVERIFY(usable(state));
    const auto files = call(clientA_, QStringLiteral("QueryFilesystem"),
                            {QStringLiteral("action-isolation-files"),
                             QVariant::fromValue<qulonglong>(state.generation),
                             QStringLiteral("file"), QStringLiteral("Remote"), 8U});
    QCOMPARE(files.type(), QDBusMessage::ReplyMessage);
    const auto fileRows = qdbus_cast<Search1::FilesystemResultRows>(files.arguments().first());
    QVERIFY(!fileRows.isEmpty());
    const auto settings = call(clientA_, QStringLiteral("QuerySettings"),
                               {QStringLiteral("action-isolation-settings"),
                                QStringLiteral("Rendering Options"), 8U});
    QCOMPARE(settings.type(), QDBusMessage::ReplyMessage);
    const auto settingRows = qdbus_cast<Search1::SettingsResultRows>(settings.arguments().first());
    QVERIFY(!settingRows.isEmpty());
    const QMap<QString, QDBusMessage> actions{
        {QStringLiteral("applications"), request(QStringLiteral("ActivateApplication"),
             {QVariant::fromValue<qulonglong>(service_->catalogGeneration()),
              application().desktopId(), QString{}, QString{}})},
        {QStringLiteral("filesystem"), request(QStringLiteral("ActivateFilesystemResult"),
             {QStringLiteral("action-isolation-files"), fileRows.first().resultId,
              QVariant::fromValue<qulonglong>(state.generation), QStringLiteral("open")})},
        {QStringLiteral("settings"), request(QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("action-isolation-settings"), settingRows.first().resultId})},
        {QStringLiteral("web"), request(QStringLiteral("ActivateWebSearch"),
             {QStringLiteral("duckduckgo"), QStringLiteral("local fixture")})},
    };
    // This fixture deliberately expires result capabilities quickly. Refresh
    // them before each independent action rather than testing scheduler speed.
    const auto freshAction = [&](const QString &provider) -> QDBusMessage {
      if (provider == QStringLiteral("filesystem")) {
        const auto reply = call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("action-isolation-files"),
              QVariant::fromValue<qulonglong>(state.generation),
              QStringLiteral("file"), QStringLiteral("Remote"), 8U});
        if (reply.type() != QDBusMessage::ReplyMessage)
          return {};
        const auto rows = qdbus_cast<Search1::FilesystemResultRows>(reply.arguments().first());
        if (rows.isEmpty())
          return {};
        return request(QStringLiteral("ActivateFilesystemResult"),
             {QStringLiteral("action-isolation-files"), rows.first().resultId,
              QVariant::fromValue<qulonglong>(state.generation), QStringLiteral("open")});
      }
      if (provider == QStringLiteral("settings")) {
        const auto reply = call(clientA_, QStringLiteral("QuerySettings"),
             {QStringLiteral("action-isolation-settings"),
              QStringLiteral("Rendering Options"), 8U});
        if (reply.type() != QDBusMessage::ReplyMessage)
          return {};
        const auto rows = qdbus_cast<Search1::SettingsResultRows>(reply.arguments().first());
        if (rows.isEmpty())
          return {};
        return request(QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("action-isolation-settings"), rows.first().resultId});
      }
      return actions.value(provider);
    };
    activationGate_.block(blockedProvider);
    std::vector<std::unique_ptr<QDBusPendingCallWatcher>> pending;
    for (int index = 0; index < 8; ++index)
      pending.push_back(std::make_unique<QDBusPendingCallWatcher>(
          clientA_.asyncCall(actions.value(blockedProvider), 5000)));
    QDBusPendingCallWatcher saturated(clientA_.asyncCall(actions.value(blockedProvider), 5000));
    QVERIFY(waitForFinished(saturated, 1000));
    QCOMPARE(saturated.reply().type(), QDBusMessage::ErrorMessage);
    QCOMPARE(saturated.reply().errorName(), tooManyRequestsError);
    QTRY_COMPARE_WITH_TIMEOUT(activationGate_.waiting(blockedProvider), 2, 1000);

    for (auto it = actions.cbegin(); it != actions.cend(); ++it) {
      if (it.key() == blockedProvider)
        continue;
      const auto nextAction = freshAction(it.key());
      QCOMPARE(nextAction.type(), QDBusMessage::MethodCallMessage);
      QDBusPendingCallWatcher other(clientA_.asyncCall(nextAction, 5000));
      QVERIFY2(waitForFinished(other, 1000), qPrintable(it.key()));
      QCOMPARE(other.reply().type(), QDBusMessage::ReplyMessage);
      QCOMPARE(other.reply().arguments().first().toString(),
               it.key() == QStringLiteral("applications")
                   ? QStringLiteral("launch-rejected") : QStringLiteral("accepted"));
    }
    activationGate_.release(blockedProvider);
    for (const auto &watcher : pending) {
      QVERIFY(waitForFinished(*watcher));
      QCOMPARE(watcher->reply().type(), QDBusMessage::ReplyMessage);
    }
    const auto recoveredAction = freshAction(blockedProvider);
    QCOMPARE(recoveredAction.type(), QDBusMessage::MethodCallMessage);
    QDBusPendingCallWatcher recovered(clientA_.asyncCall(recoveredAction, 5000));
    QVERIFY(waitForFinished(recovered, 1000));
    QCOMPARE(recovered.reply().type(), QDBusMessage::ReplyMessage);
    QCOMPARE(recovered.reply().arguments().first().toString(),
             blockedProvider == QStringLiteral("applications")
                 ? QStringLiteral("launch-rejected") : QStringLiteral("accepted"));
  }

  void filesystemLifecycleProjectionAndRebuildAreTyped() {
    const auto state =
        call(clientA_, QStringLiteral("GetFilesystemIndexState"));
    QCOMPARE(state.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(state.arguments().size(), 12);
    QCOMPARE(state.arguments().at(0).toString(), QStringLiteral("ready"));
    QCOMPARE(state.arguments().at(1).toULongLong(), revision_);
    const auto generation = state.arguments().at(2).toULongLong();
    QVERIFY(generation > 0);
    const auto indexedFiles = state.arguments().at(3).toULongLong();
    const auto indexedFolders = state.arguments().at(4).toULongLong();
    QVERIFY(indexedFiles > 0);
    QVERIFY(indexedFolders > 0);
    QCOMPARE(state.arguments().at(5).toULongLong(), 0ULL);
    QCOMPARE(state.arguments().at(6).toULongLong(), 0ULL);
    QVERIFY(state.arguments().at(7).toULongLong() > 0);
    QVERIFY(state.arguments().at(8).toLongLong() > 0);
    const auto skipped =
        qdbus_cast<HyprShelld::Search1::FilesystemSkippedCounts>(
            state.arguments().at(9));
    QVERIFY(!skipped.isEmpty());
    const auto rootHealth =
        qdbus_cast<HyprShelld::Search1::FilesystemRootHealthRows>(
            state.arguments().at(10));
    QCOMPARE(rootHealth.size(), 1);
    QCOMPARE(rootHealth.first().configuredRootIndex, 0U);
    QCOMPARE(rootHealth.first().status, QStringLiteral("ready"));
    QCOMPARE(rootHealth.first().indexedFiles, indexedFiles);
    QCOMPARE(rootHealth.first().indexedFolders, indexedFolders);
    QVERIFY(rootHealth.first().watchedDirectories > 0);
    QCOMPARE(state.arguments().at(11).toString(), QStringLiteral("none"));

    const auto rebuild =
        call(clientA_, QStringLiteral("RebuildFilesystemIndex"));
    QCOMPARE(rebuild.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(rebuild.arguments().size(), 1);
    QCOMPARE(rebuild.arguments().first().toString(),
             QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(usable(filesystemState(clientA_)) &&
                                 filesystemState(clientA_).generation >
                                     generation,
                             10000);
  }

  void typedResultsAreOwnerBoundAndActivationRunsOffEventThread() {
    const auto current = filesystemState(clientA_);
    QVERIFY(usable(current));
    auto query =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("owner-bound"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote Notes"), 8U});
    QCOMPARE(query.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(query.arguments().size(), 3);
    const auto rows = qdbus_cast<HyprShelld::Search1::FilesystemResultRows>(
        query.arguments().at(0));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().kind, QStringLiteral("file"));
    QCOMPARE(rows.first().displayLocation,
             root_ + QStringLiteral("/Documents"));
    QVERIFY(!rows.first().resultId.contains(root_));

    const QVariantList actionArguments{
        QStringLiteral("owner-bound"), rows.first().resultId,
        QVariant::fromValue<qulonglong>(current.generation)};
    const auto foreign = call(clientB_, QStringLiteral("ListFilesystemActions"),
                              actionArguments);
    QCOMPARE(foreign.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(foreign.errorName(), resultUnavailableError);

    const auto actions = call(clientA_, QStringLiteral("ListFilesystemActions"),
                              actionArguments);
    QCOMPARE(actions.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(qdbus_cast<HyprShelld::Search1::FilesystemActionRows>(
                 actions.arguments().first()),
             HyprShelld::Search1::FilesystemActionRows({
                 {QStringLiteral("open"), QStringLiteral("Open")},
                 {QStringLiteral("reveal"), QStringLiteral("Show in Folder")},
             }));

    const auto injected =
        call(clientA_, QStringLiteral("ActivateFilesystemResult"),
             {QStringLiteral("owner-bound"), QStringLiteral("/etc/passwd"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("open")});
    QCOMPARE(injected.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(injected.arguments().first().toString(),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener_.calls().size(), 0);

    const auto badAction =
        call(clientA_, QStringLiteral("ActivateFilesystemResult"),
             {QStringLiteral("owner-bound"), rows.first().resultId,
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("../../run")});
    QCOMPARE(badAction.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(badAction.errorName(), invalidRequestError);

    const auto activated =
        call(clientA_, QStringLiteral("ActivateFilesystemResult"),
             {QStringLiteral("owner-bound"), rows.first().resultId,
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("open")});
    QCOMPARE(activated.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(activated.arguments().first().toString(),
             QStringLiteral("accepted"));
    QCOMPARE(opener_.calls().size(), 1);
    QCOMPARE(opener_.calls().first().uri.toLocalFile(),
             root_ + QStringLiteral("/Documents/Remote Notes.txt"));
    QVERIFY(opener_.calls().first().thread !=
            QCoreApplication::instance()->thread());
  }

  void blankFilesystemBrowseIsBoundedAndWhitespaceIsNotBrowse() {
    const auto current = filesystemState(clientA_);
    QVERIFY(usable(current));

    const auto browse =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("folder-browse"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("folder"), QString{}, 1U});
    QCOMPARE(browse.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(browse.arguments().size(), 3);
    const auto rows = qdbus_cast<HyprShelld::Search1::FilesystemResultRows>(
        browse.arguments().at(0));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().name, QStringLiteral("Documents"));
    QCOMPARE(rows.first().kind, QStringLiteral("folder"));
    QCOMPARE(rows.first().matchField, QStringLiteral("basename"));
    QCOMPARE(browse.arguments().at(1).toULongLong(), current.generation);
    QCOMPARE(browse.arguments().at(2).toString(), QStringLiteral("truncated"));

    const auto whitespace =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("not-a-browse"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("folder"), QStringLiteral("   "), 1U});
    QCOMPARE(whitespace.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(whitespace.errorName(), invalidRequestError);
  }

  void settingsResultsAreOpaqueOwnerBoundAndActivateOffThread() {
    const auto query = call(clientA_, QStringLiteral("QuerySettings"),
                            {QStringLiteral("settings-owner"),
                             QStringLiteral("Rendering Options"), 8U});
    QCOMPARE(query.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(query.arguments().size(), 1);
    const auto rows = qdbus_cast<HyprShelld::Search1::SettingsResultRows>(
        query.arguments().first());
    QVERIFY(!rows.isEmpty());
    const auto &first = rows.constFirst();
    QCOMPARE(first.title, QStringLiteral("Rendering Options"));
    QCOMPARE(first.matchClass, QStringLiteral("exact-title"));
    QCOMPARE(first.matchField, QStringLiteral("title"));

    for (const auto &row : rows) {
      const auto wire =
          QStringList{row.resultId, row.title,      row.subtitle,
                      row.iconName, row.matchClass, row.matchField}
              .join(QLatin1Char('\n'));
      QVERIFY(!wire.contains(QStringLiteral("settings.")));
      QVERIFY(!wire.contains(QStringLiteral("catalog-system-render")));
      QVERIFY(!wire.contains(QStringLiteral("Main.qml")));
      QVERIFY(!wire.contains(QStringLiteral("--route")));
      QVERIFY(!wire.contains(QStringLiteral("--anchor")));
      QVERIFY(!row.resultId.contains(QLatin1Char('/')));
    }

    const auto foreign =
        call(clientB_, QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("settings-owner"), first.resultId});
    QCOMPARE(foreign.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(foreign.arguments().first().toString(),
             QStringLiteral("result-unavailable"));

    const auto injected = call(
        clientA_, QStringLiteral("ActivateSettingsResult"),
        {QStringLiteral("settings-owner"), QStringLiteral("../../Main.qml")});
    QCOMPARE(injected.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(injected.arguments().first().toString(),
             QStringLiteral("result-unavailable"));

    const auto otherQuery =
        call(clientA_, QStringLiteral("QuerySettings"),
             {QStringLiteral("settings-other"), QStringLiteral("Bar"), 1U});
    QCOMPARE(otherQuery.type(), QDBusMessage::ReplyMessage);
    const auto otherRows = qdbus_cast<HyprShelld::Search1::SettingsResultRows>(
        otherQuery.arguments().first());
    QCOMPARE(otherRows.size(), 1);
    const auto substituted =
        call(clientA_, QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("settings-owner"), otherRows.first().resultId});
    QCOMPARE(substituted.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(substituted.arguments().first().toString(),
             QStringLiteral("result-unavailable"));
    QVERIFY(settingsOpener_.calls().isEmpty());

    const auto activated =
        call(clientA_, QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("settings-owner"), first.resultId});
    QCOMPARE(activated.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(activated.arguments().first().toString(),
             QStringLiteral("accepted"));
    const auto calls = settingsOpener_.calls();
    QCOMPARE(calls.size(), 1);
    QCOMPARE(calls.first().routeId,
             QStringLiteral("settings.hyprland.catalog.system.render"));
    QCOMPARE(calls.first().anchorId, QStringLiteral("catalog-system-render"));
    QVERIFY(calls.first().thread != QCoreApplication::instance()->thread());
  }

  void settingsCapabilitiesExpire() {
    const auto query =
        call(clientA_, QStringLiteral("QuerySettings"),
             {QStringLiteral("settings-expiry"), QStringLiteral("Bar"), 1U});
    QCOMPARE(query.type(), QDBusMessage::ReplyMessage);
    const auto rows = qdbus_cast<HyprShelld::Search1::SettingsResultRows>(
        query.arguments().first());
    QCOMPARE(rows.size(), 1);

    QTest::qWait(210);
    const auto expired =
        call(clientA_, QStringLiteral("ActivateSettingsResult"),
             {QStringLiteral("settings-expiry"), rows.first().resultId});
    QCOMPARE(expired.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(expired.arguments().first().toString(),
             QStringLiteral("result-unavailable"));
    QVERIFY(settingsOpener_.calls().isEmpty());
  }

  void settingsRequestsRejectMalformedBounds_data() {
    QTest::addColumn<QString>("method");
    QTest::addColumn<QVariantList>("arguments");

    QTest::newRow("query-empty-request")
        << QStringLiteral("QuerySettings")
        << QVariantList{QString{}, QStringLiteral("bar"), 1U};
    QTest::newRow("query-invalid-request")
        << QStringLiteral("QuerySettings")
        << QVariantList{QStringLiteral("bad/request"), QStringLiteral("bar"),
                        1U};
    QTest::newRow("query-long-text")
        << QStringLiteral("QuerySettings")
        << QVariantList{QStringLiteral("long-query"),
                        QString(257, QLatin1Char('x')), 1U};
    QTest::newRow("query-zero-limit")
        << QStringLiteral("QuerySettings")
        << QVariantList{QStringLiteral("zero-limit"), QStringLiteral("bar"),
                        0U};
    QTest::newRow("query-large-limit")
        << QStringLiteral("QuerySettings")
        << QVariantList{QStringLiteral("large-limit"), QStringLiteral("bar"),
                        65U};
    QTest::newRow("activate-empty-request")
        << QStringLiteral("ActivateSettingsResult")
        << QVariantList{QString{}, QStringLiteral("opaque")};
    QTest::newRow("activate-empty-result")
        << QStringLiteral("ActivateSettingsResult")
        << QVariantList{QStringLiteral("activation"), QString{}};
    QTest::newRow("activate-large-result")
        << QStringLiteral("ActivateSettingsResult")
        << QVariantList{QStringLiteral("activation"),
                        QString(129, QLatin1Char('x'))};
  }

  void settingsRequestsRejectMalformedBounds() {
    QFETCH(QString, method);
    QFETCH(QVariantList, arguments);
    const auto reply = call(clientA_, method, arguments);
    QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(reply.errorName(), invalidRequestError);
    QVERIFY(settingsOpener_.calls().isEmpty());
  }

  void capabilitiesExpireAndPolicyReplacementInvalidatesImmediately() {
    const auto current = filesystemState(clientA_);
    const auto query =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("expiry"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote Notes"), 8U});
    QCOMPARE(query.type(), QDBusMessage::ReplyMessage);
    const auto rows = qdbus_cast<HyprShelld::Search1::FilesystemResultRows>(
        query.arguments().first());
    QCOMPARE(rows.size(), 1);
    QTest::qWait(210);
    const auto expired =
        call(clientA_, QStringLiteral("ListFilesystemActions"),
             {QStringLiteral("expiry"), rows.first().resultId,
              QVariant::fromValue<qulonglong>(current.generation)});
    QCOMPARE(expired.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(expired.errorName(), resultUnavailableError);

    const auto replacementQuery =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("policy"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote Notes"), 8U});
    QCOMPARE(replacementQuery.type(), QDBusMessage::ReplyMessage);
    const auto replacementRows =
        qdbus_cast<HyprShelld::Search1::FilesystemResultRows>(
            replacementQuery.arguments().first());
    QCOMPARE(replacementRows.size(), 1);

    auto tightened = baseFilesystemConfig();
    tightened.roots.first().excludedRelativePathPrefixes = {
        QStringLiteral("Documents")};
    QVERIFY(service_->applySearchConfiguration(baseExperience(), tightened,
                                               ++revision_));
    QCOMPARE(directState().generation, 0ULL);
    const auto invalidated =
        call(clientA_, QStringLiteral("ListFilesystemActions"),
             {QStringLiteral("policy"), replacementRows.first().resultId,
              QVariant::fromValue<qulonglong>(current.generation)});
    QCOMPARE(invalidated.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(invalidated.errorName(), resultUnavailableError);
    QCOMPARE(opener_.calls().size(), 0);
  }

  void blockedApplicationsDoNotStarveFilesystemOrSettings() {
    const auto current = filesystemState(clientA_);
    queryGate_.block(QStringLiteral("applications"), false);

    QDBusPendingCallWatcher applicationA(clientA_.asyncCall(
        applicationQuery(QStringLiteral("isolated-application-a")), 5000));
    QDBusPendingCallWatcher applicationB(clientA_.asyncCall(
        applicationQuery(QStringLiteral("isolated-application-b")), 5000));
    QTRY_COMPARE_WITH_TIMEOUT(
        queryGate_.waiting(QStringLiteral("applications")), 2, 3000);
    QVERIFY(!applicationA.isFinished());
    QVERIFY(!applicationB.isFinished());
    QVERIFY(queryGate_.workerThread(QStringLiteral("applications")) !=
            QCoreApplication::instance()->thread());

    const auto file =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("isolated-file"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote"), 8U});
    QCOMPARE(file.type(), QDBusMessage::ReplyMessage);
    const auto settings =
        call(clientA_, QStringLiteral("QuerySettings"),
             {QStringLiteral("isolated-settings"), QStringLiteral("Bar"), 8U});
    QCOMPARE(settings.type(), QDBusMessage::ReplyMessage);
    QVERIFY(queryGate_.workerThread(QStringLiteral("filesystem")) !=
            QCoreApplication::instance()->thread());
    QVERIFY(queryGate_.workerThread(QStringLiteral("settings")) !=
            QCoreApplication::instance()->thread());
    QVERIFY(queryGate_.workerThread(QStringLiteral("filesystem")) !=
            queryGate_.workerThread(QStringLiteral("applications")));
    QVERIFY(queryGate_.workerThread(QStringLiteral("settings")) !=
            queryGate_.workerThread(QStringLiteral("applications")));

    for (const auto &requestId : {QStringLiteral("isolated-application-a"),
                                  QStringLiteral("isolated-application-b")}) {
      const auto cancel =
          call(clientA_, QStringLiteral("CancelQuery"), {requestId});
      QCOMPARE(cancel.type(), QDBusMessage::ReplyMessage);
    }
    QVERIFY(waitForFinished(applicationA));
    QVERIFY(waitForFinished(applicationB));
    QCOMPARE(applicationA.reply().errorName(), requestCanceledError);
    QCOMPARE(applicationB.reply().errorName(), requestCanceledError);
    QCOMPARE(queryGate_.waiting(QStringLiteral("applications")), 2);

    queryGate_.release(QStringLiteral("applications"));
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.totalWaiting(), 0, 3000);
  }

  void compactCancellationFansOutAcrossProvidersAndRetiresIndependently() {
    const auto current = filesystemState(clientA_);
    queryGate_.block(QStringLiteral("applications"));
    queryGate_.block(QStringLiteral("filesystem"));

    QDBusPendingCallWatcher application(
        clientA_.asyncCall(applicationQuery(QStringLiteral("shared")), 5000));
    QDBusPendingCallWatcher file(clientA_.asyncCall(
        filesystemQuery(QStringLiteral("shared"), current.generation,
                        QStringLiteral("file"), QStringLiteral("Remote")),
        5000));
    QDBusPendingCallWatcher folder(clientA_.asyncCall(
        filesystemQuery(QStringLiteral("shared"), current.generation,
                        QStringLiteral("folder"), QStringLiteral("Remote")),
        5000));
    QTRY_COMPARE_WITH_TIMEOUT(
        queryGate_.waiting(QStringLiteral("applications")), 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.waiting(QStringLiteral("filesystem")),
                              2, 3000);

    const auto cancel = call(clientA_, QStringLiteral("CancelQuery"),
                             {QStringLiteral("shared")});
    QCOMPARE(cancel.type(), QDBusMessage::ReplyMessage);
    QVERIFY(waitForFinished(application));
    QVERIFY(waitForFinished(file));
    QVERIFY(waitForFinished(folder));
    QCOMPARE(application.reply().errorName(), requestCanceledError);
    QCOMPARE(file.reply().errorName(), requestCanceledError);
    QCOMPARE(folder.reply().errorName(), requestCanceledError);
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.totalWaiting(), 0, 3000);

    queryGate_.releaseAll();
    const auto recoveredApplication =
        call(clientA_, QStringLiteral("QueryApplications"),
             {QStringLiteral("recovered-application"),
              QVariant::fromValue<qulonglong>(77), QStringLiteral("Searchd"),
              QStringLiteral("all"), 8U});
    QCOMPARE(recoveredApplication.type(), QDBusMessage::ReplyMessage);
    const auto recoveredFile =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("recovered-file"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote"), 8U});
    QCOMPARE(recoveredFile.type(), QDBusMessage::ReplyMessage);
  }

  void canceledApplicationWorkRetainsOnlyItsPhysicalQuota() {
    const auto current = filesystemState(clientA_);
    queryGate_.block(QStringLiteral("applications"), false);
    std::array<std::unique_ptr<QDBusPendingCallWatcher>, 4> requests;
    for (std::size_t index = 0; index < requests.size(); ++index) {
      const auto requestId = QStringLiteral("application-quota-%1")
                                 .arg(static_cast<qulonglong>(index));
      requests[index] = std::make_unique<QDBusPendingCallWatcher>(
          clientA_.asyncCall(applicationQuery(requestId), 5000));
    }
    QTRY_COMPARE_WITH_TIMEOUT(
        queryGate_.waiting(QStringLiteral("applications")), 2, 3000);
    for (std::size_t index = 0; index < requests.size(); ++index) {
      const auto requestId = QStringLiteral("application-quota-%1")
                                 .arg(static_cast<qulonglong>(index));
      const auto cancel =
          call(clientA_, QStringLiteral("CancelQuery"), {requestId});
      QCOMPARE(cancel.type(), QDBusMessage::ReplyMessage);
      QVERIFY(waitForFinished(*requests[index]));
      QCOMPARE(requests[index]->reply().errorName(), requestCanceledError);
    }

    const auto overQuota =
        call(clientA_, QStringLiteral("QueryApplications"),
             {QStringLiteral("application-over-quota"),
              QVariant::fromValue<qulonglong>(77), QStringLiteral("Searchd"),
              QStringLiteral("all"), 8U});
    QCOMPARE(overQuota.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(overQuota.errorName(), tooManyRequestsError);

    const auto independentFilesystem =
        call(clientA_, QStringLiteral("QueryFilesystem"),
             {QStringLiteral("filesystem-not-starved"),
              QVariant::fromValue<qulonglong>(current.generation),
              QStringLiteral("file"), QStringLiteral("Remote"), 8U});
    QCOMPARE(independentFilesystem.type(), QDBusMessage::ReplyMessage);

    queryGate_.release(QStringLiteral("applications"));
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.totalWaiting(), 0, 3000);

    QDBusMessage recovered;
    QTRY_VERIFY_WITH_TIMEOUT(
        ([&] {
          recovered =
              call(clientA_, QStringLiteral("QueryApplications"),
                   {QStringLiteral("application-quota-recovered"),
                    QVariant::fromValue<qulonglong>(77),
                    QStringLiteral("Searchd"), QStringLiteral("all"), 8U});
          return recovered.type() == QDBusMessage::ReplyMessage;
        })(),
        3000);
  }

  void settingsQueriesAreAsyncCancelableAndRecoverTheirPool() {
    queryGate_.block(QStringLiteral("settings"));
    QDBusPendingCallWatcher pending(
        clientA_.asyncCall(request(QStringLiteral("QuerySettings"),
                                   {QStringLiteral("settings-cancel"),
                                    QStringLiteral("Rendering"), 8U}),
                           5000));
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.waiting(QStringLiteral("settings")), 1,
                              3000);
    QVERIFY(!pending.isFinished());
    QVERIFY(queryGate_.workerThread(QStringLiteral("settings")) !=
            QCoreApplication::instance()->thread());

    const auto cancel = call(clientA_, QStringLiteral("CancelQuery"),
                             {QStringLiteral("settings-cancel")});
    QCOMPARE(cancel.type(), QDBusMessage::ReplyMessage);
    QVERIFY(waitForFinished(pending));
    QCOMPARE(pending.reply().errorName(), requestCanceledError);
    QTRY_COMPARE_WITH_TIMEOUT(queryGate_.totalWaiting(), 0, 3000);

    queryGate_.release(QStringLiteral("settings"));
    const auto recovered = call(clientA_, QStringLiteral("QuerySettings"),
                                {QStringLiteral("settings-recovered"),
                                 QStringLiteral("Rendering"), 8U});
    QCOMPARE(recovered.type(), QDBusMessage::ReplyMessage);
    QVERIFY(!qdbus_cast<HyprShelld::Search1::SettingsResultRows>(
                 recovered.arguments().first())
                 .isEmpty());
  }

  void applicationResultsSettingIsQueryAuthorityAndPreservesCatalog() {
    auto disabled = baseExperience();
    disabled.applicationResultsEnabled = false;
    QVERIFY(service_->applySearchConfiguration(disabled, baseFilesystemConfig(),
                                               ++revision_));

    const auto rejected =
        call(clientA_, QStringLiteral("QueryApplications"),
             {QStringLiteral("application-disabled"),
              QVariant::fromValue<qulonglong>(77), QStringLiteral("Searchd"),
              QStringLiteral("all"), 8U});
    QCOMPARE(rejected.type(), QDBusMessage::ErrorMessage);
    QCOMPARE(rejected.errorName(), catalogUnavailableError);

    const auto catalog = call(
        clientA_, QStringLiteral("ListApplications"),
        {QVariant::fromValue<qulonglong>(77), QStringLiteral("all"), 0U, 8U});
    QCOMPARE(catalog.type(), QDBusMessage::ReplyMessage);
    const auto rows = qdbus_cast<HyprShelld::Search1::ApplicationRows>(
        catalog.arguments().first());
    QCOMPARE(rows.size(), 1);

    QVERIFY(service_->applySearchConfiguration(
        baseExperience(), baseFilesystemConfig(), ++revision_));
    queryGate_.block(QStringLiteral("applications"), false);
    QDBusPendingCallWatcher pending(clientA_.asyncCall(
        applicationQuery(QStringLiteral("application-authority-change")),
        5000));
    QTRY_COMPARE_WITH_TIMEOUT(
        queryGate_.waiting(QStringLiteral("applications")), 1, 3000);
    QVERIFY(service_->applySearchConfiguration(disabled, baseFilesystemConfig(),
                                               ++revision_));
    queryGate_.release(QStringLiteral("applications"));
    QVERIFY(waitForFinished(pending));
    QCOMPARE(pending.reply().type(), QDBusMessage::ErrorMessage);
    QCOMPARE(pending.reply().errorName(), catalogUnavailableError);
  }

  void webStateAndExplicitActivationAreStrictAndOffThread() {
    const auto before = call(clientA_, QStringLiteral("GetWebSearchState"));
    QCOMPARE(before.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(before.arguments().at(0).toString(), QStringLiteral("configured"));
    QVERIFY(before.arguments().at(1).toBool());
    QCOMPARE(before.arguments().at(2).toString(), QStringLiteral("duckduckgo"));
    QCOMPARE(opener_.calls().size(), 0);

    const auto mismatch =
        call(clientA_, QStringLiteral("ActivateWebSearch"),
             {QStringLiteral("google"), QStringLiteral("no side effect")});
    QCOMPARE(mismatch.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(mismatch.arguments().first().toString(),
             QStringLiteral("provider-mismatch"));
    QCOMPARE(opener_.calls().size(), 0);

    const auto activated = call(
        clientA_, QStringLiteral("ActivateWebSearch"),
        {QStringLiteral("duckduckgo"), QStringLiteral("typed explicit query")});
    QCOMPARE(activated.type(), QDBusMessage::ReplyMessage);
    QCOMPARE(activated.arguments().first().toString(),
             QStringLiteral("accepted"));
    QCOMPARE(opener_.calls().size(), 1);
    QCOMPARE(opener_.calls().first().uri.scheme(), QStringLiteral("https"));
    QCOMPARE(opener_.calls().first().uri.host(),
             QStringLiteral("duckduckgo.com"));
    QVERIFY(opener_.calls().first().thread !=
            QCoreApplication::instance()->thread());
  }

private:
  [[nodiscard]] SearchExperienceConfig baseExperience() const {
    SearchExperienceConfig experience;
    experience.webResultsEnabled = true;
    experience.webEngine = QStringLiteral("duckduckgo");
    return experience;
  }

  [[nodiscard]] SearchFilesystemConfig baseFilesystemConfig() const {
    return SearchFilesystemConfig{
        .enabled = true,
        .roots = {{.path = root_, .excludedRelativePathPrefixes = {}}},
        .includeHidden = false,
        .followSymlinks = false,
        .includeNestedMounts = false,
        .allowRemoteFilesystems = false,
    };
  }

  [[nodiscard]] bool applyBaseConfiguration() {
    return service_->applySearchConfiguration(
        baseExperience(), baseFilesystemConfig(), ++revision_);
  }

  [[nodiscard]] FilesystemState directState() const {
    qulonglong revision = 0;
    qulonglong generation = 0;
    qulonglong files = 0;
    qulonglong folders = 0;
    qulonglong contentFiles = 0;
    qulonglong metadataFiles = 0;
    qulonglong bytes = 0;
    qlonglong lastSuccess = -1;
    HyprShelld::Search1::FilesystemSkippedCounts skipped;
    HyprShelld::Search1::FilesystemRootHealthRows rootHealth;
    QString error;
    const auto status = service_->GetFilesystemIndexState(
        revision, generation, files, folders, contentFiles, metadataFiles,
        bytes, lastSuccess, skipped, rootHealth, error);
    return {.status = status, .revision = revision, .generation = generation};
  }

  BlockingCatalog catalog_;
  RejectingActivation activation_;
  RecordingUriOpener opener_;
  RecordingSettingsOpener settingsOpener_;
  QueryWorkerGate queryGate_;
  QueryWorkerGate activationGate_;
  QDBusConnection serviceBus_ = QDBusConnection::sessionBus();
  QDBusConnection clientA_ = QDBusConnection::sessionBus();
  QDBusConnection clientB_ = QDBusConnection::sessionBus();
  std::unique_ptr<QTemporaryDir> temporary_;
  std::unique_ptr<LauncherCore> core_;
  std::unique_ptr<SearchService> service_;
  std::unique_ptr<Search1Adaptor> adaptor_;
  QString root_;
  QString database_;
  qulonglong revision_ = 0;
};

QTEST_GUILESS_MAIN(SearchdProviderDbusTest)

#include "searchd_provider_dbus_test.moc"
