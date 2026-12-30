#include "searchd/filesystem_index_runtime.h"
#include "searchd/filesystem_name_index.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>

using namespace HyprShelld;
using namespace HyprShelld::Searchd;

namespace {

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

void writeFile(const QString &path, const QByteArray &contents = "fixture") {
  QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write(contents), contents.size());
  file.close();
}

[[nodiscard]] SearchFilesystemConfig enabledConfig(const QString &root) {
  return SearchFilesystemConfig{
      .enabled = true,
      .roots = {{.path = root}},
  };
}

[[nodiscard]] bool queryable(const FilesystemRuntimeState &state) {
  return (state.status == QStringLiteral("ready") ||
          state.status == QStringLiteral("partial") ||
          state.status == QStringLiteral("changes-delayed")) &&
         state.generation != 0;
}

} // namespace

class SearchdFilesystemRuntimeWatchTest final : public QObject {
  Q_OBJECT

private slots:
  void privateCacheDoesNotInvalidateTheIndex() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto file = temporary.filePath(QStringLiteral("log"));
    const auto database =
        temporary.filePath(QStringLiteral("searchd/filesystem.sqlite3"));
    writeFile(file);
    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    auto config = enabledConfig(temporary.path());
    config.includeHidden = true;
    config.followSymlinks = true;
    std::filesystem::create_directory_symlink(
        "searchd",
        nativePath(temporary.filePath(QStringLiteral("cache-alias"))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_VERIFY_WITH_TIMEOUT(queryable(runtime.state()), 3000);
    const auto initial = runtime.state();
    QCOMPARE(initial.indexedFiles, 1ULL);
    QCOMPARE(initial.indexedFolders, 0ULL);
    QCOMPARE(initial.rootHealth.first().watchedDirectories, 1ULL);
    const auto context = runtime.queryContext();
    QVERIFY(context.has_value());
    const FilesystemIndexPolicy policy{
        .enabled = true,
        .roots = {{.path = nativePath(temporary.path())}},
        .includeHidden = true,
        .followSymlinks = true};
    QCOMPARE(runtime
                 .query(*context, policy, FilesystemEntryKind::File,
                        QStringLiteral("log"), 1)
                 .entries.size(),
             1);
    writeFile(temporary.filePath(QStringLiteral("searchd/internal")));
    QTest::qWait(500);
    QCOMPARE(runtime.state(), initial);
    QVERIFY(runtime.requestRebuild());
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > initial.generation,
                             3000);
    QTest::qWait(500);
    QCOMPARE(runtime.state().status, QStringLiteral("ready"));
    QCOMPARE(runtime.state().generation, initial.generation + 1);
  }

  void appendOnlyTriggersOnCloseAndBurstsWait() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto file = temporary.filePath(QStringLiteral("root/log"));
    writeFile(file);
    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(
        enabledConfig(QFileInfo(file).absolutePath()), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    const auto initial = runtime.state().generation;
    QFile log(file);
    QVERIFY(log.open(QIODevice::Append));
    QCOMPARE(log.write("entry"), 5);
    QVERIFY(log.flush());
    QTest::qWait(600);
    QCOMPARE(runtime.state().generation, initial);
    QCOMPARE(runtime.state().status, QStringLiteral("ready"));
    log.close();
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > initial, 3000);
    writeFile(file);
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("changes-delayed"), 1000);
    QTest::qWait(700);
    QCOMPARE(runtime.state().generation, initial + 1);
    QVERIFY(runtime.queryContext());
    QVERIFY(runtime.requestRescan());
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > initial + 1, 2000);
  }

  void missingRootsRecoverWithoutCrawlingAvailableOnes() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto one = temporary.filePath(QStringLiteral("one"));
    const auto two = temporary.filePath(QStringLiteral("two"));
    auto config = enabledConfig(one);
    config.roots.append(SearchFilesystemRoot{.path = two});
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime(
        FilesystemIndexRuntimeHooks{.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 60,
                                    .initialRetryMs = 100});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("needs-folders"), 1500);
    writeFile(one + QStringLiteral("/first"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("partial"),
                              2000);
    const auto partial = builds.load();
    QTest::qWait(500);
    QCOMPARE(builds.load(), partial);
    writeFile(two + QStringLiteral("/second"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2200);
    QCOMPARE(builds.load(), partial + 1);
    QCOMPARE(runtime.state().indexedFiles, 2ULL);
  }

  void retriesWaitForSpaceAndRespectDeletion() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto one = temporary.filePath(QStringLiteral("one"));
    writeFile(one + QStringLiteral("/first"));
    const auto database = temporary.filePath(QStringLiteral("index/db"));
    const auto obstacle = database + QStringLiteral("-journal");
    std::atomic_bool space = false;
    std::atomic_int builds = 0;
    std::atomic_int probes = 0;
    FilesystemIndexRuntime runtime(
        FilesystemIndexRuntimeHooks{.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 50,
                                    .initialRetryMs = 100,
                                    .hasSpace =
                                        [&](quint64 used) {
                                          if (used > 0)
                                            ++probes;
                                          return space.load();
                                        }});
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    QVERIFY(runtime.applyConfiguration(enabledConfig(one), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    QVERIFY(QDir().mkdir(obstacle));
    QVERIFY(runtime.requestRebuild());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              2000);
    QVERIFY(runtime.queryContext());
    QTRY_VERIFY_WITH_TIMEOUT(probes >= 2, 1500);
    QCOMPARE(builds.load(), 2);
    QVERIFY(QDir().rmdir(obstacle));
    space = true;
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    QCOMPARE(builds.load(), 3);
    QVERIFY(QDir().mkdir(obstacle));
    QVERIFY(runtime.requestRebuild());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              2000);
    QVERIFY(QDir().rmdir(obstacle));
    QVERIFY(runtime.requestDelete());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().errorCode,
                              QStringLiteral("index-deleted"), 2000);
    runtime.clearConfiguration();
    QVERIFY(runtime.applyConfiguration(enabledConfig(one), 2));
    QTest::qWait(450);
    QCOMPARE(runtime.state().errorCode, QStringLiteral("index-deleted"));
    QCOMPARE(builds.load(), 4);
    QVERIFY(!QFileInfo::exists(database));
  }

  void policyReversionCannotStrandAnUnwatchedGeneration() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    writeFile(root + QStringLiteral("/first"));
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime(
        FilesystemIndexRuntimeHooks{.beforeRebuild = [&](std::stop_token stop) {
          if (++builds == 2) {
            while (!stop.stop_requested())
              QTest::qSleep(5);
          }
        }});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    auto config = enabledConfig(root);
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    writeFile(root + QStringLiteral("/second"));
    QTRY_COMPARE_WITH_TIMEOUT(builds.load(), 2, 3000);
    config.includeHidden = true;
    QVERIFY(runtime.applyConfiguration(config, 2));
    config.includeHidden = false;
    QVERIFY(runtime.applyConfiguration(config, 3));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    QCOMPARE(runtime.state().indexedFiles, 2ULL);
    writeFile(root + QStringLiteral("/third"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().indexedFiles, 3ULL, 3000);
  }

  void rootLossShortensAnExistingCostBasedWait() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto one = temporary.filePath(QStringLiteral("one"));
    const auto two = temporary.filePath(QStringLiteral("two"));
    writeFile(one + QStringLiteral("/a"));
    writeFile(two + QStringLiteral("/b"));
    auto config = enabledConfig(one);
    config.roots.append(SearchFilesystemRoot{.path = two});
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime(
        FilesystemIndexRuntimeHooks{.beforeRebuild =
                                        [&](auto) {
                                          if (++builds == 1)
                                            QTest::qSleep(400);
                                        },
                                    .minimumPauseMs = 300});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    writeFile(one + QStringLiteral("/new"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("changes-delayed"), 1000);
    QTest::qWait(600);
    QCOMPARE(builds.load(), 1);
    QVERIFY(QDir().rename(two, two + QStringLiteral("-moved")));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("partial"),
                              1800);
    QCOMPARE(builds.load(), 2);
    QCOMPARE(runtime.state().indexedFiles, 2ULL);
  }

  void firstFailureBacksOffAndClearCancelsRetry() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto parent = temporary.filePath(QStringLiteral("index"));
    writeFile(root + QStringLiteral("/file"));
    writeFile(parent);
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime(
        FilesystemIndexRuntimeHooks{.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 10,
                                    .initialRetryMs = 200});
    QVERIFY(
        runtime.setDatabasePath(nativePath(parent + QStringLiteral("/db"))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_VERIFY_WITH_TIMEOUT(builds >= 2, 1500);
    QCOMPARE(runtime.state().status, QStringLiteral("failed"));
    QTest::qWait(230);
    QCOMPARE(builds.load(), 2);
    runtime.clearConfiguration();
    QVERIFY(QFile::remove(parent));
    QTest::qWait(400);
    QCOMPARE(builds.load(), 2);
    QVERIFY(!QFileInfo::exists(parent));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 2));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    auto context = runtime.queryContext();
    QVERIFY(context);
    runtime.reportQueryFailure(
        *context, {.status = FilesystemIndexQueryStatus::Failed,
                   .error = FilesystemIndexError::DatabaseFailure});
    QVERIFY(!runtime.queryContext());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    QCOMPARE(builds.load(), 4);
  }

  void cleanGenerationIsReadyAndRecursiveChangesRebuildIt() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root =
        QDir(temporary.path()).filePath(QStringLiteral("selected-root"));
    const auto database = QDir(temporary.path())
                              .filePath(QStringLiteral("private/searchd/"
                                                       "filesystem.sqlite3"));
    writeFile(QDir(root).filePath(QStringLiteral("nested/seed.txt")));

    FilesystemIndexRuntime runtime;
    QSignalSpy stateChanges(&runtime, &FilesystemIndexRuntime::stateChanged);
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 7));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);

    const auto initial = runtime.state();
    QVERIFY(queryable(initial));
    QCOMPARE(initial.configRevision, qulonglong{7});
    QCOMPARE(initial.indexedFiles, qulonglong{1});
    QCOMPARE(initial.indexedFolders, qulonglong{1});
    QCOMPARE(initial.indexedContentFiles, qulonglong{0});
    QCOMPARE(initial.indexedMetadataFiles, qulonglong{0});
    QCOMPARE(initial.rootHealth.size(), 1);
    QCOMPARE(initial.rootHealth.constFirst().configuredRootIndex, qsizetype{0});
    QCOMPARE(initial.rootHealth.constFirst().status, QStringLiteral("ready"));
    QCOMPARE(initial.rootHealth.constFirst().indexedFiles, qulonglong{1});
    QCOMPARE(initial.rootHealth.constFirst().indexedFolders, qulonglong{1});
    QCOMPARE(initial.rootHealth.constFirst().watchedDirectories, qulonglong{2});

    writeFile(QDir(root).filePath(QStringLiteral("nested/arrived.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > initial.generation,
                             10'000);
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);
    const auto updated = runtime.state();
    QCOMPARE(updated.indexedFiles, qulonglong{2});
    QCOMPARE(updated.rootHealth.constFirst().indexedFiles, qulonglong{2});
    QVERIFY(stateChanges.count() >= 4);

    const auto context = runtime.queryContext();
    QVERIFY(context.has_value());
    const auto found =
        FilesystemNameIndex::query(context->databasePath,
                                   FilesystemIndexPolicy{
                                       .enabled = true,
                                       .roots = {{.path = nativePath(root)}},
                                   },
                                   FilesystemEntryKind::File, u"arrived", 8);
    QCOMPARE(found.status, FilesystemIndexQueryStatus::Ready);
    QCOMPARE(found.entries.size(), 1);
    QCOMPARE(found.entries.constFirst().basename,
             QStringLiteral("arrived.txt"));

    const auto beforeRebuild = updated.generation;
    QVERIFY(runtime.requestRebuild());
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > beforeRebuild,
                             10'000);
    QCOMPARE(runtime.state().status, QStringLiteral("ready"));
  }

  void expectedPolicyExclusionsRemainReadyWithDiagnostics() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root =
        QDir(temporary.path()).filePath(QStringLiteral("selected-root"));
    const auto database = QDir(temporary.path())
                              .filePath(QStringLiteral("private/searchd/"
                                                       "filesystem.sqlite3"));
    writeFile(QDir(root).filePath(QStringLiteral("visible.txt")));
    writeFile(QDir(root).filePath(QStringLiteral(".hidden/secret.txt")));
    writeFile(QDir(root).filePath(QStringLiteral("excluded/private.txt")));

    auto config = enabledConfig(root);
    config.roots.front().excludedRelativePathPrefixes = {
        QStringLiteral("excluded")};

    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    QVERIFY(runtime.applyConfiguration(config, 3));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);

    const auto state = runtime.state();
    QCOMPARE(state.indexedFiles, qulonglong{1});
    QCOMPARE(state.rootHealth.size(), 1);
    QCOMPARE(state.rootHealth.constFirst().status, QStringLiteral("ready"));
    QVERIFY(state.skipped.hiddenEntries > 0);
    QVERIFY(state.skipped.excludedEntries > 0);
  }

  void disabledPolicyStopsWatchingAndKeepsIndexDormant() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root =
        QDir(temporary.path()).filePath(QStringLiteral("selected-root"));
    const auto database = QDir(temporary.path())
                              .filePath(QStringLiteral("private/searchd/"
                                                       "filesystem.sqlite3"));
    writeFile(QDir(root).filePath(QStringLiteral("seed.txt")));

    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    auto config = enabledConfig(root);
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);

    config.enabled = false;
    QVERIFY(runtime.applyConfiguration(config, 2));
    QCOMPARE(runtime.state().status, QStringLiteral("off"));
    QCOMPARE(runtime.state().generation, qulonglong{0});
    writeFile(QDir(root).filePath(QStringLiteral("after-disable.txt")));
    QTest::qWait(700);
    QCOMPARE(runtime.state().status, QStringLiteral("off"));
    QCOMPARE(runtime.state().configRevision, qulonglong{2});
    QCOMPARE(runtime.state().generation, qulonglong{0});
  }

  void disabledRootChangesDoNotRelabelRetainedHealth_data() {
    QTest::addColumn<bool>("disableFirst");
    QTest::addColumn<bool>("reorderWhileUpdating");
    QTest::newRow("disable-and-reorder") << false << false;
    QTest::newRow("reorder-already-disabled") << true << false;
    QTest::newRow("disable-pending-reorder") << false << true;
  }

  void disabledRootChangesDoNotRelabelRetainedHealth() {
    QFETCH(bool, disableFirst);
    QFETCH(bool, reorderWhileUpdating);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto firstRoot = temporary.filePath(QStringLiteral("first-root"));
    const auto secondRoot = temporary.filePath(QStringLiteral("second-root"));
    const auto database = temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3"));
    writeFile(QDir(firstRoot).filePath(QStringLiteral("first.txt")));
    writeFile(QDir(secondRoot).filePath(QStringLiteral("second.txt")));
    writeFile(QDir(secondRoot).filePath(QStringLiteral("third.txt")));

    auto config = enabledConfig(firstRoot);
    config.roots.append({.path = secondRoot});
    std::mutex gateMutex;
    std::condition_variable_any gate;
    bool blockRebuild = false;
    FilesystemIndexRuntime runtime(FilesystemIndexRuntimeHooks{
        .beforeRebuild = [&](const std::stop_token cancellation) {
          std::unique_lock lock(gateMutex);
          gate.wait(lock, cancellation, [&] { return !blockRebuild; });
        },
    });
    QVERIFY(runtime.setDatabasePath(nativePath(database)));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);
    const auto indexed = runtime.state();
    QCOMPARE(indexed.rootHealth.size(), 2);
    QCOMPARE(indexed.rootHealth.at(0).indexedFiles, qulonglong{1});
    QCOMPARE(indexed.rootHealth.at(1).indexedFiles, qulonglong{2});
    QVERIFY(indexed.indexSizeBytes > 0);

    if (disableFirst) {
      config.enabled = false;
      QVERIFY(runtime.applyConfiguration(config, 2));
      QCOMPARE(runtime.state().rootHealth.size(), 2);
      QCOMPARE(runtime.state().rootHealth.at(0).indexedFiles, qulonglong{1});
      QCOMPARE(runtime.state().rootHealth.at(1).indexedFiles, qulonglong{2});
      QCOMPARE(runtime.state().rootHealth.at(0).watchedDirectories,
               qulonglong{0});
    }

    config.roots.swapItemsAt(0, 1);
    if (reorderWhileUpdating) {
      {
        const std::scoped_lock lock(gateMutex);
        blockRebuild = true;
      }
      QVERIFY(runtime.applyConfiguration(config, 2));
      QCOMPARE(runtime.state().status, QStringLiteral("updating"));
      QCOMPARE(runtime.state().configRevision, qulonglong{1});
      QCOMPARE(runtime.state().rootHealth.at(0).indexedFiles, qulonglong{1});
    }
    config.enabled = false;
    QVERIFY(runtime.applyConfiguration(config, 3));
    const auto off = runtime.state();
    QCOMPARE(off.status, QStringLiteral("off"));
    QCOMPARE(off.configRevision, qulonglong{3});
    QCOMPARE(off.generation, qulonglong{0});
    QVERIFY(off.rootHealth.isEmpty());
    QCOMPARE(off.indexedFiles, indexed.indexedFiles);
    QCOMPARE(off.indexedFolders, indexed.indexedFolders);
    QCOMPARE(off.indexSizeBytes, indexed.indexSizeBytes);
    QCOMPARE(off.lastSuccessMilliseconds, indexed.lastSuccessMilliseconds);
    QVERIFY(QFileInfo::exists(database));
    QVERIFY(!runtime.queryContext().has_value());
  }
};

QTEST_GUILESS_MAIN(SearchdFilesystemRuntimeWatchTest)

#include "searchd_filesystem_runtime_watch_test.moc"
