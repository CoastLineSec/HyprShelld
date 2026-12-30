#include "search_result_model.h"
#include "searchd/search1_dbus_types.h"
#include "searchd_controller.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QHash>
#include <QSet>
#include <QSignalSpy>
#include <QVariantMap>
#include <QtTest>

#include <algorithm>
#include <utility>

namespace {

using HyprShelld::Search1::ApplicationQueryRow;
using HyprShelld::Search1::ApplicationQueryRows;
using HyprShelld::Search1::FilesystemResultRow;
using HyprShelld::Search1::FilesystemResultRows;
using HyprShelld::Search1::FilesystemRootHealthRow;
using HyprShelld::Search1::FilesystemRootHealthRows;
using HyprShelld::Search1::FilesystemSkippedCount;
using HyprShelld::Search1::FilesystemSkippedCounts;
using HyprShelld::Search1::SettingsResultRow;
using HyprShelld::Search1::SettingsResultRows;

const QString serviceName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");
const QString canceledError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled");

struct QueryCall final {
  QString provider;
  QString requestId;
  QString query;
  uint limit = 0;
};

[[nodiscard]] ApplicationQueryRow applicationRow(const QString &name) {
  return {.desktopId = QStringLiteral("org.example.%1.desktop").arg(name),
          .name = name,
          .genericName = QStringLiteral("Utility"),
          .comment = QStringLiteral("A test application"),
          .iconName = QStringLiteral("application-x-executable"),
          .hasActions = false,
          .matchClass = QStringLiteral("name-prefix"),
          .matchField = QStringLiteral("name")};
}

[[nodiscard]] FilesystemResultRow
filesystemRow(const QString &resultId, const QString &kind, const QString &name,
              QString matchField = QStringLiteral("basename"),
              QString excerpt = {}) {
  return {.resultId = resultId,
          .name = name,
          .displayLocation = QStringLiteral("Documents/Projects"),
          .relativeParent = QStringLiteral("Projects"),
          .kind = kind,
          .sizeBytes = kind == QStringLiteral("file") ? 128 : 4096,
          .modificationTimeNanoseconds = 123456,
          .matchField = std::move(matchField),
          .excerpt = std::move(excerpt)};
}

[[nodiscard]] SettingsResultRow settingsRow(const QString &resultId,
                                            const QString &title) {
  return {.resultId = resultId,
          .title = title,
          .subtitle = QStringLiteral("Hyprland settings"),
          .iconName = QStringLiteral("preferences-system-symbolic"),
          .matchClass = QStringLiteral("browse"),
          .matchField = QStringLiteral("none")};
}

[[nodiscard]] FilesystemSkippedCounts skippedCounts() {
  const QStringList codes{QStringLiteral("invalid-roots"),
                          QStringLiteral("duplicate-roots"),
                          QStringLiteral("unsupported-filesystem-roots"),
                          QStringLiteral("hidden-entries"),
                          QStringLiteral("symbolic-links"),
                          QStringLiteral("rejected-symlink-targets"),
                          QStringLiteral("mount-boundaries"),
                          QStringLiteral("unsupported-filesystem-entries"),
                          QStringLiteral("special-entries"),
                          QStringLiteral("invalid-names"),
                          QStringLiteral("invalid-attributes"),
                          QStringLiteral("excluded-entries"),
                          QStringLiteral("over-depth-limit"),
                          QStringLiteral("over-path-limit"),
                          QStringLiteral("access-failures"),
                          QStringLiteral("loops"),
                          QStringLiteral("duplicate-directory-targets"),
                          QStringLiteral("entry-limit"),
                          QStringLiteral("extraction-unsupported-types"),
                          QStringLiteral("extraction-source-disabled"),
                          QStringLiteral("extraction-size-limit-exceeded"),
                          QStringLiteral("extraction-encrypted-documents"),
                          QStringLiteral("extraction-changed-files"),
                          QStringLiteral("extraction-resource-limits"),
                          QStringLiteral("extraction-failures"),
                          QStringLiteral("extraction-time-budget-exceeded"),
                          QStringLiteral("media-unsupported-types"),
                          QStringLiteral("media-size-limit-exceeded"),
                          QStringLiteral("media-time-budget-exceeded"),
                          QStringLiteral("media-resource-limits"),
                          QStringLiteral("media-failures"),
                          QStringLiteral("xattr-unsupported-filesystems"),
                          QStringLiteral("xattr-access-failures"),
                          QStringLiteral("xattr-invalid-text-values"),
                          QStringLiteral("xattr-resource-limits"),
                          QStringLiteral("xattr-time-budget-exceeded"),
                          QStringLiteral("xattr-failures")};
  FilesystemSkippedCounts counts;
  counts.reserve(codes.size());
  for (qsizetype index = 0; index < codes.size(); ++index)
    counts.append({codes.at(index), static_cast<qulonglong>(index)});
  return counts;
}

[[nodiscard]] FilesystemRootHealthRows rootHealthRows() {
  return {
      {.configuredRootIndex = 0,
       .status = QStringLiteral("ready"),
       .indexedFiles = 29,
       .indexedFolders = 9,
       .watchedDirectories = 10},
      {.configuredRootIndex = 1,
       .status = QStringLiteral("watch-unavailable"),
       .indexedFiles = 12,
       .indexedFolders = 4,
       .watchedDirectories = 0},
  };
}

[[nodiscard]] QSet<QString> keySet(const QVariantMap &map) {
  const auto keys = map.keys();
  return QSet<QString>(keys.cbegin(), keys.cend());
}

class FakeSearch final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Search1")

public:
  explicit FakeSearch(QDBusConnection connection)
      : connection_(std::move(connection)) {
    reset();
  }

  bool start() {
    if (running_)
      return true;
    running_ = connection_.registerService(serviceName);
    return running_;
  }

  void stop() {
    if (!running_)
      return;
    connection_.unregisterService(serviceName);
    running_ = false;
  }

  void reset() {
    stop();
    applicationStatus_ = QStringLiteral("ready");
    applicationGeneration_ = 9;
    applicationError_ = QStringLiteral("none");
    filesystemStatus_ = QStringLiteral("changes-delayed");
    filesystemRevision_ = 7;
    filesystemGeneration_ = 11;
    indexedFiles_ = 41;
    indexedFolders_ = 13;
    indexedContentFiles_ = 23;
    indexedMetadataFiles_ = 17;
    indexSizeBytes_ = 8192;
    lastSuccessMilliseconds_ = 1712345678;
    skipped_ = skippedCounts();
    rootHealth_ = rootHealthRows();
    filesystemError_ = QStringLiteral("none");
    webStatus_ = QStringLiteral("configured");
    webEnabled_ = true;
    webEngine_ = QStringLiteral("duckduckgo");
    webRevision_ = 7;
    applications_ = {applicationRow(QStringLiteral("Calculator"))};
    files_ = {filesystemRow(QStringLiteral("file-capability"),
                            QStringLiteral("file"),
                            QStringLiteral("calculations.txt"))};
    folders_ = {filesystemRow(QStringLiteral("folder-capability"),
                              QStringLiteral("folder"),
                              QStringLiteral("Calculations"))};
    settings_ = {settingsRow(QStringLiteral("settings-capability"),
                             QStringLiteral("Appearance"))};
    fileQueryStatus_ = QStringLiteral("complete");
    folderQueryStatus_ = QStringLiteral("complete");
    holdQueries_ = false;
    ignoreCancellation_ = false;
    heldQueries_.clear();
    queryCalls_.clear();
    canceledRequests_.clear();
    applicationActivations_.clear();
    filesystemActivations_.clear();
    settingsActivations_.clear();
    webActivations_.clear();
    rescanCount_ = 0;
    rebuildCount_ = 0;
    deleteCount_ = 0;
    applicationRefreshCount_ = 0;
    applicationRefreshFails_ = false;
    rescanStatus_ = QStringLiteral("accepted");
    rebuildStatus_ = QStringLiteral("accepted");
    deleteStatus_ = QStringLiteral("accepted");
    applicationActivationStatus_ = QStringLiteral("accepted");
    filesystemActivationStatus_ = QStringLiteral("accepted");
    settingsActivationStatus_ = QStringLiteral("accepted");
    webActivationStatus_ = QStringLiteral("accepted");
  }

  void clearCalls() {
    queryCalls_.clear();
    canceledRequests_.clear();
  }

  void setHoldQueries(const bool hold, const bool ignoreCancellation = false) {
    holdQueries_ = hold;
    ignoreCancellation_ = ignoreCancellation;
  }

  void setApplications(ApplicationQueryRows rows) {
    applications_ = std::move(rows);
  }
  void setFiles(FilesystemResultRows rows) { files_ = std::move(rows); }
  void setFolders(FilesystemResultRows rows) { folders_ = std::move(rows); }
  void setSettings(SettingsResultRows rows) { settings_ = std::move(rows); }
  void setFileQueryStatus(QString status) {
    fileQueryStatus_ = std::move(status);
  }
  void setFolderQueryStatus(QString status) {
    folderQueryStatus_ = std::move(status);
  }
  void setDeleteStatus(QString status) { deleteStatus_ = std::move(status); }
  void setRootHealth(FilesystemRootHealthRows rows) {
    rootHealth_ = std::move(rows);
  }
  void setApplicationActivationStatus(QString status) {
    applicationActivationStatus_ = std::move(status);
  }
  void setFilesystemActivationStatus(QString status) {
    filesystemActivationStatus_ = std::move(status);
  }
  void setSettingsActivationStatus(QString status) {
    settingsActivationStatus_ = std::move(status);
  }
  void setWebActivationStatus(QString status) {
    webActivationStatus_ = std::move(status);
  }

  [[nodiscard]] QList<QueryCall> queryCalls() const { return queryCalls_; }
  [[nodiscard]] QStringList canceledRequests() const {
    return canceledRequests_;
  }
  [[nodiscard]] int heldQueryCount() const { return heldQueries_.size(); }
  [[nodiscard]] int rescanCount() const { return rescanCount_; }
  [[nodiscard]] int rebuildCount() const { return rebuildCount_; }
  [[nodiscard]] int deleteCount() const { return deleteCount_; }
  [[nodiscard]] int applicationRefreshCount() const {
    return applicationRefreshCount_;
  }
  void setApplicationRefreshFails(const bool fails) {
    applicationRefreshFails_ = fails;
  }
  [[nodiscard]] QList<QVariantList> applicationActivations() const {
    return applicationActivations_;
  }
  [[nodiscard]] QList<QVariantList> filesystemActivations() const {
    return filesystemActivations_;
  }
  [[nodiscard]] QList<QVariantList> settingsActivations() const {
    return settingsActivations_;
  }
  [[nodiscard]] QList<QVariantList> webActivations() const {
    return webActivations_;
  }

  [[nodiscard]] QString requestFor(const QString &provider,
                                   const int occurrence = 0) const {
    int seen = 0;
    for (const auto &call : queryCalls_) {
      if (call.provider != provider)
        continue;
      if (seen++ == occurrence)
        return call.requestId;
    }
    return {};
  }

  bool completeApplication(const QString &requestId, ApplicationQueryRows rows,
                           const qulonglong generation = 9) {
    return completeHeld(QStringLiteral("applications"), requestId,
                        {QVariant::fromValue(std::move(rows)),
                         QVariant::fromValue(generation)});
  }

  bool
  completeFilesystem(const QString &kind, const QString &requestId,
                     FilesystemResultRows rows,
                     const qulonglong generation = 11,
                     const QString &queryStatus = QStringLiteral("complete")) {
    return completeHeld(kind == QStringLiteral("file")
                            ? QStringLiteral("files")
                            : QStringLiteral("folders"),
                        requestId,
                        {QVariant::fromValue(std::move(rows)),
                         QVariant::fromValue(generation), queryStatus});
  }

  void publishFilesystemState(FilesystemSkippedCounts counts) {
    skipped_ = std::move(counts);
    emit FilesystemIndexChanged(
        filesystemStatus_, filesystemRevision_, filesystemGeneration_,
        indexedFiles_, indexedFolders_, indexedContentFiles_,
        indexedMetadataFiles_, indexSizeBytes_, lastSuccessMilliseconds_,
        skipped_, rootHealth_, filesystemError_);
  }

  void setFilesystemRevision(const qulonglong revision) {
    filesystemRevision_ = revision;
  }

  void publishFilesystemState(QString status, const qulonglong generation,
                              QString errorCode) {
    filesystemStatus_ = std::move(status);
    filesystemGeneration_ = generation;
    filesystemError_ = std::move(errorCode);
    emit FilesystemIndexChanged(
        filesystemStatus_, filesystemRevision_, filesystemGeneration_,
        indexedFiles_, indexedFolders_, indexedContentFiles_,
        indexedMetadataFiles_, indexSizeBytes_, lastSuccessMilliseconds_,
        skipped_, rootHealth_, filesystemError_);
  }

public slots:
  QString RefreshApplicationCatalog(qulonglong &generation,
                                    QString &errorCode) {
    ++applicationRefreshCount_;
    if (applicationRefreshFails_) {
      sendErrorReply(QStringLiteral("org.hyprshelld.Search1.Error.CatalogUnavailable"),
                     QStringLiteral("unavailable"));
      generation = 0;
      errorCode = QStringLiteral("source-unavailable");
      return {};
    }
    return GetApplicationCatalogState(generation, errorCode);
  }

  QString GetApplicationCatalogState(qulonglong &generation,
                                     QString &errorCode) const {
    generation = applicationGeneration_;
    errorCode = applicationError_;
    return applicationStatus_;
  }

  QString GetFilesystemIndexState(
      qulonglong &configRevision, qulonglong &generation,
      qulonglong &indexedFiles, qulonglong &indexedFolders,
      qulonglong &indexedContentFiles, qulonglong &indexedMetadataFiles,
      qulonglong &indexSizeBytes, qlonglong &lastSuccessMilliseconds,
      HyprShelld::Search1::FilesystemSkippedCounts &counts,
      HyprShelld::Search1::FilesystemRootHealthRows &rootHealth,
      QString &errorCode) const {
    configRevision = filesystemRevision_;
    generation = filesystemGeneration_;
    indexedFiles = indexedFiles_;
    indexedFolders = indexedFolders_;
    indexedContentFiles = indexedContentFiles_;
    indexedMetadataFiles = indexedMetadataFiles_;
    indexSizeBytes = indexSizeBytes_;
    lastSuccessMilliseconds = lastSuccessMilliseconds_;
    counts = skipped_;
    rootHealth = rootHealth_;
    errorCode = filesystemError_;
    return filesystemStatus_;
  }

  QString GetWebSearchState(bool &enabled, QString &engine,
                            qulonglong &configRevision) const {
    enabled = webEnabled_;
    engine = webEngine_;
    configRevision = webRevision_;
    return webStatus_;
  }

  ApplicationQueryRows QueryApplications(const QString &requestId,
                                         const qulonglong expectedGeneration,
                                         const QString &query,
                                         const QString &category,
                                         const uint limit,
                                         qulonglong &generation) {
    Q_UNUSED(category)
    queryCalls_.append(
        {QStringLiteral("applications"), requestId, query, limit});
    if (expectedGeneration != applicationGeneration_) {
      sendErrorReply(
          QStringLiteral("org.hyprshelld.Search1.Error.StaleCatalog"),
          QStringLiteral("stale"));
      generation = 0;
      return {};
    }
    if (holdQuery(QStringLiteral("applications"), requestId)) {
      generation = 0;
      return {};
    }
    generation = applicationGeneration_;
    return applications_;
  }

  FilesystemResultRows
  QueryFilesystem(const QString &requestId, const qulonglong expectedGeneration,
                  const QString &kind, const QString &query, const uint limit,
                  qulonglong &generation, QString &queryStatus) {
    const auto provider = kind == QStringLiteral("file")
                              ? QStringLiteral("files")
                              : QStringLiteral("folders");
    queryCalls_.append({provider, requestId, query, limit});
    if (expectedGeneration != filesystemGeneration_) {
      sendErrorReply(
          QStringLiteral("org.hyprshelld.Search1.Error.StaleFilesystemIndex"),
          QStringLiteral("stale"));
      generation = 0;
      return {};
    }
    if (holdQuery(provider, requestId)) {
      generation = 0;
      return {};
    }
    generation = filesystemGeneration_;
    queryStatus =
        kind == QStringLiteral("file") ? fileQueryStatus_ : folderQueryStatus_;
    return kind == QStringLiteral("file") ? files_ : folders_;
  }

  SettingsResultRows QuerySettings(const QString &requestId,
                                   const QString &query, const uint limit) {
    queryCalls_.append({QStringLiteral("settings"), requestId, query, limit});
    return settings_;
  }

  void CancelQuery(const QString &requestId) {
    canceledRequests_.append(requestId);
    if (ignoreCancellation_)
      return;
    for (auto iterator = heldQueries_.begin();
         iterator != heldQueries_.end();) {
      if (!iterator.key().endsWith(QLatin1Char('\n') + requestId)) {
        ++iterator;
        continue;
      }
      connection_.send(iterator.value().createErrorReply(
          canceledError, QStringLiteral("canceled")));
      iterator = heldQueries_.erase(iterator);
    }
  }

  QString ActivateApplication(const qulonglong generation,
                              const QString &desktopId, const QString &actionId,
                              const QString &activationToken) {
    applicationActivations_.append(
        {generation, desktopId, actionId, activationToken});
    return applicationActivationStatus_;
  }

  QString ActivateFilesystemResult(const QString &requestId,
                                   const QString &resultId,
                                   const qulonglong generation,
                                   const QString &actionId) {
    filesystemActivations_.append({requestId, resultId, generation, actionId});
    return filesystemActivationStatus_;
  }

  QString ActivateSettingsResult(const QString &requestId,
                                 const QString &resultId) {
    settingsActivations_.append({requestId, resultId});
    return settingsActivationStatus_;
  }

  QString ActivateWebSearch(const QString &engine, const QString &query) {
    webActivations_.append({engine, query});
    return webActivationStatus_;
  }

  QString RescanFilesystemIndex() {
    ++rescanCount_;
    return rescanStatus_;
  }

  QString RebuildFilesystemIndex() {
    ++rebuildCount_;
    return rebuildStatus_;
  }

  QString DeleteFilesystemIndex() {
    ++deleteCount_;
    return deleteStatus_;
  }

signals:
  void ApplicationCatalogChanged(const QString &status, qulonglong generation,
                                 const QString &errorCode);
  void FilesystemIndexChanged(
      const QString &status, qulonglong configRevision, qulonglong generation,
      qulonglong indexedFiles, qulonglong indexedFolders,
      qulonglong indexedContentFiles, qulonglong indexedMetadataFiles,
      qulonglong indexSizeBytes, qlonglong lastSuccessMilliseconds,
      const HyprShelld::Search1::FilesystemSkippedCounts &skippedCounts,
      const HyprShelld::Search1::FilesystemRootHealthRows &rootHealth,
      const QString &errorCode);
  void WebSearchChanged(const QString &status, bool enabled,
                        const QString &engine, qulonglong configRevision);

private:
  [[nodiscard]] QString heldKey(const QString &provider,
                                const QString &requestId) const {
    return provider + QLatin1Char('\n') + requestId;
  }

  bool holdQuery(const QString &provider, const QString &requestId) {
    if (!holdQueries_)
      return false;
    setDelayedReply(true);
    heldQueries_.insert(heldKey(provider, requestId), message());
    return true;
  }

  bool completeHeld(const QString &provider, const QString &requestId,
                    const QVariantList &arguments) {
    const auto found = heldQueries_.find(heldKey(provider, requestId));
    if (found == heldQueries_.end())
      return false;
    const auto request = found.value();
    heldQueries_.erase(found);
    return connection_.send(request.createReply(arguments));
  }

  QDBusConnection connection_;
  QString applicationStatus_;
  qulonglong applicationGeneration_ = 0;
  QString applicationError_;
  QString filesystemStatus_;
  qulonglong filesystemRevision_ = 0;
  qulonglong filesystemGeneration_ = 0;
  qulonglong indexedFiles_ = 0;
  qulonglong indexedFolders_ = 0;
  qulonglong indexedContentFiles_ = 0;
  qulonglong indexedMetadataFiles_ = 0;
  qulonglong indexSizeBytes_ = 0;
  qlonglong lastSuccessMilliseconds_ = -1;
  FilesystemSkippedCounts skipped_;
  FilesystemRootHealthRows rootHealth_;
  QString filesystemError_;
  QString webStatus_;
  bool webEnabled_ = false;
  QString webEngine_;
  qulonglong webRevision_ = 0;
  ApplicationQueryRows applications_;
  FilesystemResultRows files_;
  FilesystemResultRows folders_;
  SettingsResultRows settings_;
  QString fileQueryStatus_;
  QString folderQueryStatus_;
  bool holdQueries_ = false;
  bool ignoreCancellation_ = false;
  QHash<QString, QDBusMessage> heldQueries_;
  QList<QueryCall> queryCalls_;
  QStringList canceledRequests_;
  QList<QVariantList> applicationActivations_;
  QList<QVariantList> filesystemActivations_;
  QList<QVariantList> settingsActivations_;
  QList<QVariantList> webActivations_;
  int rescanCount_ = 0;
  int rebuildCount_ = 0;
  int deleteCount_ = 0;
  int applicationRefreshCount_ = 0;
  bool applicationRefreshFails_ = false;
  QString rescanStatus_;
  QString rebuildStatus_;
  QString deleteStatus_;
  QString applicationActivationStatus_;
  QString filesystemActivationStatus_;
  QString settingsActivationStatus_;
  QString webActivationStatus_;
  bool running_ = false;
};

} // namespace

class SearchdControllerTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    qDBusRegisterMetaType<ApplicationQueryRow>();
    qDBusRegisterMetaType<ApplicationQueryRows>();
    qDBusRegisterMetaType<FilesystemSkippedCount>();
    qDBusRegisterMetaType<FilesystemSkippedCounts>();
    qDBusRegisterMetaType<FilesystemRootHealthRow>();
    qDBusRegisterMetaType<FilesystemRootHealthRows>();
    qDBusRegisterMetaType<FilesystemResultRow>();
    qDBusRegisterMetaType<FilesystemResultRows>();
    qDBusRegisterMetaType<SettingsResultRow>();
    qDBusRegisterMetaType<SettingsResultRows>();

    QVERIFY2(clientBus_.isConnected(),
             qPrintable(clientBus_.lastError().message()));
    QVERIFY2(serviceBus_.isConnected(),
             qPrintable(serviceBus_.lastError().message()));
    QVERIFY(serviceBus_.registerObject(objectPath, &service_,
                                       QDBusConnection::ExportAllSlots |
                                           QDBusConnection::ExportAllSignals));
  }

  void cleanup() { service_.reset(); }

  void lifecycleProjectionAndMaintenanceAreTyped() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);

    QCOMPARE(controller.filesystemStatus(), QStringLiteral("changes-delayed"));
    QCOMPARE(controller.filesystemConfigRevision(), 7ULL);
    QCOMPARE(controller.filesystemConfigRevisionToken(), QStringLiteral("7"));
    QCOMPARE(controller.filesystemGeneration(), 11ULL);
    QCOMPARE(controller.filesystemIndexedFiles(), 41ULL);
    QCOMPARE(controller.filesystemIndexedFolders(), 13ULL);
    QCOMPARE(controller.filesystemIndexedContentFiles(), 23ULL);
    QCOMPARE(controller.filesystemIndexedMetadataFiles(), 17ULL);
    QCOMPARE(controller.filesystemIndexSizeBytes(), 8192ULL);
    QCOMPARE(controller.filesystemLastSuccessMilliseconds(), 1712345678LL);
    QCOMPARE(controller.filesystemResultsEnabled(), true);
    QCOMPARE(controller.filesystemSkippedCounts().size(), 37);
    for (const auto &value : controller.filesystemSkippedCounts()) {
      const auto row = value.toMap();
      QCOMPARE(keySet(row), QSet<QString>({QStringLiteral("code"),
                                           QStringLiteral("count")}));
      QVERIFY(!row.value(QStringLiteral("code")).toString().isEmpty());
    }
    QCOMPARE(controller.filesystemRootHealth().size(), 2);
    QCOMPARE(
        keySet(controller.filesystemRootHealth().at(0).toMap()),
        QSet<QString>({QStringLiteral("configuredRootIndex"),
                       QStringLiteral("status"), QStringLiteral("indexedFiles"),
                       QStringLiteral("indexedFolders"),
                       QStringLiteral("watchedDirectories")}));
    QCOMPARE(controller.filesystemRootHealth().at(0).toMap().value(
                 QStringLiteral("configuredRootIndex")),
             QVariant::fromValue(0U));
    QCOMPARE(controller.filesystemRootHealth().at(1).toMap().value(
                 QStringLiteral("status")),
             QVariant::fromValue(QStringLiteral("watch-unavailable")));

    controller.rescanFilesystemIndex();
    QCOMPARE(controller.filesystemMaintenancePending(), true);
    QCOMPARE(controller.filesystemMaintenanceAction(),
             QStringLiteral("rescan"));
    QCOMPARE(controller.filesystemMaintenanceStatus(),
             QStringLiteral("pending"));
    QTRY_COMPARE(controller.filesystemMaintenancePending(), false);
    QCOMPARE(controller.filesystemMaintenanceStatus(),
             QStringLiteral("accepted"));
    QCOMPARE(service_.rescanCount(), 1);

    controller.rebuildFilesystemIndex();
    QCOMPARE(controller.filesystemMaintenancePending(), true);
    QCOMPARE(controller.filesystemMaintenanceAction(),
             QStringLiteral("rebuild"));
    QTRY_COMPARE(controller.filesystemMaintenancePending(), false);
    QCOMPARE(controller.filesystemMaintenanceStatus(),
             QStringLiteral("accepted"));
    QCOMPARE(service_.rebuildCount(), 1);

    service_.setDeleteStatus(QStringLiteral("unavailable"));
    controller.deleteFilesystemIndex();
    QCOMPARE(controller.filesystemMaintenanceAction(),
             QStringLiteral("delete"));
    QTRY_COMPARE(controller.filesystemMaintenancePending(), false);
    QCOMPARE(controller.filesystemMaintenanceStatus(),
             QStringLiteral("unavailable"));
    QVERIFY(!controller.filesystemMaintenanceErrorText().isEmpty());
    QCOMPARE(service_.deleteCount(), 1);

    auto malformedRootHealth = rootHealthRows();
    malformedRootHealth.append({.configuredRootIndex = 0,
                                .status = QStringLiteral("resource-limit"),
                                .indexedFiles = 1,
                                .indexedFolders = 1,
                                .watchedDirectories = 1});
    service_.setRootHealth(std::move(malformedRootHealth));
    service_.publishFilesystemState(skippedCounts());
    QTRY_COMPARE(controller.filesystemStatus(), QStringLiteral("unavailable"));
    QCOMPARE(controller.filesystemErrorCode(), QStringLiteral("invalid-state"));
    QCOMPARE(controller.filesystemRootHealth().size(), 0);

    service_.setRootHealth(rootHealthRows());
    service_.publishFilesystemState(skippedCounts());
    QTRY_COMPARE(controller.filesystemStatus(),
                 QStringLiteral("changes-delayed"));

    auto malformed = skippedCounts();
    malformed.removeLast();
    service_.publishFilesystemState(malformed);
    QTRY_COMPARE(controller.filesystemStatus(), QStringLiteral("unavailable"));
    QCOMPARE(controller.filesystemErrorCode(), QStringLiteral("invalid-state"));
    QCOMPARE(controller.filesystemGeneration(), 0ULL);
    QCOMPARE(controller.filesystemIndexedContentFiles(), 0ULL);
    QCOMPARE(controller.filesystemIndexedMetadataFiles(), 0ULL);
    QCOMPARE(controller.filesystemSkippedCounts().size(), 0);
    QCOMPARE(controller.filesystemRootHealth().size(), 0);
  }

  void filesystemRevisionTokenPreservesExactLargeRevisions() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    service_.setFilesystemRevision(9007199254740993ULL);
    service_.publishFilesystemState(skippedCounts());
    QTRY_COMPARE(controller.filesystemConfigRevisionToken(),
                 QStringLiteral("9007199254740993"));
    QCOMPARE(controller.property("filesystemConfigRevisionToken").toString(),
             QStringLiteral("9007199254740993"));
  }

  void filesystemResultsEnableOnlyForQueryableCommittedGenerations() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);

    struct StateCase final {
      QString status;
      qulonglong generation;
      QString errorCode;
      bool resultsEnabled;
    };
    const QList<StateCase> cases{
        {QStringLiteral("off"), 0, QStringLiteral("none"), false},
        {QStringLiteral("needs-folders"), 0,
         QStringLiteral("no-accepted-roots"), false},
        {QStringLiteral("building"), 0, QStringLiteral("none"), false},
        {QStringLiteral("ready"), 12, QStringLiteral("none"), true},
        {QStringLiteral("updating"), 0, QStringLiteral("none"), false},
        {QStringLiteral("updating"), 12, QStringLiteral("none"), true},
        {QStringLiteral("changes-delayed"), 12, QStringLiteral("none"), true},
        {QStringLiteral("partial"), 12, QStringLiteral("none"), true},
        {QStringLiteral("failed"), 0, QStringLiteral("database-failure"),
         false},
        {QStringLiteral("failed"), 12, QStringLiteral("storage-failure"), true},
        {QStringLiteral("deleting"), 0, QStringLiteral("none"), false},
        {QStringLiteral("unavailable"), 0,
         QStringLiteral("service-unavailable"), false},
    };

    for (const auto &state : cases) {
      service_.publishFilesystemState(state.status, state.generation,
                                      state.errorCode);
      QTRY_COMPARE(controller.filesystemStatus(), state.status);
      QTRY_COMPARE(controller.filesystemGeneration(), state.generation);
      QCOMPARE(controller.filesystemResultsEnabled(), state.resultsEnabled);
    }
  }

  void compactUsesOneConcurrentRequestAndSeparateOpaqueModels() {
    service_.setHoldQueries(true);
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    service_.clearCalls();

    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("calc"));
    QTRY_COMPARE(service_.heldQueryCount(), 3);
    const auto calls = service_.queryCalls();
    QCOMPARE(calls.size(), 3);
    const auto request = calls.constFirst().requestId;
    QVERIFY(!request.isEmpty());
    QSet<QString> providers;
    for (const auto &call : calls) {
      QCOMPARE(call.requestId, request);
      QCOMPARE(call.query, QStringLiteral("calc"));
      providers.insert(call.provider);
    }
    QCOMPARE(providers, QSet<QString>({QStringLiteral("applications"),
                                       QStringLiteral("files"),
                                       QStringLiteral("folders")}));
    QCOMPARE(controller.compactWebModel()->count(), 1);
    QCOMPARE(service_.webActivations().size(), 0);

    QVERIFY(service_.completeApplication(
        request, {applicationRow(QStringLiteral("Calculator"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("file"), request,
        {filesystemRow(QStringLiteral("file-capability"),
                       QStringLiteral("file"),
                       QStringLiteral("calculations.txt"),
                       QStringLiteral("source-code-content"),
                       QStringLiteral("bounded matching source excerpt"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("folder"), request,
        {filesystemRow(QStringLiteral("folder-capability"),
                       QStringLiteral("folder"),
                       QStringLiteral("Calculations"))}));
    QTRY_COMPARE(controller.compactApplicationModel()->count(), 1);
    QTRY_COMPARE(controller.compactFileModel()->count(), 1);
    QTRY_COMPARE(controller.compactFolderModel()->count(), 1);

    const auto expectedKeys = QSet<QString>(
        {QStringLiteral("resultId"), QStringLiteral("resultKind"),
         QStringLiteral("title"), QStringLiteral("subtitle"),
         QStringLiteral("excerptText"), QStringLiteral("iconSource"),
         QStringLiteral("primaryActionId"),
         QStringLiteral("primaryActionLabel"),
         QStringLiteral("secondaryActionId"),
         QStringLiteral("secondaryActionLabel"), QStringLiteral("badgeText")});
    for (auto *model :
         {controller.compactApplicationModel(), controller.compactFileModel(),
          controller.compactFolderModel(), controller.compactWebModel()}) {
      const auto row = model->get(0);
      QCOMPARE(keySet(row), expectedKeys);
      QVERIFY(!row.contains(QStringLiteral("path")));
      QVERIFY(!row.contains(QStringLiteral("url")));
      QVERIFY(!row.contains(QStringLiteral("desktopId")));
      QVERIFY(!row.contains(QStringLiteral("routeId")));
      QVERIFY(!row.contains(QStringLiteral("command")));
    }
    QVERIFY(controller.compactApplicationModel()
                ->get(0)
                .value(QStringLiteral("resultId"))
                .toString() !=
            QStringLiteral("org.example.Calculator.desktop"));
    const auto file = controller.compactFileModel()->get(0);
    QCOMPARE(file.value(QStringLiteral("subtitle")).toString(),
             QStringLiteral("Documents/Projects"));
    QCOMPARE(file.value(QStringLiteral("excerptText")).toString(),
             QStringLiteral("bounded matching source excerpt"));
    QCOMPARE(file.value(QStringLiteral("badgeText")).toString(),
             QStringLiteral("Source"));
    QCOMPARE(controller.compactFolderModel()
                 ->get(0)
                 .value(QStringLiteral("excerptText"))
                 .toString(),
             QString());
  }

  void fullQueriesOnlySelectedSourceAndBrowseScopesAcceptBlank() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    service_.clearCalls();
    controller.beginSession();

    controller.requestFullQuery(QStringLiteral("calc"));
    QTest::qWait(120);
    QCOMPARE(service_.queryCalls().size(), 0);

    controller.selectFullSource(QStringLiteral("files"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("files"));
    QCOMPARE(controller.fullFolderModel()->count(), 0);
    QCOMPARE(controller.fullSettingsModel()->count(), 0);
    QCOMPARE(controller.fullWebModel()->count(), 0);

    service_.clearCalls();
    controller.selectFullSource(QStringLiteral("web"));
    QTRY_COMPARE(controller.fullWebModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 0);
    QCOMPARE(service_.webActivations().size(), 0);

    controller.requestFullQuery(QString());
    service_.clearCalls();
    controller.selectFullSource(QStringLiteral("files"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("files"));
    QCOMPARE(service_.queryCalls().constFirst().query, QString());

    service_.clearCalls();
    controller.selectFullSource(QStringLiteral("folders"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("folders"));
    QCOMPARE(service_.queryCalls().constFirst().query, QString());

    service_.clearCalls();
    controller.selectFullSource(QStringLiteral("settings"));
    QTRY_COMPARE(controller.fullSettingsModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("settings"));
    QCOMPARE(service_.queryCalls().constFirst().query, QString());
    QCOMPARE(controller.settingsStatus(), QStringLiteral("ready"));
    QCOMPARE(controller.fullFileModel()->count(), 0);
    QCOMPARE(controller.fullFolderModel()->count(), 0);
    QCOMPARE(controller.fullWebModel()->count(), 0);
  }

  void blankFilesystemBrowseRestartsForSelectedSourceAfterLifecycleChanges() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestFullQuery(QString());
    controller.selectFullSource(QStringLiteral("files"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 1);

    service_.clearCalls();
    service_.publishFilesystemState(QStringLiteral("building"), 0,
                                    QStringLiteral("none"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 0);
    QTest::qWait(120);
    QCOMPARE(service_.queryCalls().size(), 0);

    service_.publishFilesystemState(QStringLiteral("ready"), 12,
                                    QStringLiteral("none"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("files"));
    QCOMPARE(service_.queryCalls().constFirst().query, QString());

    service_.clearCalls();
    service_.publishFilesystemState(QStringLiteral("ready"), 13,
                                    QStringLiteral("none"));
    QTRY_COMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("files"));

    controller.selectFullSource(QStringLiteral("folders"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 1);
    service_.clearCalls();
    service_.publishFilesystemState(QStringLiteral("building"), 0,
                                    QStringLiteral("none"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 0);
    QTest::qWait(120);
    QCOMPARE(service_.queryCalls().size(), 0);
    service_.publishFilesystemState(QStringLiteral("ready"), 14,
                                    QStringLiteral("none"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 1);
    QCOMPARE(service_.queryCalls().size(), 1);
    QCOMPARE(service_.queryCalls().constFirst().provider,
             QStringLiteral("folders"));
    QCOMPARE(service_.queryCalls().constFirst().query, QString());
  }

  void applicationToggleIsImmediateAndPreservesOtherSections() {
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("calc"));
    QTRY_COMPARE(controller.compactApplicationModel()->count(), 1);
    QTRY_COMPARE(controller.compactFileModel()->count(), 1);
    QTRY_COMPARE(controller.compactFolderModel()->count(), 1);
    QTRY_COMPARE(controller.compactWebModel()->count(), 1);

    const auto fileId = controller.compactFileModel()->resultIdAt(0);
    const auto folderId = controller.compactFolderModel()->resultIdAt(0);
    const auto webId = controller.compactWebModel()->resultIdAt(0);
    const auto applicationId =
        controller.compactApplicationModel()->resultIdAt(0);
    controller.selectCompactResult(applicationId,
                                   QStringLiteral("application"));
    controller.setApplicationResultsEnabled(false);
    QCOMPARE(controller.applicationResultsEnabled(), false);
    QCOMPARE(controller.applicationStatus(), QStringLiteral("off"));
    QCOMPARE(controller.compactApplicationModel()->count(), 0);
    QCOMPARE(controller.compactApplicationQueryPending(), false);
    QCOMPARE(controller.selectedCompactResultId(), QString());
    QCOMPARE(controller.compactFileModel()->resultIdAt(0), fileId);
    QCOMPARE(controller.compactFolderModel()->resultIdAt(0), folderId);
    QCOMPARE(controller.compactWebModel()->resultIdAt(0), webId);

    service_.clearCalls();
    controller.requestCompactQuery(QStringLiteral("notes"));
    QTRY_VERIFY(service_.queryCalls().size() >= 2);
    for (const auto &call : service_.queryCalls())
      QVERIFY(call.provider != QStringLiteral("applications"));
  }

  void cancellationAndSerialsRejectLateReplies() {
    service_.setHoldQueries(true, true);
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("old"));
    QTRY_COMPARE(service_.heldQueryCount(), 3);
    const auto oldRequest = service_.requestFor(QStringLiteral("applications"));

    controller.requestCompactQuery(QStringLiteral("new"));
    QTRY_COMPARE(service_.heldQueryCount(), 6);
    QTRY_VERIFY(service_.canceledRequests().contains(oldRequest));
    const auto newRequest =
        service_.requestFor(QStringLiteral("applications"), 1);
    QVERIFY(!newRequest.isEmpty());
    QVERIFY(newRequest != oldRequest);

    QVERIFY(service_.completeApplication(
        oldRequest, {applicationRow(QStringLiteral("Old"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("file"), oldRequest,
        {filesystemRow(QStringLiteral("old-file"), QStringLiteral("file"),
                       QStringLiteral("old.txt"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("folder"), oldRequest,
        {filesystemRow(QStringLiteral("old-folder"), QStringLiteral("folder"),
                       QStringLiteral("Old"))}));
    QTest::qWait(80);
    QCOMPARE(controller.compactApplicationModel()->count(), 0);
    QCOMPARE(controller.compactFileModel()->count(), 0);
    QCOMPARE(controller.compactFolderModel()->count(), 0);

    QVERIFY(service_.completeApplication(
        newRequest, {applicationRow(QStringLiteral("New"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("file"), newRequest,
        {filesystemRow(QStringLiteral("new-file"), QStringLiteral("file"),
                       QStringLiteral("new.txt"))}));
    QVERIFY(service_.completeFilesystem(
        QStringLiteral("folder"), newRequest,
        {filesystemRow(QStringLiteral("new-folder"), QStringLiteral("folder"),
                       QStringLiteral("New"))}));
    QTRY_COMPARE(controller.compactApplicationModel()->get(0).value(
                     QStringLiteral("title")),
                 QVariant(QStringLiteral("New")));
    QTRY_COMPARE(controller.compactFileModel()->resultIdAt(0),
                 QStringLiteral("new-file"));
    QTRY_COMPARE(controller.compactFolderModel()->resultIdAt(0),
                 QStringLiteral("new-folder"));
  }

  void malformedRepliesFailClosedPerProvider() {
    auto duplicateApplications =
        ApplicationQueryRows{applicationRow(QStringLiteral("Duplicate")),
                             applicationRow(QStringLiteral("Duplicate"))};
    service_.setApplications(std::move(duplicateApplications));
    service_.setFileQueryStatus(QStringLiteral("invented"));
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("dup"));
    QTRY_VERIFY(!controller.compactApplicationErrorText().isEmpty());
    QTRY_VERIFY(!controller.compactFileErrorText().isEmpty());
    QCOMPARE(controller.compactApplicationModel()->count(), 0);
    QCOMPARE(controller.compactFileModel()->count(), 0);
    QTRY_COMPARE(controller.compactFolderModel()->count(), 1);
    QCOMPARE(controller.compactWebModel()->count(), 1);

    service_.setSettings(
        {settingsRow(QStringLiteral("same"), QStringLiteral("One")),
         settingsRow(QStringLiteral("same"), QStringLiteral("Two"))});
    controller.selectFullSource(QStringLiteral("settings"));
    QTRY_VERIFY(!controller.fullSettingsErrorText().isEmpty());
    QCOMPARE(controller.fullSettingsModel()->count(), 0);
  }

  void applicationRetryRefreshesCatalogAndRecoversTheSameQuery() {
    service_.setApplications(
        {applicationRow(QStringLiteral("Duplicate")),
         applicationRow(QStringLiteral("Duplicate"))});
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("calc"));
    QTRY_VERIFY(!controller.compactApplicationErrorText().isEmpty());
    QTRY_COMPARE(controller.compactFileModel()->count(), 1);

    service_.setApplicationRefreshFails(true);
    controller.retryProvider(QStringLiteral("applications"));
    controller.retryProvider(QStringLiteral("applications"));
    QVERIFY(controller.compactApplicationQueryPending());
    QTRY_COMPARE(service_.applicationRefreshCount(), 1);
    QTRY_VERIFY(!controller.compactApplicationQueryPending());
    QVERIFY(controller.compactApplicationErrorText().contains(
        QStringLiteral("could not be refreshed")));
    QCOMPARE(controller.compactFileModel()->count(), 1);
    QCOMPARE(controller.compactWebModel()->count(), 1);

    service_.setApplicationRefreshFails(false);
    service_.setApplications({applicationRow(QStringLiteral("Calculator"))});
    controller.retryProvider(QStringLiteral("applications"));
    QTRY_COMPARE(service_.applicationRefreshCount(), 2);
    QTRY_COMPARE(controller.compactApplicationModel()->count(), 1);
    QCOMPARE(controller.compactQueryText(), QStringLiteral("calc"));
    QVERIFY(controller.compactApplicationErrorText().isEmpty());
    QVERIFY(service_.applicationActivations().isEmpty());
    QVERIFY(service_.webActivations().isEmpty());

    controller.setApplicationResultsEnabled(false);
    controller.retryProvider(QStringLiteral("applications"));
    controller.retryProvider(QStringLiteral("invented"));
    QTest::qWait(30);
    QCOMPARE(service_.applicationRefreshCount(), 2);
  }

  void filesystemMatchFieldsAndExcerptsAreClosedPresentationData() {
    service_.setFiles(
        {filesystemRow(QStringLiteral("author-capability"),
                       QStringLiteral("file"), QStringLiteral("report.pdf"),
                       QStringLiteral("document-author"),
                       QStringLiteral("Ada Lovelace")),
         filesystemRow(QStringLiteral("media-capability"),
                       QStringLiteral("file"), QStringLiteral("song.flac"),
                       QStringLiteral("media-metadata"),
                       QStringLiteral("Blue Train")),
         filesystemRow(QStringLiteral("location-capability"),
                       QStringLiteral("file"), QStringLiteral("photo.jpg"),
                       QStringLiteral("embedded-location"),
                       QStringLiteral("New York")),
         filesystemRow(QStringLiteral("xattr-capability"),
                       QStringLiteral("file"), QStringLiteral("notes.txt"),
                       QStringLiteral("user-extended-attribute"),
                       QStringLiteral("project cobalt"))});
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("ada"));
    QTRY_COMPARE(controller.compactFileModel()->count(), 4);
    const QHash<QString, QString> expectedBadges{
        {QStringLiteral("report.pdf"), QStringLiteral("Author")},
        {QStringLiteral("song.flac"), QStringLiteral("Media")},
        {QStringLiteral("photo.jpg"), QStringLiteral("Location")},
        {QStringLiteral("notes.txt"), QStringLiteral("Metadata")},
    };
    for (auto index = 0; index < controller.compactFileModel()->count();
         ++index) {
      const auto row = controller.compactFileModel()->get(index);
      QCOMPARE(row.value(QStringLiteral("subtitle")).toString(),
               QStringLiteral("Documents/Projects"));
      QCOMPARE(
          row.value(QStringLiteral("badgeText")).toString(),
          expectedBadges.value(row.value(QStringLiteral("title")).toString()));
      QVERIFY(!row.value(QStringLiteral("excerptText")).toString().isEmpty());
      QVERIFY(!row.contains(QStringLiteral("matchField")));
    }

    controller.selectFullSource(QStringLiteral("files"));
    controller.requestFullQuery(QStringLiteral("metadata"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 4);

    service_.setFiles(
        {filesystemRow(QStringLiteral("/tmp/not-an-opaque-capability"),
                       QStringLiteral("file"), QStringLiteral("unsafe.txt"))});
    service_.setFolders({filesystemRow(
        QStringLiteral("folder-content"), QStringLiteral("folder"),
        QStringLiteral("Documents"), QStringLiteral("document-content"),
        QStringLiteral("must not be shown"))});
    controller.requestCompactQuery(QStringLiteral("unsafe"));
    QTRY_VERIFY(!controller.compactFileErrorText().isEmpty());
    QTRY_VERIFY(!controller.compactFolderErrorText().isEmpty());
    QCOMPARE(controller.compactFileModel()->count(), 0);
    QCOMPARE(controller.compactFolderModel()->count(), 0);

    service_.setFiles({filesystemRow(
        QStringLiteral("unknown-field"), QStringLiteral("file"),
        QStringLiteral("mystery.txt"), QStringLiteral("invented"))});
    service_.setFolders(
        {filesystemRow(QStringLiteral("safe-folder"), QStringLiteral("folder"),
                       QStringLiteral("Documents"))});
    controller.requestCompactQuery(QStringLiteral("mystery"));
    QTRY_VERIFY(!controller.compactFileErrorText().isEmpty());
    QTRY_COMPARE(controller.compactFolderModel()->count(), 1);
    QCOMPARE(controller.compactFileModel()->count(), 0);
  }

  void filesystemMetadataDoesNotHideValidResults() {
    auto oldFile = filesystemRow("old-file", "file", "Archive.txt");
    auto oldFolder = filesystemRow("old-folder", "folder", "Archive");
    oldFile.modificationTimeNanoseconds = -1;
    oldFolder.modificationTimeNanoseconds = -123456789;
    auto empty = filesystemRow("empty", "folder", "Empty");
    empty.sizeBytes = 0;
    service_.setFiles({filesystemRow("file", "file", "Notes.txt"), oldFile});
    service_.setFolders({filesystemRow("folder", "folder", "Projects"),
                         oldFolder, empty});
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();

    controller.requestCompactQuery(QStringLiteral("archive"));
    QTRY_COMPARE(controller.compactFolderModel()->count(), 3);
    QTRY_COMPARE(controller.compactFileModel()->count(), 2);
    QVERIFY(controller.compactFolderErrorText().isEmpty());
    QVERIFY(controller.compactFileErrorText().isEmpty());

    // The Full launcher and the Files search dialog both use these models.
    controller.selectFullSource(QStringLiteral("folders"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 3);
    QVERIFY(controller.fullFolderErrorText().isEmpty());
    controller.requestFullQuery(QStringLiteral("archive"));
    QTRY_COMPARE(controller.fullFolderModel()->count(), 3);
    controller.selectFullSource(QStringLiteral("files"));
    QTRY_COMPARE(controller.fullFileModel()->count(), 2);
    QVERIFY(controller.fullFileErrorText().isEmpty());
  }

  void negativeSizeRejectsEntireFilesystemPage() {
    auto file = filesystemRow("file", "file", "Invalid.txt");
    auto folder = filesystemRow("folder", "folder", "Invalid");
    file.sizeBytes = folder.sizeBytes = -1;
    service_.setFiles({filesystemRow("valid-file", "file", "Notes.txt"), file});
    service_.setFolders({filesystemRow("valid-folder", "folder", "Projects"),
                         folder});
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("invalid"));
    QTRY_VERIFY(!controller.compactFileErrorText().isEmpty());
    QTRY_VERIFY(!controller.compactFolderErrorText().isEmpty());
    QCOMPARE(controller.compactFileModel()->count(), 0);
    QCOMPARE(controller.compactFolderModel()->count(), 0);
  }

  void activationFailuresAreSurfaceScopedAndRemainVisible() {
    service_.setFilesystemActivationStatus(
        QStringLiteral("handler-unavailable"));
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("calc"));
    QTRY_COMPARE(controller.compactFileModel()->count(), 1);
    QCOMPARE(controller.fullActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.compactActivationStatus(), QStringLiteral("idle"));

    controller.activateResult(controller.compactFileModel()->resultIdAt(0),
                              QStringLiteral("file"), QStringLiteral("open"));
    QTRY_COMPARE(controller.compactActivationStatus(),
                 QStringLiteral("handler-unavailable"));
    QVERIFY(!controller.compactActivationErrorText().isEmpty());
    QCOMPARE(controller.fullActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.fullActivationErrorText(), QString());
    const auto visibleError = controller.compactActivationErrorText();
    QTest::qWait(80);
    QCOMPARE(controller.compactActivationErrorText(), visibleError);

    controller.requestCompactQuery(QStringLiteral("fresh"));
    QCOMPARE(controller.compactActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.compactActivationErrorText(), QString());

    service_.setSettingsActivationStatus(QStringLiteral("rejected"));
    controller.selectFullSource(QStringLiteral("settings"));
    QTRY_COMPARE(controller.fullSettingsModel()->count(), 1);
    controller.activateResult(controller.fullSettingsModel()->resultIdAt(0),
                              QStringLiteral("settings"),
                              QStringLiteral("open"));
    QTRY_COMPARE(controller.fullActivationStatus(), QStringLiteral("rejected"));
    QVERIFY(!controller.fullActivationErrorText().isEmpty());
    QCOMPARE(controller.compactActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.compactActivationErrorText(), QString());

    controller.requestFullQuery(QStringLiteral("appearance"));
    QCOMPARE(controller.fullActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.fullActivationErrorText(), QString());
    controller.endSession();
    QCOMPARE(controller.fullActivationStatus(), QStringLiteral("idle"));
    QCOMPARE(controller.compactActivationStatus(), QStringLiteral("idle"));
  }

  void queryStatusAndTypedActivationsRemainCapabilityBound() {
    service_.setFileQueryStatus(QStringLiteral("truncated"));
    QVERIFY(service_.start());
    HyprShelld::SearchdController controller(clientBus_, nullptr);
    waitForReady(controller);
    controller.beginSession();
    controller.requestCompactQuery(QStringLiteral("calc"));
    QTRY_COMPARE(controller.compactApplicationModel()->count(), 1);
    QTRY_COMPARE(controller.compactFileModel()->count(), 1);
    QTRY_COMPARE(controller.compactFolderModel()->count(), 1);
    QTRY_COMPARE(controller.compactWebModel()->count(), 1);
    QVERIFY(!controller.compactFileErrorText().isEmpty());

    controller.selectFullSource(QStringLiteral("settings"));
    QTRY_COMPARE(controller.fullSettingsModel()->count(), 1);

    QSignalSpy accepted(&controller,
                        &HyprShelld::SearchdController::activationAccepted);
    QSignalSpy failed(&controller,
                      &HyprShelld::SearchdController::activationFailed);
    controller.activateResult(QStringLiteral("/tmp/not-a-capability"),
                              QStringLiteral("file"), QStringLiteral("open"));
    QCOMPARE(failed.size(), 1);
    QCOMPARE(service_.filesystemActivations().size(), 0);

    const auto applicationId =
        controller.compactApplicationModel()->resultIdAt(0);
    controller.activateResult(applicationId, QStringLiteral("application"),
                              QStringLiteral("open"), QStringLiteral("token"));
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(service_.applicationActivations().size(), 1);
    const auto applicationActivation =
        service_.applicationActivations().constFirst();
    QCOMPARE(applicationActivation.at(1).toString(),
             QStringLiteral("org.example.Calculator.desktop"));
    QCOMPARE(applicationActivation.at(2).toString(), QString());
    QCOMPARE(applicationActivation.at(3).toString(), QStringLiteral("token"));

    const auto fileId = controller.compactFileModel()->resultIdAt(0);
    controller.activateResult(fileId, QStringLiteral("file"),
                              QStringLiteral("reveal"));
    QTRY_COMPARE(accepted.size(), 2);
    QCOMPARE(service_.filesystemActivations().size(), 1);
    QCOMPARE(service_.filesystemActivations().constFirst().at(1).toString(),
             QStringLiteral("file-capability"));
    QCOMPARE(service_.filesystemActivations().constFirst().at(3).toString(),
             QStringLiteral("reveal"));

    const auto settingsId = controller.fullSettingsModel()->resultIdAt(0);
    controller.activateResult(settingsId, QStringLiteral("settings"),
                              QStringLiteral("open"));
    QTRY_COMPARE(accepted.size(), 3);
    QCOMPARE(service_.settingsActivations().size(), 1);
    QCOMPARE(service_.settingsActivations().constFirst().at(1).toString(),
             QStringLiteral("settings-capability"));

    QCOMPARE(service_.webActivations().size(), 0);
    const auto webId = controller.compactWebModel()->resultIdAt(0);
    controller.activateResult(webId, QStringLiteral("web"),
                              QStringLiteral("search"));
    QTRY_COMPARE(accepted.size(), 4);
    QCOMPARE(service_.webActivations().size(), 1);
    QCOMPARE(
        service_.webActivations().constFirst(),
        QVariantList({QStringLiteral("duckduckgo"), QStringLiteral("calc")}));

    service_.stop();
    QTRY_COMPARE(controller.compactApplicationModel()->count(), 0);
    QCOMPARE(controller.filesystemGeneration(), 0ULL);
    QCOMPARE(controller.filesystemIndexedFiles(), 0ULL);
    QCOMPARE(controller.filesystemIndexedFolders(), 0ULL);
    QCOMPARE(controller.filesystemIndexedContentFiles(), 0ULL);
    QCOMPARE(controller.filesystemIndexedMetadataFiles(), 0ULL);
    QCOMPARE(controller.filesystemIndexSizeBytes(), 0ULL);
    QCOMPARE(controller.filesystemLastSuccessMilliseconds(), -1LL);
    QVERIFY(controller.filesystemSkippedCounts().isEmpty());
    QVERIFY(controller.filesystemRootHealth().isEmpty());
    const auto priorApplicationActivations =
        service_.applicationActivations().size();
    controller.activateResult(applicationId, QStringLiteral("application"),
                              QStringLiteral("open"));
    QCOMPARE(service_.applicationActivations().size(),
             priorApplicationActivations);
  }

private:
  void waitForReady(HyprShelld::SearchdController &controller) {
    QTRY_COMPARE_WITH_TIMEOUT(controller.applicationStatus(),
                              QStringLiteral("ready"), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(controller.filesystemStatus(),
                              QStringLiteral("changes-delayed"), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(controller.webStatus(), QStringLiteral("ready"),
                              3000);
  }

  QDBusConnection clientBus_ = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus,
      QStringLiteral("searchd-controller-client-test"));
  QDBusConnection serviceBus_ = QDBusConnection::connectToBus(
      QDBusConnection::SessionBus,
      QStringLiteral("searchd-controller-service-test"));
  FakeSearch service_{serviceBus_};
};

QTEST_GUILESS_MAIN(SearchdControllerTest)

#include "searchd_controller_test.moc"
