#include "searchd/filesystem_index_runtime.h"
#include "searchd/filesystem_name_index.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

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
