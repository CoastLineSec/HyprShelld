#include "searchd/filesystem_change_monitor.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <filesystem>
#include <stop_token>

using namespace HyprShelld::Searchd;

namespace {

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

[[nodiscard]] FilesystemIndexPolicy policyFor(const QString &root) {
  return FilesystemIndexPolicy{
      .enabled = true,
      .roots = {{.path = nativePath(root)}},
  };
}

void createFile(const QString &path, const QByteArray &contents = "fixture") {
  QFile file(path);
  QVERIFY2(file.open(QIODevice::WriteOnly | QIODevice::Truncate),
           qPrintable(file.errorString()));
  QCOMPARE(file.write(contents), contents.size());
  file.close();
}

} // namespace

class SearchdFilesystemChangeMonitorTest final : public QObject {
  Q_OBJECT

private slots:
  void reportsDisabledAndNeedsRootsWithoutCreatingAWatcher() {
    FilesystemIndexPolicy policy;
    auto disabled = FilesystemChangeMonitor::prepare(policy);
    QCOMPARE(disabled.status, FilesystemWatchSetupStatus::Disabled);
    QVERIFY(!disabled.usable());
    QCOMPARE(disabled.descriptor, -1);

    policy.enabled = true;
    auto needsRoots = FilesystemChangeMonitor::prepare(policy);
    QCOMPARE(needsRoots.status, FilesystemWatchSetupStatus::NoAcceptedRoots);
    QVERIFY(!needsRoots.usable());
    QCOMPARE(needsRoots.descriptor, -1);
  }

  void watchesEveryAcceptedDirectoryRecursively() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QDir root(temporary.path());
    QVERIFY(root.mkpath(QStringLiteral("alpha/beta")));

    auto plan = FilesystemChangeMonitor::prepare(policyFor(temporary.path()));
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Ready);
    QVERIFY(plan.usable());
    QCOMPARE(plan.watchedDirectories, quint64{3});
    QCOMPARE(plan.failedDirectories, quint64{0});
    QCOMPARE(plan.roots.size(), 1);
    QCOMPARE(plan.roots.constFirst().status, FilesystemRootWatchStatus::Ready);
    QCOMPARE(plan.roots.constFirst().watchedDirectories, quint64{3});

    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    QVERIFY(monitor.active());

    createFile(root.filePath(QStringLiteral("alpha/beta/new.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(changes.count(), 1, 2'000);
    QVERIFY(!monitor.active());
  }

  void queuesMutationsThatHappenBeforeServiceThreadInstallation() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QDir root(temporary.path());

    auto plan = FilesystemChangeMonitor::prepare(policyFor(temporary.path()));
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Ready);
    createFile(root.filePath(QStringLiteral("changed-during-build.txt")));

    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    QTRY_COMPARE_WITH_TIMEOUT(changes.count(), 1, 2'000);
  }

  void noticesNewDirectoriesAtTheirWatchedParent() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QDir root(temporary.path());
    auto plan = FilesystemChangeMonitor::prepare(policyFor(temporary.path()));
    QCOMPARE(plan.watchedDirectories, quint64{1});

    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    QVERIFY(root.mkdir(QStringLiteral("created-after-snapshot")));
    QTRY_COMPARE_WITH_TIMEOUT(changes.count(), 1, 2'000);
  }

  void doesNotWatchHiddenOrExcludedSubtreesByDefault() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QDir root(temporary.path());
    QVERIFY(root.mkpath(QStringLiteral(".hidden/deep")));
    QVERIFY(root.mkpath(QStringLiteral("excluded/deep")));
    QVERIFY(root.mkpath(QStringLiteral("visible/deep")));

    auto policy = policyFor(temporary.path());
    policy.roots.front().excludedRelativePathPrefixes = {
        QStringLiteral("excluded")};
    auto plan = FilesystemChangeMonitor::prepare(policy);
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Ready);
    QCOMPARE(plan.watchedDirectories, quint64{3});

    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    createFile(root.filePath(QStringLiteral(".hidden/deep/private.txt")));
    createFile(root.filePath(QStringLiteral("excluded/deep/private.txt")));
    QTest::qWait(100);
    QCOMPARE(changes.count(), 0);

    createFile(root.filePath(QStringLiteral("visible/deep/public.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(changes.count(), 1, 2'000);
  }

  void doesNotFollowDirectorySymlinksByDefault() {
    QTemporaryDir rootDirectory;
    QTemporaryDir outsideDirectory;
    QVERIFY(rootDirectory.isValid());
    QVERIFY(outsideDirectory.isValid());
    const auto link = nativePath(
        QDir(rootDirectory.path()).filePath(QStringLiteral("outside-link")));
    std::error_code error;
    std::filesystem::create_directory_symlink(
        nativePath(outsideDirectory.path()), link, error);
    QVERIFY2(!error, error.message().c_str());

    auto plan =
        FilesystemChangeMonitor::prepare(policyFor(rootDirectory.path()));
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Ready);
    QCOMPARE(plan.watchedDirectories, quint64{1});

    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    createFile(QDir(outsideDirectory.path())
                   .filePath(QStringLiteral("outside-change.txt")));
    QTest::qWait(100);
    QCOMPARE(changes.count(), 0);
  }

  void symlinkOptInDoesNotWatchHiddenOrExcludedTargets() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QDir root(temporary.path());
    QVERIFY(root.mkpath(QStringLiteral(".hidden/deep")));
    QVERIFY(root.mkpath(QStringLiteral("excluded/deep")));
    std::filesystem::create_directory_symlink(
        ".hidden", nativePath(root.filePath(QStringLiteral("a-hidden-alias"))));
    std::filesystem::create_directory_symlink(
        "excluded",
        nativePath(root.filePath(QStringLiteral("b-excluded-alias"))));
    auto policy = policyFor(temporary.path());
    policy.followSymlinks = true;
    policy.roots.front().excludedRelativePathPrefixes = {
        QStringLiteral("excluded")};
    auto plan = FilesystemChangeMonitor::prepare(policy);
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Ready);
    QCOMPARE(plan.watchedDirectories, quint64{1});
    FilesystemChangeMonitor monitor;
    QSignalSpy changes(&monitor, &FilesystemChangeMonitor::changeDetected);
    QVERIFY(monitor.install(std::move(plan)));
    createFile(root.filePath(QStringLiteral(".hidden/deep/private.txt")));
    createFile(root.filePath(QStringLiteral("excluded/deep/private.txt")));
    QTest::qWait(100);
    QCOMPARE(changes.count(), 0);
  }

  void duplicateAndInvalidRootsProduceClosedPerRootHealth() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    auto policy = policyFor(temporary.path());
    policy.roots.push_back(policy.roots.front());
    policy.roots.push_back(
        {.path = nativePath(
             QDir(temporary.path()).filePath(QStringLiteral("missing")))});

    auto plan = FilesystemChangeMonitor::prepare(policy);
    QCOMPARE(plan.status, FilesystemWatchSetupStatus::Partial);
    QVERIFY(plan.usable());
    QCOMPARE(plan.watchedDirectories, quint64{1});
    QCOMPARE(plan.roots.size(), 3);
    QCOMPARE(plan.roots.at(0).configuredRootIndex, qsizetype{0});
    QCOMPARE(plan.roots.at(0).status, FilesystemRootWatchStatus::Ready);
    QCOMPARE(plan.roots.at(1).status, FilesystemRootWatchStatus::DuplicateRoot);
    QCOMPARE(plan.roots.at(2).status, FilesystemRootWatchStatus::InvalidRoot);
  }

  void invalidPolicyAndCancellationFailClosed() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    auto invalid = policyFor(temporary.path());
    invalid.roots.front().excludedRelativePathPrefixes = {
        QStringLiteral("../outside")};
    auto rejected = FilesystemChangeMonitor::prepare(invalid);
    QCOMPARE(rejected.status, FilesystemWatchSetupStatus::InvalidPolicy);
    QVERIFY(!rejected.usable());

    std::stop_source cancellation;
    cancellation.request_stop();
    auto cancelled = FilesystemChangeMonitor::prepare(
        policyFor(temporary.path()), cancellation.get_token());
    QCOMPARE(cancelled.status, FilesystemWatchSetupStatus::Cancelled);
    QVERIFY(!cancelled.usable());
  }
};

QTEST_GUILESS_MAIN(SearchdFilesystemChangeMonitorTest)

#include "searchd_filesystem_change_monitor_test.moc"
