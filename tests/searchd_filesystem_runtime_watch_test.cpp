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
#include <csignal>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <mutex>
#include <set>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

// Apply a synthetic per-user limit across both generations' descriptors.
static std::atomic_int watchLimit{-1};

extern "C" int inotify_add_watch(int fd, const char *path,
                                 uint32_t mask) noexcept {
  if (watchLimit >= 0) {
    thread_local std::set<int> descriptors;
    descriptors.insert(fd);
    int used = 0;
    for (const int candidate : descriptors) {
      QFile info(QStringLiteral("/proc/self/fdinfo/") +
                 QString::number(candidate));
      if (info.open(QIODevice::ReadOnly))
        used += info.readAll().count("inotify wd:");
    }
    if (used >= watchLimit) {
      errno = ENOSPC;
      return -1;
    }
  }
  return static_cast<int>(::syscall(SYS_inotify_add_watch, fd, path, mask));
}

static std::atomic_int availableMiB{-1};
static std::atomic_bool denyCleanup{false};

extern "C" int fstatvfs(int fd, struct statvfs *space) noexcept {
  static const auto real =
      reinterpret_cast<decltype(&::fstatvfs)>(::dlsym(RTLD_NEXT, "fstatvfs"));
  const auto result = real(fd, space);
  if (result == 0 && availableMiB >= 0) {
    space->f_frsize = 4096;
    space->f_bavail = static_cast<unsigned>(availableMiB.load()) * 256;
  }
  return result;
}

extern "C" int unlinkat(int directory, const char *name, int flags) noexcept {
  if (denyCleanup && std::string_view(name) == "db.new.123") {
    errno = EACCES;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_unlinkat, directory, name, flags));
}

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
  void unreadableSubtreeDoesNotRebuildWithMissingRoot() {
    QTemporaryDir temporary;
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto denied = root + QStringLiteral("/closed");
    writeFile(denied + QStringLiteral("/hidden"));
    if (::geteuid() == 0)
      QSKIP("Needs ordinary permissions");
    QVERIFY(
        QFile::setPermissions(denied, QFile::ReadOwner | QFile::WriteOwner));
    const auto restore = qScopeGuard([&] {
      QFile::setPermissions(denied, QFile::ReadOwner | QFile::WriteOwner |
                                        QFile::ExeOwner);
    });
    auto config = enabledConfig(root);
    config.roots.append(SearchFilesystemRoot{
        .path = temporary.filePath(QStringLiteral("absent"))});
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime({.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 30,
                                    .initialRetryMs = 80});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("partial"),
                              2000);
    QTest::qWait(400);
    QCOMPARE(builds.load(), 1);
    QVERIFY(QFile::setPermissions(denied, QFile::ReadOwner | QFile::WriteOwner |
                                              QFile::ExeOwner));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().indexedFiles, 1ULL, 2000);
  }

  void scarceWatchesRecover_data() {
    QTest::addColumn<int>("capacity");
    QTest::addColumn<bool>("oversized");
    QTest::newRow("fits") << 5 << false;
    QTest::newRow("limited") << 2 << false;
    QTest::newRow("fits-with-skips") << 5 << true;
    QTest::newRow("limited-with-skips") << 2 << true;
  }

  void scarceWatchesRecover() {
    QFETCH(int, capacity);
    QFETCH(bool, oversized);
    watchLimit = capacity;
    const auto reset = qScopeGuard([] { watchLimit = -1; });
    QTemporaryDir temporary;
    const auto root = temporary.filePath(QStringLiteral("root"));
    for (int i = 0; i < 5; ++i)
      writeFile(root + QStringLiteral("/a/") + QString::number(i));
    writeFile(root + QStringLiteral("/b/b"));
    writeFile(root + QStringLiteral("/c/c"));
    FilesystemIndexRuntime runtime(
        {.beforeRebuild = {},
         .minimumPauseMs = 15,
         .initialRetryMs = 200,
         .indexLimits = {.directoryChildren = oversized ? 4U : 8U}});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    const bool fits = capacity > 4;
    const auto expected = fits ? 4ULL : 2ULL;
    QTRY_VERIFY_WITH_TIMEOUT(queryable(runtime.state()), 2000);
    QCOMPARE(runtime.state().rootHealth.first().watchedDirectories, expected);
    if (fits)
      QVERIFY(runtime.requestRescan());
    QTRY_VERIFY_WITH_TIMEOUT(
        runtime.state().generation >= 2 && queryable(runtime.state()), 2000);
    if (fits) {
      QTRY_COMPARE_WITH_TIMEOUT(
          runtime.state().rootHealth.first().watchedDirectories, 4ULL, 2000);
      const auto count = runtime.state().generation;
      QTest::qWait(450);
      QCOMPARE(runtime.state().generation, count);
    } else {
      QCOMPARE(runtime.state().rootHealth.first().watchedDirectories, expected);
      QTest::qWait(270);
      QCOMPARE(runtime.state().generation, 2ULL);
    }
    const auto files = runtime.state().indexedFiles;
    writeFile(root + QStringLiteral("/c/later"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().indexedFiles, files + 1, 2000);
    QTRY_COMPARE_WITH_TIMEOUT(
        runtime.state().rootHealth.first().watchedDirectories, expected, 2000);
    if (oversized)
      QCOMPARE(runtime.state().status, QStringLiteral("partial"));
  }

  void fullDatabaseRetainsPeakAndWaitsForExtraSpace() {
    QTemporaryDir temporary;
    const auto root = temporary.filePath(QStringLiteral("root"));
    for (int i = 0; i < 1200; ++i)
      writeFile(root + QStringLiteral("/") + QString::number(i));
    struct rlimit saved{};
    QVERIFY(::getrlimit(RLIMIT_FSIZE, &saved) == 0);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    const auto restore = qScopeGuard([&] {
      ::setrlimit(RLIMIT_FSIZE, &saved);
      std::signal(SIGXFSZ, handler);
    });
    constexpr rlim_t cap = 128 * 1024;
    const rlimit limit{cap, saved.rlim_max};
    QVERIFY(::setrlimit(RLIMIT_FSIZE, &limit) == 0);
    std::atomic<quint64> threshold = 0;
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime({.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 15,
                                    .initialRetryMs = 80,
                                    .hasSpace =
                                        [&](quint64 required) {
                                          threshold = required;
                                          return false;
                                        }});
    QVERIFY(runtime.setDatabasePath(
        nativePath(temporary.filePath(QStringLiteral("index/db")))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              3000);
    QVERIFY(::setrlimit(RLIMIT_FSIZE, &saved) == 0);
    QTRY_COMPARE_WITH_TIMEOUT(threshold.load(), cap + 16ULL * 1024 * 1024,
                              1400);
    QCOMPARE(builds.load(), 1);
    QVERIFY(runtime.requestRescan());
    QTRY_VERIFY_WITH_TIMEOUT(queryable(runtime.state()), 3000);
  }

  void changedRootsReleaseStorageHold() {
    QTemporaryDir temporary;
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto db = temporary.filePath(QStringLiteral("index/db"));
    const auto blocker = db + QStringLiteral("-journal");
    writeFile(root + QStringLiteral("/file"));
    std::atomic_int builds = 0;
    std::atomic_bool held = false;
    FilesystemIndexRuntime runtime({.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 15,
                                    .initialRetryMs = 180,
                                    .hasSpace =
                                        [&](quint64 required) {
                                          held = required > 0;
                                          return false;
                                        }});
    QVERIFY(runtime.setDatabasePath(nativePath(db)));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_VERIFY_WITH_TIMEOUT(queryable(runtime.state()), 2000);
    QVERIFY(QDir().mkdir(blocker));
    QVERIFY(runtime.requestRescan());
    QTRY_VERIFY_WITH_TIMEOUT(held.load(), 2000);
    QVERIFY(QDir().rmdir(blocker));
    auto context = runtime.queryContext();
    QVERIFY(context);
    runtime.reportQueryFailure(
        *context, {.status = FilesystemIndexQueryStatus::PolicyMismatch});
    QCOMPARE(builds.load(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().generation, 2ULL, 1800);
    QCOMPARE(builds.load(), 3);
  }

  void searchesDoNotQueueAnotherRecoveryBuild() {
    QTemporaryDir tmp;
    const auto a = tmp.filePath(QStringLiteral("a"));
    const auto parent = tmp.filePath(QStringLiteral("parent"));
    const auto hidden = tmp.filePath(QStringLiteral("hidden"));
    const auto b = parent + QStringLiteral("/b");
    writeFile(a + QStringLiteral("/findme"));
    writeFile(b + QStringLiteral("/findme"));
    auto config = enabledConfig(a);
    config.roots.append({.path = b});
    const FilesystemIndexPolicy policy{
        .enabled = true,
        .roots = {{.path = nativePath(a)}, {.path = nativePath(b)}}};
    std::atomic_int builds = 0;
    std::atomic_bool hold = false;
    FilesystemIndexRuntime runtime({.beforeRebuild =
                                        [&](std::stop_token stop) {
                                          ++builds;
                                          while (hold && !stop.stop_requested())
                                            QThread::msleep(1);
                                        },
                                    .minimumPauseMs = 20,
                                    .initialRetryMs = 3000});
    QVERIFY(runtime.setDatabasePath(
        nativePath(tmp.filePath(QStringLiteral("cache/db")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    for (int attempt = 2; attempt <= 3; ++attempt) {
      hold = true;
      QVERIFY(attempt == 2 ? QDir().rename(parent, hidden)
                           : QDir().rename(hidden, parent));
      const auto context = runtime.queryContext();
      QVERIFY(context);
      const auto issue =
          runtime.query(*context, policy, FilesystemEntryKind::File,
                        QStringLiteral("findme"), 8);
      QCOMPARE(issue.status, FilesystemIndexQueryStatus::PolicyMismatch);
      runtime.reportQueryFailure(*context, issue);
      QTRY_COMPARE_WITH_TIMEOUT(builds.load(), attempt, 2000);
      runtime.reportQueryFailure(*context, issue);
      runtime.reportQueryFailure(
          *context, {.status = FilesystemIndexQueryStatus::NoAcceptedRoots});
      hold = false;
      QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                                attempt == 2 ? QStringLiteral("partial")
                                             : QStringLiteral("ready"),
                                2000);
      QTest::qWait(550);
      QCOMPARE(builds.load(), attempt);
      const auto fresh = runtime.queryContext();
      QVERIFY(fresh);
      QCOMPARE(runtime
                   .query(*fresh, policy, FilesystemEntryKind::File,
                          QStringLiteral("findme"), 8)
                   .entries.size(),
               attempt - 1);
    }
  }

  void cacheLossWithdrawsUntilSafeRecovery_data() {
    QTest::addColumn<bool>("linked");
    QTest::newRow("missing") << false;
    QTest::newRow("symlink") << true;
  }

  void cacheLossWithdrawsUntilSafeRecovery() {
    QFETCH(bool, linked);
    QTemporaryDir tmp;
    const auto root = tmp.filePath(QStringLiteral("root"));
    const auto cache = tmp.filePath(QStringLiteral("cache"));
    const auto other = tmp.filePath(QStringLiteral("other"));
    writeFile(root + QStringLiteral("/findme"));
    const FilesystemIndexPolicy policy{.enabled = true,
                                       .roots = {{.path = nativePath(root)}}};
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime({.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 25,
                                    .initialRetryMs = 200,
                                    .hasSpace = [](quint64) { return false; }});
    QVERIFY(runtime.setDatabasePath(nativePath(cache + QStringLiteral("/db"))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    const auto current = runtime.queryContext();
    QVERIFY(current);
    QVERIFY(QDir(cache).removeRecursively());
    if (linked) {
      QVERIFY(QDir().mkdir(other));
      std::filesystem::create_directory_symlink(nativePath(other),
                                                nativePath(cache));
    }
    const auto issue =
        runtime.query(*current, policy, FilesystemEntryKind::File,
                      QStringLiteral("findme"), 8);
    QCOMPARE(issue.error, FilesystemIndexError::DatabaseLocationRejected);
    runtime.reportQueryFailure(*current, issue);
    QCOMPARE(runtime.state().errorCode,
             QStringLiteral("database-location-rejected"));
    QCOMPARE(runtime.state().status, QStringLiteral("failed"));
    QVERIFY(!runtime.queryContext());
    if (linked) {
      QTRY_COMPARE_WITH_TIMEOUT(builds.load(), 2, 2000);
      QTest::qWait(240);
      QCOMPARE(builds.load(), 2);
      QVERIFY(QDir(other).isEmpty());
      QVERIFY(QFile::remove(cache));
    }
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2200);
    const auto context = runtime.queryContext();
    QVERIFY(context);
    QCOMPARE(runtime
                 .query(*context, policy, FilesystemEntryKind::File,
                        QStringLiteral("findme"), 8)
                 .entries.size(),
             1);
    QCOMPARE(builds.load(), linked ? 3 : 2);
  }

  void transientDescriptorShortageKeepsCache() {
    QTemporaryDir tmp;
    const auto root = tmp.filePath(QStringLiteral("root"));
    writeFile(root + QStringLiteral("/findme"));
    const FilesystemIndexPolicy policy{.enabled = true,
                                       .roots = {{.path = nativePath(root)}}};
    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(
        nativePath(tmp.filePath(QStringLiteral("cache/db")))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    const auto context = runtime.queryContext();
    QVERIFY(context);
    // Leave one descriptor free for the root, none for the cache.
    rlimit saved{};
    QVERIFY(::getrlimit(RLIMIT_NOFILE, &saved) == 0);
    const int spare = ::dup(STDERR_FILENO);
    QVERIFY(spare >= 0);
    ::close(spare);
    const rlimit cap{static_cast<rlim_t>(spare + 1), saved.rlim_max};
    QVERIFY(::setrlimit(RLIMIT_NOFILE, &cap) == 0);
    const auto issue =
        runtime.query(*context, policy, FilesystemEntryKind::File,
                      QStringLiteral("findme"), 8);
    QVERIFY(::setrlimit(RLIMIT_NOFILE, &saved) == 0);
    QCOMPARE(issue.error, FilesystemIndexError::ResourceLimitReached);
    runtime.reportQueryFailure(*context, issue);
    QVERIFY(runtime.queryContext());
    QCOMPARE(runtime
                 .query(*context, policy, FilesystemEntryKind::File,
                        QStringLiteral("findme"), 8)
                 .entries.size(),
             1);
  }

  void revertedScopeKeepsOnlyTheStillServedIndex() {
    QTemporaryDir tmp;
    const auto root = tmp.filePath(QStringLiteral("root"));
    writeFile(root + QStringLiteral("/findme"));
    const auto db = tmp.filePath(QStringLiteral("cache/db"));
    const auto blocker = db + QStringLiteral("-journal");
    auto config = enabledConfig(root);
    config.includeHidden = true;
    auto broader = config;
    broader.roots.append({.path = tmp.filePath(QStringLiteral("extra"))});
    writeFile(broader.roots.last().path + QStringLiteral("/more"));
    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(nativePath(db)));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              2000);
    QVERIFY(QDir().mkdir(blocker));
    for (quint64 revision = 2; revision <= 6; revision += 2) {
      QVERIFY(runtime.applyConfiguration(broader, revision));
      if (revision == 4)
        QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                                  QStringLiteral("failed"), 2000);
      QVERIFY(runtime.applyConfiguration(config, revision + 1));
      QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                                QStringLiteral("failed"), 2000);
      auto context = runtime.queryContext();
      QVERIFY(context);
      QCOMPARE(context->generation, 1ULL);
      QCOMPARE(context->configRevision, revision + 1);
      QCOMPARE(runtime.state().configRevision, revision + 1);
    }
    auto restricted = config;
    restricted.includeHidden = false;
    QVERIFY(runtime.applyConfiguration(restricted, 8));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              2000);
    QVERIFY(!runtime.queryContext());
    QVERIFY(runtime.applyConfiguration(config, 9));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              2000);
    QVERIFY(!runtime.queryContext());
    QVERIFY(QDir().rmdir(blocker));
    QVERIFY(runtime.requestRescan());
    QTRY_VERIFY_WITH_TIMEOUT(queryable(runtime.state()), 2000);
    QCOMPARE(runtime.state().configRevision, 9ULL);
  }

  void largerTreeDoesNotWatchItsOwnBuild() {
    QTemporaryDir tmp;
    for (int i = 0; i < 4000; ++i)
      writeFile(tmp.filePath(QStringLiteral("files/%1").arg(i)));
    FilesystemIndexRuntime runtime;
    QVERIFY(runtime.setDatabasePath(
        nativePath(tmp.filePath(QStringLiteral("index/db")))));
    auto config = enabledConfig(tmp.path());
    config.includeHidden = true;
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              15000);
    const auto generation = runtime.state().generation;
    QVERIFY(runtime.requestRebuild());
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > generation &&
                                 runtime.state().status ==
                                     QStringLiteral("ready"),
                             15000);
    QTest::qWait(400);
    QCOMPARE(runtime.state().status, QStringLiteral("ready"));
    QCOMPARE(runtime.state().generation, generation + 1);
  }

  void deleteCancelsQueuedChangesAndReportsFailedCleanup() {
    QTemporaryDir tmp;
    const auto db = tmp.filePath(QStringLiteral("cache/db"));
    const auto root = tmp.filePath(QStringLiteral("root"));
    const auto leftover = db + QStringLiteral(".new.123");
    writeFile(root + QStringLiteral("/first"));
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime(
        {.beforeRebuild = [&](auto) { ++builds; }, .minimumPauseMs = 50});
    QVERIFY(runtime.setDatabasePath(nativePath(db)));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    writeFile(root + QStringLiteral("/changed"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("changes-delayed"), 1000);
    QVERIFY(runtime.requestDelete());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().errorCode,
                              QStringLiteral("index-deleted"), 2000);
    QTest::qWait(800);
    QCOMPARE(builds.load(), 1);
    QVERIFY(!QFileInfo::exists(db));
    writeFile(leftover);
    const auto reset = qScopeGuard([] { denyCleanup = false; });
    denyCleanup = true;
    QVERIFY(runtime.requestDelete());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().errorCode,
                              QStringLiteral("storage-failure"), 2000);
    QVERIFY(QFileInfo::exists(leftover));
    denyCleanup = false;
    QVERIFY(runtime.requestDelete());
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().errorCode,
                              QStringLiteral("index-deleted"), 2000);
    QVERIFY(!QFileInfo::exists(leftover));
  }

  void replacementSearchAdvancesPendingRefresh() {
    QTemporaryDir tmp;
    const auto parent = tmp.filePath(QStringLiteral("mount"));
    const auto root = parent + QStringLiteral("/root");
    writeFile(root + QStringLiteral("/before"));
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime({.beforeRebuild =
                                        [&](auto) {
                                          if (++builds == 1)
                                            QThread::msleep(400);
                                        },
                                    .minimumPauseMs = 50});
    QVERIFY(runtime.setDatabasePath(
        nativePath(tmp.filePath(QStringLiteral("cache/db")))));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    writeFile(root + QStringLiteral("/ordinary"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("changes-delayed"), 1000);
    QVERIFY(QDir().rename(parent, tmp.filePath(QStringLiteral("old"))));
    writeFile(root + QStringLiteral("/after"));
    writeFile(root + QStringLiteral("/new"));
    const auto context = runtime.queryContext();
    QVERIFY(context);
    const FilesystemIndexPolicy policy{.enabled = true,
                                       .roots = {{.path = nativePath(root)}}};
    const auto issue =
        runtime.query(*context, policy, FilesystemEntryKind::File,
                      QStringLiteral("before"), 4);
    QCOMPARE(issue.status, FilesystemIndexQueryStatus::PolicyMismatch);
    runtime.reportQueryFailure(*context, issue);
    QElapsedTimer elapsed;
    elapsed.start();
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().indexedFiles, 2ULL, 1800);
    QVERIFY(elapsed.elapsed() < 2500);
    QCOMPARE(builds.load(), 2);
  }

  void realSpaceProbeAndFailureCooldown() {
    QTemporaryDir tmp;
    const auto db = tmp.filePath(QStringLiteral("cache/db"));
    const auto root = tmp.filePath(QStringLiteral("root"));
    const auto blocker = db + QStringLiteral("-journal");
    writeFile(root + QStringLiteral("/first"));
    std::atomic_int builds = 0;
    const auto reset = qScopeGuard([] { availableMiB = -1; });
    availableMiB = 1;
    FilesystemIndexRuntime runtime({.beforeRebuild =
                                        [&](auto) {
                                          if (++builds == 1)
                                            QThread::msleep(200);
                                        },
                                    .minimumPauseMs = 15,
                                    .initialRetryMs = 100});
    QVERIFY(runtime.setDatabasePath(nativePath(db)));
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    QVERIFY(QDir().mkdir(blocker));
    writeFile(root + QStringLiteral("/next"));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status,
                              QStringLiteral("changes-delayed"), 1000);
    QTest::qWait(1200);
    QCOMPARE(builds.load(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("failed"),
                              3500);
    QVERIFY(QDir().rmdir(blocker));
    QTest::qWait(520);
    QCOMPARE(builds.load(), 2);
    availableMiB = 64;
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              3000);
    QCOMPARE(builds.load(), 3);
  }

  void realDirectoryLimitSkipsOnlyTheOversizedSubtree() {
    QTemporaryDir tmp;
    const auto root = tmp.filePath(QStringLiteral("root"));
    writeFile(root + QStringLiteral("/sibling"));
    const auto folder = root + QStringLiteral("/large");
    QVERIFY(QDir().mkdir(folder));
    const int directory = ::open(QFile::encodeName(folder).constData(),
                                 O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    QVERIFY(directory >= 0);
    const auto closeDirectory = qScopeGuard([&] { ::close(directory); });
    for (int i = 0; i < 250001; ++i) {
      const int fd = ::openat(directory, QByteArray::number(i).constData(),
                              O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
      QVERIFY(fd >= 0);
      ::close(fd);
    }
    std::atomic_int builds = 0;
    FilesystemIndexRuntime runtime({.beforeRebuild = [&](auto) { ++builds; },
                                    .minimumPauseMs = 20,
                                    .initialRetryMs = 80});
    QVERIFY(runtime.setDatabasePath(
        nativePath(tmp.filePath(QStringLiteral("cache/db")))));
    QElapsedTimer elapsed;
    elapsed.start();
    QVERIFY(runtime.applyConfiguration(enabledConfig(root), 1));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("partial"),
                              10000);
    QCOMPARE(runtime.state().indexedFiles, 1ULL);
    QCOMPARE(runtime.state().rootHealth.first().watchedDirectories, 2ULL);
    QTest::qWait(10 * elapsed.elapsed() + 250);
    QCOMPARE(builds.load(), 1);
  }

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

  void deleteRefusesAnotherOwnersActiveBuild() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    writeFile(root + QStringLiteral("/file"));
    const auto directory = temporary.filePath(QStringLiteral("cache"));
    QVERIFY(QDir().mkdir(directory));
    const auto db =
        nativePath(directory + QStringLiteral("/filesystem.sqlite3"));
    const FilesystemIndexPolicy policy{.enabled = true,
                                       .roots = {{.path = nativePath(root)}}};
    FilesystemIndexRuntime cleaner;
    QVERIFY(cleaner.setDatabasePath(db));
    bool attempted = false;
    // A distinct bus owner might share XDG_CACHE_HOME. Stop the writer
    // between final integrity verification and the promotion rename.
    const auto report = FilesystemNameIndex::rebuild(db, policy, {}, [&] {
      attempted = cleaner.requestDelete();
      return attempted &&
             QTest::qWaitFor(
                 [&] {
                   return cleaner.state().status != QStringLiteral("deleting");
                 },
                 3000);
    });
    QVERIFY(attempted);
    QCOMPARE(cleaner.state().errorCode, QStringLiteral("storage-failure"));
    QVERIFY(report.promoted);
    QVERIFY(cleaner.requestDelete());
    QTRY_COMPARE_WITH_TIMEOUT(cleaner.state().status, QStringLiteral("off"),
                              3000);
    QVERIFY(!std::filesystem::exists(db));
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
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation > beforeRebuild &&
                                 runtime.state().status ==
                                     QStringLiteral("ready"),
                             10'000);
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

  void oversizedDirectoryRecovers_data() {
    QTest::addColumn<bool>("selected");
    QTest::newRow("nested") << false;
    QTest::newRow("selected") << true;
  }

  void oversizedDirectoryRecovers() {
    QFETCH(bool, selected);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto parent = temporary.filePath(QStringLiteral("parent"));
    const auto large = parent + QStringLiteral("/large");
    const auto small = temporary.filePath(QStringLiteral("small"));
    const auto removed = large + QStringLiteral("/third.txt");
    writeFile(large + QStringLiteral("/first.txt"));
    writeFile(large + QStringLiteral("/second.txt"));
    writeFile(removed);
    writeFile(parent + QStringLiteral("/sibling.txt"));
    writeFile(small + QStringLiteral("/outside.txt"));

    auto config = enabledConfig(selected ? large : parent);
    config.roots.append({.path = small});
    const FilesystemIndexPolicy policy{
        .enabled = true,
        .roots = {{.path = nativePath(selected ? large : parent)},
                  {.path = nativePath(small)}},
    };
    FilesystemIndexRuntime runtime(FilesystemIndexRuntimeHooks{
        .indexLimits = {.directoryChildren = 2},
    });
    QVERIFY(runtime.setDatabasePath(nativePath(
        temporary.filePath(QStringLiteral("index/filesystem.sqlite3")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation ||
                                 runtime.state().status ==
                                     QStringLiteral("failed"),
                             10'000);
    const auto state = runtime.state();
    QCOMPARE(state.status, QStringLiteral("partial"));
    QCOMPARE(state.skipped.entryLimit, quint64{1});
    QCOMPARE(state.rootHealth.size(), 2);
    const auto &cut = state.rootHealth.first();
    QVERIFY(cut.status == QStringLiteral("partial") ||
            cut.status == QStringLiteral("resource-limit"));
    QCOMPARE(cut.watchedDirectories, selected ? 1u : 2u);
    QCOMPARE(state.rootHealth.last().status, QStringLiteral("ready"));
    auto context = runtime.queryContext();
    QVERIFY(context.has_value());
    const auto files =
        runtime.query(*context, policy, FilesystemEntryKind::File, {}, 8);
    QCOMPARE(files.status, FilesystemIndexQueryStatus::Ready);
    QCOMPARE(files.entries.size(), selected ? 1 : 2);
    QCOMPARE(files.entries.at(0).basename, QStringLiteral("outside.txt"));
    if (!selected) {
      QCOMPARE(files.entries.at(1).basename, QStringLiteral("sibling.txt"));
      const auto folders =
          runtime.query(*context, policy, FilesystemEntryKind::Folder, {}, 8);
      QCOMPARE(folders.entries.size(), 1);
      QCOMPARE(folders.entries.first().basename, QStringLiteral("large"));
    }

    QVERIFY(QFile::remove(removed));
    QTRY_COMPARE_WITH_TIMEOUT(runtime.state().status, QStringLiteral("ready"),
                              10'000);
    QVERIFY(runtime.state().generation > state.generation);
    QCOMPARE(runtime.state().skipped.entryLimit, quint64{0});
    context = runtime.queryContext();
    QVERIFY(context.has_value());
    QCOMPARE(runtime.query(*context, policy, FilesystemEntryKind::File, {}, 8)
                 .entries.size(),
             files.entries.size() + 2);
  }

  void totalLimitMarksAllUnfinishedRoots_data() {
    QTest::addColumn<quint64>("limit");
    QTest::newRow("between-roots") << quint64{2};
    QTest::newRow("within-root") << quint64{3};
  }

  void totalLimitMarksAllUnfinishedRoots() {
    QFETCH(quint64, limit);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    SearchFilesystemConfig config{.enabled = true};
    FilesystemIndexPolicy policy{.enabled = true};
    for (int i = 0; i < 3; ++i) {
      const auto path = temporary.filePath(QStringLiteral("root-%1").arg(i));
      writeFile(path + QStringLiteral("/first.txt"));
      writeFile(path + QStringLiteral("/second.txt"));
      // Count entry visits before and between the two indexed files.
      writeFile(path + QStringLiteral("/.hidden"));
      QVERIFY(QFile::link(path + QStringLiteral("/first.txt"),
                          path + QStringLiteral("/link")));
      config.roots.append({.path = path});
      policy.roots.push_back({.path = nativePath(path)});
    }
    FilesystemIndexRuntime runtime(FilesystemIndexRuntimeHooks{
        .indexLimits = {.entries = limit},
    });
    QVERIFY(runtime.setDatabasePath(nativePath(
        temporary.filePath(QStringLiteral("index/filesystem.sqlite3")))));
    QVERIFY(runtime.applyConfiguration(config, 1));
    QTRY_VERIFY_WITH_TIMEOUT(runtime.state().generation ||
                                 runtime.state().status ==
                                     QStringLiteral("failed"),
                             10'000);
    const auto state = runtime.state();
    QCOMPARE(state.status, QStringLiteral("partial"));
    QVERIFY(state.skipped.entryLimit > 0);
    QCOMPARE(state.indexedFiles, limit);
    QCOMPARE(state.skipped.hiddenEntries, limit == 2 ? 1u : 2u);
    QCOMPARE(state.skipped.symbolicLinks, 1u);
    QCOMPARE(state.rootHealth.size(), 3);
    int complete = 0;
    for (const auto &root : state.rootHealth) {
      if (root.indexedFiles == 2) {
        ++complete;
        QCOMPARE(root.status, QStringLiteral("ready"));
      } else {
        QCOMPARE(root.status, QStringLiteral("resource-limit"));
      }
    }
    QCOMPARE(complete, 1);
    const auto context = runtime.queryContext();
    QVERIFY(context.has_value());
    const auto files =
        runtime.query(*context, policy, FilesystemEntryKind::File, {}, 8);
    QCOMPARE(files.status, FilesystemIndexQueryStatus::Ready);
    QCOMPARE(quint64(files.entries.size()), limit);
  }
};

QTEST_GUILESS_MAIN(SearchdFilesystemRuntimeWatchTest)

#include "searchd_filesystem_runtime_watch_test.moc"
