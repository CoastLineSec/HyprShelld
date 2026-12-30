#include "searchd/filesystem_result_resolver.h"
#include "searchd/launcher_core.h"
#include "searchd/search_service.h"
#include "searchd/search_uri_opener.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QTemporaryDir>
#include <QWaitCondition>
#include <QtTest>

#include <filesystem>
#include <memory>
#include <utility>

using namespace HyprShelld;
using namespace HyprShelld::Searchd;

namespace {

class EmptyCatalog final : public ApplicationCatalogSource {
public:
  EmptyCatalog() {
    auto snapshot = ApplicationCatalogSnapshot::create(1, {});
    Q_ASSERT(snapshot.has_value());
    snapshot_ = std::make_shared<ApplicationCatalogSnapshot>(
        std::move(snapshot.value()));
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return snapshot_;
  }

private:
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

class RecordingUriOpener final : public SearchUriOpener {
public:
  struct Call final {
    QString action;
    QUrl uri;
  };

  SearchUriOpenStatus open(const QUrl &uri) override {
    const QMutexLocker lock(&mutex_);
    calls_.append({QStringLiteral("open"), uri});
    return status_;
  }

  SearchUriOpenStatus reveal(const QUrl &uri) override {
    const QMutexLocker lock(&mutex_);
    calls_.append({QStringLiteral("reveal"), uri});
    return status_;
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
  SearchUriOpenStatus status_ = SearchUriOpenStatus::Accepted;
};

class RebuildGate final {
public:
  void block() {
    const QMutexLocker lock(&mutex_);
    blocked_ = true;
  }

  void release() {
    const QMutexLocker lock(&mutex_);
    blocked_ = false;
    condition_.wakeAll();
  }

  void wait(const std::stop_token cancellation) {
    QMutexLocker lock(&mutex_);
    ++enteredCount_;
    condition_.wakeAll();
    while (blocked_ && !cancellation.stop_requested())
      condition_.wait(&mutex_, 10);
  }

  [[nodiscard]] int enteredCount() const {
    const QMutexLocker lock(&mutex_);
    return enteredCount_;
  }

private:
  mutable QMutex mutex_;
  QWaitCondition condition_;
  bool blocked_ = false;
  int enteredCount_ = 0;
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

[[nodiscard]] SearchFilesystemConfig
filesystemConfig(const QString &root, const bool enabled = true) {
  return SearchFilesystemConfig{
      .enabled = enabled,
      .roots = {{.path = root, .excludedRelativePathPrefixes = {}}},
      .includeHidden = false,
      .followSymlinks = false,
      .includeNestedMounts = false,
      .allowRemoteFilesystems = false,
  };
}

struct State final {
  QString status;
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
};

[[nodiscard]] State state(SearchService &service) {
  State result;
  result.status = service.GetFilesystemIndexState(
      result.revision, result.generation, result.files, result.folders,
      result.contentFiles, result.metadataFiles, result.bytes,
      result.lastSuccess, result.skipped, result.rootHealth, result.error);
  return result;
}

[[nodiscard]] bool usable(const State &value) {
  return (value.status == QStringLiteral("ready") ||
          value.status == QStringLiteral("changes-delayed") ||
          value.status == QStringLiteral("partial")) &&
         value.generation != 0;
}

} // namespace

class SearchdProviderRuntimeTest final : public QObject {
  Q_OBJECT

private slots:
  void defaultsOffDoNotTouchStorage() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    const auto parent = QFileInfo(database).absolutePath();

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));

    QCOMPARE(state(service).status, QStringLiteral("off"));
    QVERIFY(!QFileInfo::exists(parent));
    QCOMPARE(service.RescanFilesystemIndex(), QStringLiteral("unavailable"));
    QCOMPARE(service.RebuildFilesystemIndex(), QStringLiteral("unavailable"));
    QVERIFY(!QFileInfo::exists(parent));

    auto disabled = filesystemConfig(temporary.path(), false);
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{}, disabled,
                                             1));
    QCOMPARE(state(service).status, QStringLiteral("off"));
    QCOMPARE(state(service).generation, 0ULL);
    QVERIFY(!QFileInfo::exists(parent));
  }

  void privateDatabaseCreationNeverFollowsSymlinks() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto indexedRoot = temporary.filePath(QStringLiteral("root"));
    const auto outside = temporary.filePath(QStringLiteral("outside"));
    QVERIFY(writeFile(indexedRoot + QStringLiteral("/fixture.txt")));
    QVERIFY(QDir().mkpath(outside));
    const auto linkedParent = temporary.filePath(QStringLiteral("cache-link"));
    QVERIFY(QFile::link(outside, linkedParent));
    const auto database =
        linkedParent + QStringLiteral("/searchd/filesystem.sqlite3");

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             filesystemConfig(indexedRoot), 1));
    QTRY_COMPARE_WITH_TIMEOUT(state(service).status, QStringLiteral("failed"),
                              10000);
    QCOMPARE(state(service).error,
             QStringLiteral("database-location-rejected"));
    QVERIFY(!QFileInfo::exists(outside +
                               QStringLiteral("/searchd/filesystem.sqlite3")));
    QVERIFY(!QFileInfo::exists(outside + QStringLiteral("/searchd")));

    QCOMPARE(service.DeleteFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        state(service).status != QStringLiteral("deleting"), 10000);
    QCOMPARE(state(service).error,
             QStringLiteral("database-location-rejected"));
    QVERIFY(!QFileInfo::exists(outside + QStringLiteral("/searchd")));
  }

  void configurationReplacementPublishesOnlyTheNewestPolicy() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto firstRoot = temporary.filePath(QStringLiteral("first-root"));
    const auto secondRoot = temporary.filePath(QStringLiteral("second-root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(firstRoot + QStringLiteral("/first-only.txt")));
    QVERIFY(writeFile(secondRoot + QStringLiteral("/second-only.txt")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             filesystemConfig(firstRoot), 1));
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             filesystemConfig(secondRoot), 2));

    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto current = state(service);
    QCOMPARE(current.revision, 2ULL);

    qulonglong generation = 0;
    QString queryStatus;
    const auto staleRows = service.QueryFilesystem(
        QStringLiteral("first-root"), current.generation,
        QStringLiteral("file"), QStringLiteral("first-only"), 8, generation,
        queryStatus);
    QVERIFY(staleRows.isEmpty());
    QCOMPARE(generation, current.generation);

    const auto currentRows = service.QueryFilesystem(
        QStringLiteral("second-root"), current.generation,
        QStringLiteral("file"), QStringLiteral("second-only"), 8, generation,
        queryStatus);
    QCOMPARE(currentRows.size(), 1);
    QCOMPARE(currentRows.first().name, QStringLiteral("second-only.txt"));
    QCOMPARE(currentRows.first().displayLocation, secondRoot);
  }

  void lifecycleQueriesActionsPolicyAndExpiry() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root + QStringLiteral("/Documents/Quarterly Report.txt"),
                      QByteArrayLiteral("report")));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/Project Archive")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    RebuildGate rebuildGate;
    SearchService service(core, QDBusConnection::sessionBus(), {},
                          SearchServiceRuntimeLimits{
                              .filesystemCapabilityLifetimeMilliseconds = 1000,
                              .filesystemRebuildHook =
                                  [&rebuildGate](const std::stop_token token) {
                                    rebuildGate.wait(token);
                                  },
                          });
    RecordingUriOpener opener;
    service.setUriOpener(&opener);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));

    auto config = filesystemConfig(root);
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 10));
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto initial = state(service);
    QCOMPARE(initial.revision, 10ULL);
    QVERIFY(initial.files >= 1);
    QVERIFY(initial.folders >= 2);
    QCOMPARE(initial.contentFiles, 0ULL);
    QCOMPARE(initial.metadataFiles, 0ULL);
    QCOMPARE(initial.rootHealth.size(), 1);
    QCOMPARE(initial.rootHealth.first().configuredRootIndex, 0U);
    QCOMPARE(initial.rootHealth.first().status, QStringLiteral("ready"));
    QVERIFY(initial.rootHealth.first().watchedDirectories > 0);
    QCOMPARE(initial.rootHealth.first().indexedFiles, initial.files);
    QCOMPARE(initial.rootHealth.first().indexedFolders, initial.folders);
    QVERIFY(initial.bytes > 0);
    QVERIFY(initial.lastSuccess > 0);
    QCOMPARE(initial.error, QStringLiteral("none"));

    qulonglong retainedGeneration = 0;
    QString retainedStatus;
    const auto retainedRows = service.QueryFilesystem(
        QStringLiteral("retained-during-refresh"), initial.generation,
        QStringLiteral("file"), QStringLiteral("Quarterly"), 8,
        retainedGeneration, retainedStatus);
    QCOMPARE(retainedGeneration, initial.generation);
    QCOMPARE(retainedRows.size(), 1);

    const auto initialHookEntries = rebuildGate.enteredCount();
    rebuildGate.block();
    QCOMPARE(service.RescanFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        rebuildGate.enteredCount() >= initialHookEntries + 1, 10000);
    QCOMPARE(state(service).status, QStringLiteral("updating"));
    QCOMPARE(state(service).generation, initial.generation);
    QCOMPARE(state(service).revision, initial.revision);
    QCOMPARE(service
                 .ListFilesystemActions(
                     QStringLiteral("retained-during-refresh"),
                     retainedRows.first().resultId, initial.generation)
                 .size(),
             2);

    QElapsedTimer held;
    held.start();
    QCOMPARE(service.RebuildFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        rebuildGate.enteredCount() >= initialHookEntries + 2, 10000);
    QCOMPARE(state(service).status, QStringLiteral("updating"));
    QCOMPARE(state(service).generation, initial.generation);

    QVERIFY(writeFile(root + QStringLiteral("/Documents/Watched Change.txt"),
                      QByteArrayLiteral("watch")));
    // A watch notification must not cancel a manual build. Hold it past
    // debounce, then require a single follow-up after promotion.
    QTest::qWait(500);
    QCOMPARE(rebuildGate.enteredCount(), initialHookEntries + 2);
    QCOMPARE(state(service).generation, initial.generation);
    QCOMPARE(state(service).status, QStringLiteral("updating"));

    qulonglong inFlightGeneration = 0;
    QString inFlightStatus;
    const auto inFlightRows = service.QueryFilesystem(
        QStringLiteral("retained-until-promotion"), initial.generation,
        QStringLiteral("file"), QStringLiteral("Quarterly"), 8,
        inFlightGeneration, inFlightStatus);
    QCOMPARE(inFlightGeneration, initial.generation);
    QCOMPARE(inFlightRows.size(), 1);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("retained-until-promotion"),
                 inFlightRows.first().resultId, initial.generation,
                 QStringLiteral("open")),
             QStringLiteral("accepted"));
    QCOMPARE(opener.calls().size(), 1);

    rebuildGate.release();
    // The cooldown includes ten times the time spent behind the gate.
    // Publication precedes watch installation. Check one settled snapshot.
    const int waitMs = 10000 + 10 * int(held.elapsed());
    State watched;
    const auto installed = [&] {
      watched = state(service);
      return watched.generation == initial.generation + 2 &&
             (watched.status == QStringLiteral("ready") ||
              watched.status == QStringLiteral("partial"));
    };
    QTRY_VERIFY_WITH_TIMEOUT(installed(), waitMs);
    QCOMPARE(rebuildGate.enteredCount(), initialHookEntries + 3);
    const auto watchedGeneration = watched.generation;
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("retained-until-promotion"),
                 inFlightRows.first().resultId, initial.generation,
                 QStringLiteral("open")),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener.calls().size(), 1);
    opener.clear();

    qulonglong watchedQueryGeneration = 0;
    QString watchedQueryStatus;
    const auto watchedRows = service.QueryFilesystem(
        QStringLiteral("watched-change"), watchedGeneration,
        QStringLiteral("file"), QStringLiteral("Watched Change"), 8,
        watchedQueryGeneration, watchedQueryStatus);
    QCOMPARE(watchedQueryGeneration, watchedGeneration);
    QCOMPARE(watchedRows.size(), 1);
    QCOMPARE(watchedRows.first().name, QStringLiteral("Watched Change.txt"));

    qulonglong browseGeneration = 0;
    QString browseStatus;
    const auto folderBrowse = service.QueryFilesystem(
        QStringLiteral("folders-browse"), watchedGeneration,
        QStringLiteral("folder"), QString{}, 1, browseGeneration, browseStatus);
    QCOMPARE(browseGeneration, watchedGeneration);
    QCOMPARE(folderBrowse.size(), 1);
    QCOMPARE(folderBrowse.first().name, QStringLiteral("Documents"));
    QVERIFY(browseStatus == QStringLiteral("truncated") ||
            browseStatus == QStringLiteral("partial-truncated"));

    qulonglong invalidBrowseGeneration = 99;
    QString invalidBrowseStatus = QStringLiteral("unexpected");
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("whitespace-browse"),
                                 watchedGeneration, QStringLiteral("folder"),
                                 QStringLiteral("   "), 1,
                                 invalidBrowseGeneration, invalidBrowseStatus)
                .isEmpty());
    QCOMPARE(invalidBrowseGeneration, 0ULL);
    QVERIFY(invalidBrowseStatus.isEmpty());

    qulonglong fileGeneration = 0;
    QString fileStatus;
    const auto files = service.QueryFilesystem(
        QStringLiteral("files-1"), watchedGeneration, QStringLiteral("file"),
        QStringLiteral("Quarterly"), 8, fileGeneration, fileStatus);
    QCOMPARE(fileGeneration, watchedGeneration);
    QVERIFY(fileStatus == QStringLiteral("complete") ||
            fileStatus == QStringLiteral("partial"));
    QCOMPARE(files.size(), 1);
    QCOMPARE(files.first().name, QStringLiteral("Quarterly Report.txt"));
    QCOMPARE(files.first().relativeParent, QStringLiteral("Documents"));
    QCOMPARE(files.first().displayLocation,
             root + QStringLiteral("/Documents"));
    QCOMPARE(files.first().kind, QStringLiteral("file"));
    QVERIFY(!files.first().resultId.contains(root));
    QVERIFY(!files.first().resultId.contains(files.first().name));

    qulonglong folderGeneration = 0;
    QString folderStatus;
    const auto folders = service.QueryFilesystem(
        QStringLiteral("folders-1"), watchedGeneration,
        QStringLiteral("folder"), QStringLiteral("Project"), 8,
        folderGeneration, folderStatus);
    QCOMPARE(folderGeneration, watchedGeneration);
    QCOMPARE(folders.size(), 1);
    QCOMPARE(folders.first().name, QStringLiteral("Project Archive"));
    QCOMPARE(folders.first().kind, QStringLiteral("folder"));

    const auto actions = service.ListFilesystemActions(
        QStringLiteral("files-1"), files.first().resultId, watchedGeneration);
    QCOMPARE(actions,
             HyprShelld::Search1::FilesystemActionRows({
                 {QStringLiteral("open"), QStringLiteral("Open")},
                 {QStringLiteral("reveal"), QStringLiteral("Show in Folder")},
             }));
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("files-1"), QStringLiteral("not-a-capability"),
                 watchedGeneration, QStringLiteral("open")),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener.calls().size(), 0);

    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("files-1"), files.first().resultId,
                 watchedGeneration, QStringLiteral("open")),
             QStringLiteral("accepted"));
    QCOMPARE(opener.calls().size(), 1);
    QCOMPARE(opener.calls().first().action, QStringLiteral("open"));
    QCOMPARE(opener.calls().first().uri.scheme(), QStringLiteral("file"));
    QCOMPARE(opener.calls().first().uri.toLocalFile(),
             root + QStringLiteral("/Documents/Quarterly Report.txt"));

    QTest::qWait(1050);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("folders-1"), folders.first().resultId,
                 watchedGeneration, QStringLiteral("reveal")),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener.calls().size(), 1);

    qulonglong replacementGeneration = 0;
    QString replacementStatus;
    const auto replacement = service.QueryFilesystem(
        QStringLiteral("files-policy"), watchedGeneration,
        QStringLiteral("file"), QStringLiteral("Quarterly"), 8,
        replacementGeneration, replacementStatus);
    QCOMPARE(replacement.size(), 1);
    QVERIFY(writeFile(root + QStringLiteral("/.new-hidden.txt")));
    const auto addedRoot = temporary.filePath(QStringLiteral("added-root"));
    QVERIFY(writeFile(addedRoot + QStringLiteral("/broadening-only.txt")));

    const auto broadeningHookEntries = rebuildGate.enteredCount();
    rebuildGate.block();
    config.includeHidden = true;
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 11));
    QTRY_VERIFY_WITH_TIMEOUT(
        rebuildGate.enteredCount() >= broadeningHookEntries + 1, 10000);
    QCOMPARE(state(service).status, QStringLiteral("updating"));
    QCOMPARE(state(service).generation, watchedGeneration);
    QCOMPARE(state(service).revision, 10ULL);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("files-policy"), replacement.first().resultId,
                 watchedGeneration, QStringLiteral("open")),
             QStringLiteral("accepted"));
    QCOMPARE(opener.calls().size(), 2);

    qulonglong hiddenGeneration = 0;
    QString hiddenStatus;
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("hidden-before-promotion"),
                                 watchedGeneration, QStringLiteral("file"),
                                 QStringLiteral("new-hidden"), 8,
                                 hiddenGeneration, hiddenStatus)
                .isEmpty());
    QCOMPARE(hiddenGeneration, watchedGeneration);

    // Supersede the first broadening while it is blocked. Only the newest
    // desired policy may be promoted.
    config.roots.append(
        {.path = addedRoot, .excludedRelativePathPrefixes = {}});
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 12));
    QTRY_VERIFY_WITH_TIMEOUT(
        rebuildGate.enteredCount() >= broadeningHookEntries + 2, 10000);
    QCOMPARE(state(service).generation, watchedGeneration);
    QCOMPARE(state(service).revision, 10ULL);
    qulonglong addedGeneration = 0;
    QString addedStatus;
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("added-before-promotion"),
                                 watchedGeneration, QStringLiteral("file"),
                                 QStringLiteral("broadening-only"), 8,
                                 addedGeneration, addedStatus)
                .isEmpty());
    QCOMPARE(addedGeneration, watchedGeneration);

    rebuildGate.release();
    QTRY_VERIFY_WITH_TIMEOUT(state(service).generation > watchedGeneration,
                             10000);
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto broadened = state(service);
    QCOMPARE(broadened.revision, 12ULL);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("files-policy"), replacement.first().resultId,
                 watchedGeneration, QStringLiteral("open")),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener.calls().size(), 2);
    const auto hiddenRows = service.QueryFilesystem(
        QStringLiteral("hidden-after-promotion"), broadened.generation,
        QStringLiteral("file"), QStringLiteral("new-hidden"), 8,
        hiddenGeneration, hiddenStatus);
    QCOMPARE(hiddenRows.size(), 1);
    const auto addedRows = service.QueryFilesystem(
        QStringLiteral("added-after-promotion"), broadened.generation,
        QStringLiteral("file"), QStringLiteral("broadening-only"), 8,
        addedGeneration, addedStatus);
    QCOMPARE(addedRows.size(), 1);

    auto disabled = config;
    disabled.enabled = false;
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{}, disabled,
                                             13));
    const auto off = state(service);
    QCOMPARE(off.status, QStringLiteral("off"));
    QCOMPARE(off.generation, 0ULL);
    QCOMPARE(off.files, broadened.files);
    QCOMPARE(off.folders, broadened.folders);
    QCOMPARE(off.contentFiles, broadened.contentFiles);
    QCOMPARE(off.metadataFiles, broadened.metadataFiles);
    QCOMPARE(off.bytes, broadened.bytes);
    QCOMPARE(off.lastSuccess, broadened.lastSuccess);
    QCOMPARE(off.skipped, broadened.skipped);
    QCOMPARE(off.rootHealth.size(), broadened.rootHealth.size());
    for (const auto &rootHealth : off.rootHealth) {
      QCOMPARE(rootHealth.status, QStringLiteral("watch-unavailable"));
      QCOMPARE(rootHealth.watchedDirectories, 0ULL);
    }
    qulonglong unavailableGeneration = 99;
    QString unavailableStatus = QStringLiteral("unexpected");
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("disabled"), 1,
                                 QStringLiteral("file"),
                                 QStringLiteral("Quarterly"), 8,
                                 unavailableGeneration, unavailableStatus)
                .isEmpty());
    QCOMPARE(unavailableGeneration, 0ULL);
    QVERIFY(unavailableStatus.isEmpty());

    QCOMPARE(service.DeleteFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        state(service).status != QStringLiteral("deleting"), 10000);
    const auto deleted = state(service);
    QCOMPARE(deleted.status, QStringLiteral("off"));
    QCOMPARE(deleted.generation, 0ULL);
    QCOMPARE(deleted.files, 0ULL);
    QCOMPARE(deleted.folders, 0ULL);
    QCOMPARE(deleted.contentFiles, 0ULL);
    QCOMPARE(deleted.metadataFiles, 0ULL);
    QCOMPARE(deleted.bytes, 0ULL);
    QCOMPARE(deleted.lastSuccess, -1LL);
    QVERIFY(deleted.skipped.isEmpty() ||
            std::ranges::all_of(deleted.skipped, [](const auto &row) {
              return row.count == 0;
            }));
    QVERIFY(deleted.rootHealth.isEmpty());
  }

  void disabledMasterReportsStoredIndexAfterServiceRestart() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root + QStringLiteral("/persisted.txt")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    qulonglong storedBytes = 0;
    {
      SearchService first(core, QDBusConnection::sessionBus());
      QVERIFY(first.setFilesystemDatabasePath(nativePath(database)));
      QVERIFY(first.applySearchConfiguration(SearchExperienceConfig{},
                                             filesystemConfig(root), 1));
      QTRY_VERIFY_WITH_TIMEOUT(usable(state(first)), 10000);
      storedBytes = state(first).bytes;
      QVERIFY(storedBytes > 0);
    }

    SearchService restarted(core, QDBusConnection::sessionBus());
    QVERIFY(restarted.setFilesystemDatabasePath(nativePath(database)));
    QVERIFY(restarted.applySearchConfiguration(
        SearchExperienceConfig{}, filesystemConfig(root, false), 2));
    const auto off = state(restarted);
    QCOMPARE(off.status, QStringLiteral("off"));
    QCOMPARE(off.revision, 2ULL);
    QCOMPARE(off.generation, 0ULL);
    QCOMPARE(off.bytes, storedBytes);
    QCOMPARE(off.files, 0ULL);
    QCOMPARE(off.folders, 0ULL);

    qulonglong queryGeneration = 99;
    QString queryStatus = QStringLiteral("unexpected");
    QVERIFY(restarted
                .QueryFilesystem(QStringLiteral("restart-off"), 1,
                                 QStringLiteral("file"),
                                 QStringLiteral("persisted"), 8,
                                 queryGeneration, queryStatus)
                .isEmpty());
    QCOMPARE(queryGeneration, 0ULL);
    QVERIFY(queryStatus.isEmpty());

    QCOMPARE(restarted.DeleteFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        state(restarted).status != QStringLiteral("deleting"), 10000);
    QCOMPARE(state(restarted).status, QStringLiteral("off"));
    QCOMPARE(state(restarted).bytes, 0ULL);
    QVERIFY(!QFileInfo::exists(database));
  }

  void failedReplacementRetainsCommittedQueryAndRetry() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root + QStringLiteral("/retained.txt")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    RebuildGate rebuildGate;
    SearchService service(core, QDBusConnection::sessionBus(), {},
                          SearchServiceRuntimeLimits{
                              .filesystemRebuildHook =
                                  [&rebuildGate](const std::stop_token token) {
                                    rebuildGate.wait(token);
                                  },
                          });
    RecordingUriOpener opener;
    service.setUriOpener(&opener);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             filesystemConfig(root), 1));
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto committed = state(service);

    qulonglong queryGeneration = 0;
    QString queryStatus;
    const auto beforeFailure = service.QueryFilesystem(
        QStringLiteral("before-failed-replacement"), committed.generation,
        QStringLiteral("file"), QStringLiteral("retained"), 8, queryGeneration,
        queryStatus);
    QCOMPARE(beforeFailure.size(), 1);
    QCOMPARE(queryGeneration, committed.generation);

    // An unexpected non-file sidecar makes the replacement fail before its
    // rename, leaving the committed database byte-for-byte untouched.
    const auto blockingSidecar = database + QStringLiteral("-journal");
    QVERIFY(QDir().mkpath(blockingSidecar));
    QCOMPARE(service.RescanFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_COMPARE_WITH_TIMEOUT(state(service).status, QStringLiteral("failed"),
                              10000);
    const auto failed = state(service);
    QCOMPARE(failed.generation, committed.generation);
    QCOMPARE(failed.revision, committed.revision);
    QCOMPARE(failed.files, committed.files);
    QCOMPARE(failed.folders, committed.folders);
    QCOMPARE(failed.bytes, committed.bytes);
    QCOMPARE(failed.error, QStringLiteral("storage-failure"));
    QVERIFY(QDir().rmdir(blockingSidecar));

    const auto afterFailure = service.QueryFilesystem(
        QStringLiteral("after-failed-replacement"), committed.generation,
        QStringLiteral("file"), QStringLiteral("retained"), 8, queryGeneration,
        queryStatus);
    QCOMPARE(afterFailure.size(), 1);
    QCOMPARE(queryGeneration, committed.generation);
    QCOMPARE(service
                 .ListFilesystemActions(
                     QStringLiteral("before-failed-replacement"),
                     beforeFailure.first().resultId, committed.generation)
                 .size(),
             2);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("before-failed-replacement"),
                 beforeFailure.first().resultId, committed.generation,
                 QStringLiteral("open")),
             QStringLiteral("accepted"));
    QCOMPARE(opener.calls().size(), 1);

    const auto retryHookEntries = rebuildGate.enteredCount();
    rebuildGate.block();
    QCOMPARE(service.RebuildFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(rebuildGate.enteredCount() >= retryHookEntries + 1,
                             10000);
    QCOMPARE(state(service).status, QStringLiteral("updating"));
    QCOMPARE(state(service).generation, committed.generation);
    QCOMPARE(state(service).error, QStringLiteral("none"));
    rebuildGate.release();
    QTRY_VERIFY_WITH_TIMEOUT(state(service).generation > committed.generation,
                             10000);
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    QCOMPARE(service.ActivateFilesystemResult(
                 QStringLiteral("before-failed-replacement"),
                 beforeFailure.first().resultId, committed.generation,
                 QStringLiteral("open")),
             QStringLiteral("result-unavailable"));
    QCOMPARE(opener.calls().size(), 1);
  }

  void restrictivePolicyChangesWithdrawImmediately_data() {
    QTest::addColumn<QString>("mutation");
    for (const auto &mutation : {
             QStringLiteral("master-off"),
             QStringLiteral("remove-root"),
             QStringLiteral("add-exclusion"),
             QStringLiteral("hidden-off"),
             QStringLiteral("symlinks-off"),
             QStringLiteral("nested-mounts-off"),
             QStringLiteral("remote-filesystems-off"),
             QStringLiteral("text-content-off"),
             QStringLiteral("source-content-off"),
             QStringLiteral("document-content-off"),
             QStringLiteral("document-properties-off"),
             QStringLiteral("media-metadata-off"),
             QStringLiteral("embedded-location-off"),
             QStringLiteral("extended-attributes-off"),
             QStringLiteral("input-size-down"),
             QStringLiteral("excerpts-off"),
             QStringLiteral("mixed-broadening-and-tightening"),
         }) {
      QTest::newRow(qPrintable(mutation)) << mutation;
    }
  }

  void restrictivePolicyChangesWithdrawImmediately() {
    QFETCH(QString, mutation);

    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto firstRoot = temporary.filePath(QStringLiteral("first-root"));
    const auto secondRoot = temporary.filePath(QStringLiteral("second-root"));
    const auto addedRoot = temporary.filePath(QStringLiteral("added-root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(firstRoot + QStringLiteral("/first-retained.txt")));
    QVERIFY(writeFile(secondRoot + QStringLiteral("/second-retained.txt")));
    QVERIFY(writeFile(addedRoot + QStringLiteral("/newly-added.txt")));

    auto permissive = filesystemConfig(firstRoot);
    permissive.roots.append(
        {.path = secondRoot, .excludedRelativePathPrefixes = {}});
    permissive.includeHidden = true;
    permissive.followSymlinks = true;
    permissive.includeNestedMounts = true;
    permissive.allowRemoteFilesystems = true;
    permissive.searchTextAndMarkupContents = true;
    permissive.searchSourceCodeContents = true;
    permissive.searchDocumentContents = true;
    permissive.searchDocumentProperties = true;
    permissive.searchMediaMetadata = true;
    permissive.searchEmbeddedGpsLocation = true;
    permissive.searchUserExtendedAttributes = true;
    permissive.maximumExtractedInputSize = SearchFilesystemInputSizeMiB::MiB25;
    permissive.showMatchedExcerpts = true;

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    RebuildGate rebuildGate;
    SearchService service(core, QDBusConnection::sessionBus(), {},
                          SearchServiceRuntimeLimits{
                              .filesystemRebuildHook =
                                  [&rebuildGate](const std::stop_token token) {
                                    rebuildGate.wait(token);
                                  },
                          });
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             permissive, 1));
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto committed = state(service);

    qulonglong resultGeneration = 0;
    QString queryStatus;
    const auto rows = service.QueryFilesystem(
        QStringLiteral("tightening-capability"), committed.generation,
        QStringLiteral("file"), QStringLiteral("first-retained"), 8,
        resultGeneration, queryStatus);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(resultGeneration, committed.generation);

    auto restrictive = permissive;
    if (mutation == QStringLiteral("master-off")) {
      restrictive.enabled = false;
    } else if (mutation == QStringLiteral("remove-root")) {
      restrictive.roots.removeLast();
    } else if (mutation == QStringLiteral("add-exclusion")) {
      restrictive.roots[0].excludedRelativePathPrefixes.append(
          QStringLiteral("private"));
    } else if (mutation == QStringLiteral("hidden-off")) {
      restrictive.includeHidden = false;
    } else if (mutation == QStringLiteral("symlinks-off")) {
      restrictive.followSymlinks = false;
    } else if (mutation == QStringLiteral("nested-mounts-off")) {
      restrictive.includeNestedMounts = false;
    } else if (mutation == QStringLiteral("remote-filesystems-off")) {
      restrictive.allowRemoteFilesystems = false;
    } else if (mutation == QStringLiteral("text-content-off")) {
      restrictive.searchTextAndMarkupContents = false;
    } else if (mutation == QStringLiteral("source-content-off")) {
      restrictive.searchSourceCodeContents = false;
    } else if (mutation == QStringLiteral("document-content-off")) {
      restrictive.searchDocumentContents = false;
    } else if (mutation == QStringLiteral("document-properties-off")) {
      restrictive.searchDocumentProperties = false;
    } else if (mutation == QStringLiteral("media-metadata-off")) {
      restrictive.searchMediaMetadata = false;
      restrictive.searchEmbeddedGpsLocation = false;
    } else if (mutation == QStringLiteral("embedded-location-off")) {
      restrictive.searchEmbeddedGpsLocation = false;
    } else if (mutation == QStringLiteral("extended-attributes-off")) {
      restrictive.searchUserExtendedAttributes = false;
    } else if (mutation == QStringLiteral("input-size-down")) {
      restrictive.maximumExtractedInputSize =
          SearchFilesystemInputSizeMiB::MiB5;
    } else if (mutation == QStringLiteral("excerpts-off")) {
      restrictive.showMatchedExcerpts = false;
    } else if (mutation == QStringLiteral("mixed-broadening-and-tightening")) {
      restrictive.includeHidden = false;
      restrictive.roots.append(
          {.path = addedRoot, .excludedRelativePathPrefixes = {}});
    } else {
      QFAIL("unhandled policy mutation fixture");
    }

    const auto hookEntries = rebuildGate.enteredCount();
    rebuildGate.block();
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             restrictive, 2));
    const auto withdrawn = state(service);
    QCOMPARE(withdrawn.generation, 0ULL);
    QCOMPARE(withdrawn.revision, 2ULL);
    QCOMPARE(withdrawn.status, restrictive.enabled ? QStringLiteral("building")
                                                   : QStringLiteral("off"));
    resultGeneration = 99;
    queryStatus = QStringLiteral("unexpected");
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("after-tightening"),
                                 committed.generation, QStringLiteral("file"),
                                 QStringLiteral("first-retained"), 8,
                                 resultGeneration, queryStatus)
                .isEmpty());
    QCOMPARE(resultGeneration, 0ULL);
    QVERIFY(queryStatus.isEmpty());
    QVERIFY(service
                .ListFilesystemActions(QStringLiteral("tightening-capability"),
                                       rows.first().resultId,
                                       committed.generation)
                .isEmpty());

    if (restrictive.enabled) {
      QTRY_VERIFY_WITH_TIMEOUT(rebuildGate.enteredCount() >= hookEntries + 1,
                               10000);
    }
    rebuildGate.release();
  }

  void failedTighteningRemainsNonqueryableButDeletable() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root + QStringLiteral("/.sensitive-hidden.txt")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    auto permissive = filesystemConfig(root);
    permissive.includeHidden = true;
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             permissive, 1));
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto committed = state(service);
    QVERIFY(committed.bytes > 0);

    qulonglong generation = 0;
    QString queryStatus;
    const auto sensitiveRows = service.QueryFilesystem(
        QStringLiteral("sensitive-before-tightening"), committed.generation,
        QStringLiteral("file"), QStringLiteral("sensitive-hidden"), 8,
        generation, queryStatus);
    QCOMPARE(sensitiveRows.size(), 1);

    const auto blockingSidecar = database + QStringLiteral("-journal");
    QVERIFY(QDir().mkpath(blockingSidecar));
    auto restrictive = permissive;
    restrictive.includeHidden = false;
    QVERIFY(service.applySearchConfiguration(SearchExperienceConfig{},
                                             restrictive, 2));
    QCOMPARE(state(service).status, QStringLiteral("building"));
    QCOMPARE(state(service).generation, 0ULL);
    QCOMPARE(state(service).bytes, committed.bytes);
    QTRY_COMPARE_WITH_TIMEOUT(state(service).status, QStringLiteral("failed"),
                              10000);
    const auto failed = state(service);
    QCOMPARE(failed.generation, 0ULL);
    QCOMPARE(failed.revision, 2ULL);
    QCOMPARE(failed.bytes, committed.bytes);
    QCOMPARE(failed.error, QStringLiteral("storage-failure"));

    generation = 99;
    queryStatus = QStringLiteral("unexpected");
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("sensitive-after-tightening"),
                                 committed.generation, QStringLiteral("file"),
                                 QStringLiteral("sensitive-hidden"), 8,
                                 generation, queryStatus)
                .isEmpty());
    QCOMPARE(generation, 0ULL);
    QVERIFY(queryStatus.isEmpty());
    QVERIFY(service
                .ListFilesystemActions(
                    QStringLiteral("sensitive-before-tightening"),
                    sensitiveRows.first().resultId, committed.generation)
                .isEmpty());

    QVERIFY(QDir().rmdir(blockingSidecar));
    QCOMPARE(service.DeleteFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        state(service).status != QStringLiteral("deleting"), 10000);
    QCOMPARE(state(service).bytes, 0ULL);
    QVERIFY(!QFileInfo::exists(database));
  }

  void corruptIndexFailsClosedAndDeleteIsExact() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    QVERIFY(writeFile(root + QStringLiteral("/needle.txt")));

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    QVERIFY(service.setFilesystemDatabasePath(nativePath(database)));
    auto config = filesystemConfig(root);
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 1));
    QTRY_VERIFY_WITH_TIMEOUT(usable(state(service)), 10000);
    const auto generation = state(service).generation;

    QVERIFY(writeFile(database, QByteArrayLiteral("not a sqlite database")));
    qulonglong returnedGeneration = 0;
    QString queryStatus;
    QVERIFY(service
                .QueryFilesystem(QStringLiteral("corrupt"), generation,
                                 QStringLiteral("file"),
                                 QStringLiteral("needle"), 8,
                                 returnedGeneration, queryStatus)
                .isEmpty());
    QCOMPARE(state(service).status, QStringLiteral("failed"));
    QCOMPARE(state(service).generation, 0ULL);
    QCOMPARE(state(service).error, QStringLiteral("database-failure"));

    const auto keep = database + QStringLiteral("-keep");
    QVERIFY(writeFile(database + QStringLiteral("-wal")));
    QVERIFY(writeFile(database + QStringLiteral("-shm")));
    QVERIFY(writeFile(keep));
    config.enabled = false;
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 2));
    QCOMPARE(service.DeleteFilesystemIndex(), QStringLiteral("accepted"));
    QTRY_VERIFY_WITH_TIMEOUT(
        state(service).status != QStringLiteral("deleting"), 10000);
    QCOMPARE(state(service).status, QStringLiteral("off"));
    QVERIFY(!QFileInfo::exists(database));
    QVERIFY(!QFileInfo::exists(database + QStringLiteral("-wal")));
    QVERIFY(!QFileInfo::exists(database + QStringLiteral("-shm")));
    QVERIFY(QFileInfo::exists(keep));
  }

  void resolverRejectsInjectedAndSymlinkedEntries() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto outside = temporary.filePath(QStringLiteral("outside.txt"));
    QVERIFY(writeFile(root + QStringLiteral("/inside.txt")));
    QVERIFY(writeFile(outside));
    QVERIFY(QFile::link(outside, root + QStringLiteral("/escape.txt")));

    const auto config = filesystemConfig(root);
    const auto identity = FilesystemNameIndex::identifyRoot(nativePath(root));
    QCOMPARE(identity.status, FilesystemRootIdentityStatus::Ready);

    auto entry = FilesystemIndexEntry{
        .rootIdentity = identity.rootIdentity,
        .relativeParent = {},
        .basename = QStringLiteral("../outside.txt"),
        .kind = FilesystemEntryKind::File,
    };
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::InvalidEntry);

    entry.basename = QStringLiteral("inside.txt");
    entry.relativeParent = QStringLiteral("..");
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::InvalidEntry);

    entry.relativeParent.clear();
    entry.basename = QStringLiteral("escape.txt");
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::EntryUnavailable);

    entry.basename = QStringLiteral("inside.txt");
    entry.rootIdentity = QStringLiteral("opaque-attacker-root");
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::RootUnavailable);
  }

  void resolverEnforcesTargetPrivacyAfterSymlinkRetargeting() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    QVERIFY(writeFile(root + QStringLiteral("/public.txt")));
    QVERIFY(writeFile(root + QStringLiteral("/.hidden/private.txt")));
    QVERIFY(writeFile(root + QStringLiteral("/excluded/private.txt")));
    const auto alias = root + QStringLiteral("/alias.txt");
    std::filesystem::create_symlink("public.txt", nativePath(alias));
    auto config = filesystemConfig(root);
    config.followSymlinks = true;
    config.roots.front().excludedRelativePathPrefixes = {
        QStringLiteral("excluded")};
    const auto identity = FilesystemNameIndex::identifyRoot(nativePath(root));
    const auto entry = FilesystemIndexEntry{
        .rootIdentity = identity.rootIdentity,
        .relativeParent = {},
        .basename = QStringLiteral("alias.txt"),
        .kind = FilesystemEntryKind::File,
    };
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::Ready);
    QVERIFY(QFile::remove(alias));
    std::filesystem::create_symlink(".hidden/private.txt", nativePath(alias));
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::PolicyRejected);
    config.includeHidden = true;
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::Ready);
    QVERIFY(QFile::remove(alias));
    std::filesystem::create_symlink("excluded/private.txt", nativePath(alias));
    QCOMPARE(resolveFilesystemResult(config, entry).status,
             FilesystemResultResolveStatus::PolicyRejected);
  }

  void webSearchHasNoSideEffectBeforeStrictActivation() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    RecordingUriOpener opener;
    service.setUriOpener(&opener);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3")))));
    service.clearSearchConfiguration();

    bool enabled = true;
    QString engine = QStringLiteral("unexpected");
    qulonglong revision = 99;
    QCOMPARE(service.GetWebSearchState(enabled, engine, revision),
             QStringLiteral("unavailable"));
    QVERIFY(!enabled);
    QVERIFY(engine.isEmpty());
    QCOMPARE(revision, 0ULL);
    QCOMPARE(opener.calls().size(), 0);

    SearchExperienceConfig experience;
    experience.webResultsEnabled = false;
    experience.webEngine = QStringLiteral("google");
    QVERIFY(service.applySearchConfiguration(experience,
                                             SearchFilesystemConfig{}, 1));
    QCOMPARE(service.ActivateWebSearch(QStringLiteral("google"),
                                       QStringLiteral("privacy")),
             QStringLiteral("disabled"));
    QCOMPARE(opener.calls().size(), 0);

    experience.webResultsEnabled = true;
    experience.webEngine = QStringLiteral("duckduckgo");
    QVERIFY(service.applySearchConfiguration(experience,
                                             SearchFilesystemConfig{}, 2));
    QCOMPARE(service.GetWebSearchState(enabled, engine, revision),
             QStringLiteral("configured"));
    QVERIFY(enabled);
    QCOMPARE(engine, QStringLiteral("duckduckgo"));
    QCOMPARE(revision, 2ULL);
    QCOMPARE(opener.calls().size(), 0);

    QCOMPARE(service.ActivateWebSearch(QStringLiteral("google"),
                                       QStringLiteral("privacy")),
             QStringLiteral("provider-mismatch"));
    QCOMPARE(service.ActivateWebSearch(QStringLiteral("https://evil.test"),
                                       QStringLiteral("privacy")),
             QString());
    QCOMPARE(opener.calls().size(), 0);

    QCOMPARE(service.ActivateWebSearch(QStringLiteral("duckduckgo"),
                                       QStringLiteral("c++ search & privacy")),
             QStringLiteral("accepted"));
    QCOMPARE(opener.calls().size(), 1);
    const auto opened = opener.calls().first();
    QCOMPARE(opened.action, QStringLiteral("open"));
    QCOMPARE(opened.uri.scheme(), QStringLiteral("https"));
    QCOMPARE(opened.uri.host(), QStringLiteral("duckduckgo.com"));
    QCOMPARE(opened.uri.query(QUrl::FullyDecoded),
             QStringLiteral("q=c++ search & privacy"));
  }
};

QTEST_GUILESS_MAIN(SearchdProviderRuntimeTest)

#include "searchd_provider_runtime_test.moc"
