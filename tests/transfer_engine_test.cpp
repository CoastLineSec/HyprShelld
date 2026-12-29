#include "files/transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <csignal>
#include <linux/magic.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

using namespace HyprShelld::Transfers;

// Inject server responses only on the current test thread. The real kernel
// still performs all other I/O on the temporary source and destination.
namespace {
struct Failures {
    int mode = 0;
    int times = 0;
    int timeCalls = 0;
    int sync = 0;
    int stat = 0;
    int finishing = -1;
};
thread_local Failures faults;

int refused(int error)
{
    errno = error;
    return -1;
}
} // namespace

extern "C" int fchmod(int fd, mode_t mode) noexcept
{
    return faults.mode ? refused(faults.mode) : ::syscall(SYS_fchmod, fd, mode);
}

extern "C" int futimens(int fd, const timespec times[2]) noexcept
{
    ++faults.timeCalls;
    faults.finishing = fd;
    return faults.times ? refused(faults.times) : ::syscall(SYS_utimensat, fd, nullptr, times, 0);
}

extern "C" int fsync(int fd)
{
    return faults.sync && faults.finishing == fd ? refused(faults.sync) : ::syscall(SYS_fsync, fd);
}

extern "C" int fstat(int fd, struct stat *info) noexcept
{
    return faults.stat && faults.finishing == fd ? refused(faults.stat) : ::syscall(SYS_fstat, fd, info);
}

namespace {

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(data) == data.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QVariantMap request(const QString &action, const QString &source, const QString &destination, const QString &name = {})
{
    return {{"source", describe(source)}, {"destination", describe(destination)},
            {"token", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"operation", action}, {"name", name}};
}

QStringList contents(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

} // namespace

class TransferEngineTest final : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { faults = {}; }

    void serverMetadata_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<int>("times");
        QTest::addColumn<int>("sync");
        QTest::addColumn<int>("statError");
        QTest::addColumn<bool>("allowed");
        for (int error : {EOPNOTSUPP, ENOSYS, EPERM, EACCES, EIO, ENOSPC, EROFS}) {
            const bool allowed = error != EIO && error != ENOSPC && error != EROFS;
            QTest::addRow("mode-%d", error) << error << 0 << 0 << 0 << allowed;
            QTest::addRow("times-%d", error) << 0 << error << 0 << 0 << allowed;
        }
        QTest::newRow("both") << EPERM << EACCES << 0 << 0 << true;
        QTest::newRow("sync") << EPERM << EPERM << EACCES << 0 << false;
        QTest::newRow("stat") << EPERM << EPERM << 0 << EACCES << false;
    }

    void serverMetadata()
    {
        QFETCH(int, mode);
        QFETCH(int, times);
        QFETCH(int, sync);
        QFETCH(int, statError);
        QFETCH(bool, allowed);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("source"));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        QVERIFY(writeFile(dir.filePath("source/a"), "abc"));
        const auto task = request("copy", dir.filePath("source"), dir.filePath("out"));
        faults = {mode, times, 0, sync, statError};
        const auto result = perform(task);
        const auto timeCalls = faults.timeCalls;
        faults = {};
        if (!allowed) {
            QCOMPARE(result.value("status"), "error");
            QVERIFY(contents(dir.filePath("out")).isEmpty());
            return;
        }
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(timeCalls, 2);
        QCOMPARE(contents(dir.filePath("out")), QStringList{"source"});
        QCOMPARE(readFile(dir.filePath("out/source/a")), "abc");
    }

    void serverDuplicateAndMove()
    {
        QTemporaryDir dir, target(QDir::current().filePath("files-share-XXXXXX"));
        QVERIFY(dir.isValid() && target.isValid());
        const auto file = dir.filePath("report");
        QVERIFY(writeFile(file, "verified"));
        faults.mode = EACCES;
        faults.times = EOPNOTSUPP;
        const auto duplicate = perform(request("duplicate", file, dir.path()));
        const auto moved = perform(request("move", file, target.path()));
        faults = {};
        QCOMPARE(duplicate.value("status"), "done");
        QCOMPARE(moved.value("status"), "done");
        QCOMPARE(readFile(duplicate.value("output").toString()), "verified");
        QCOMPARE(readFile(target.filePath("report")), "verified");
        QVERIFY(!QFile::exists(file));
    }

    void serverCleanupOnCancel()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("source/sub"));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        QVERIFY(writeFile(dir.filePath("source/sub/a"), QByteArray(600000, 'x')));
        const auto task = request("copy", dir.filePath("source"), dir.filePath("out"));
        faults.mode = EOPNOTSUPP;
        const auto result = perform(task, [](qint64 done, qint64) { return !done; });
        faults = {};
        QCOMPARE(result.value("status"), "cancelled");
        QVERIFY(contents(dir.filePath("out")).isEmpty());
    }

    void copyAndDuplicate()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("Notes #1 'é'.txt");
        const auto data = QByteArray(600000, 'x');
        QVERIFY(writeFile(source, data));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        const auto target = dir.filePath("out");
        qint64 bytes = 0;
        qint64 size = 0;
        QVariantMap saved;
        auto result = perform(request("copy", source, target), [&](qint64 done, qint64 total) {
            if (done < bytes || total < done)
                return false;
            bytes = done;
            size = total;
            return true;
        }, [&](const QVariantMap &checkpoint) {
            saved = checkpoint;
            return true;
        });
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(bytes, data.size());
        QCOMPARE(size, data.size());
        QCOMPARE(saved.value("output"), result.value("output"));
        QVERIFY(!QFile::exists(saved.value("stage").toString()));
        QCOMPARE(readFile(result.value("output").toString()), data);
        QCOMPARE(readFile(source), data);
        QCOMPARE(contents(target).size(), 1);

        result = perform(request("duplicate", source, dir.path()));
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(result.value("output"), dir.filePath("Notes #1 'é' (2).txt"));
        QCOMPARE(readFile(result.value("output").toString()), data);
        result = perform(request("duplicate", source, dir.path()));
        QCOMPARE(result.value("output"), dir.filePath("Notes #1 'é' (3).txt"));
        result = perform(request("move", source, dir.path()));
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(result.value("output"), source);
        QCOMPARE(contents(dir.path()).size(), 4);
    }

    void reviewedConflicts()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("a.pdf");
        const auto target = dir.filePath("b.pdf");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));

        auto plan = request("copy", source, dir.path(), "b.pdf");
        const auto conflict = perform(plan);
        QCOMPARE(conflict.value("status"), "conflict");
        QCOMPARE(conflict.value("existing").toMap(), describe(target));
        QVERIFY(conflict.value("canReplace").toBool());
        plan["decision"] = "skip";
        QCOMPARE(perform(plan).value("status"), "skipped");
        QCOMPARE(readFile(target), "old");
        plan["decision"] = "keep";
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(dir.filePath("b (2).pdf")), "new");
        QCOMPARE(readFile(target), "old");

        plan["decision"] = "replace";
        QCOMPARE(perform(plan).value("status"), "error");
        plan["conflictIdentity"] = conflict.value("conflictIdentity");
        QVERIFY(writeFile(target, "edited"));
        QCOMPARE(perform(plan).value("status"), "error");
        QCOMPARE(readFile(target), "edited");

        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(target), "new");
        QCOMPARE(readFile(source), "new");
        QCOMPARE(contents(dir.path()).size(), 3);

        QVERIFY(writeFile(source, "another"));
        plan = request("move", source, dir.path(), "b.pdf");
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(target), "another");
        QVERIFY(!QFile::exists(source));
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void foldersAndLinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree + "/notes/empty"));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(tree + "/notes/.private", "note"));
        QVERIFY(writeFile(tree + "/notes/a", "other"));
        QVERIFY(writeFile(dir.filePath("outside"), "unrelated"));
        QVERIFY(::symlink("../../outside", QFile::encodeName(tree + "/notes/link").constData()) == 0);
        QVERIFY(::symlink(".", QFile::encodeName(tree + "/loop").constData()) == 0);
        QCOMPARE(perform(request("copy", tree, target)).value("status"), "done");
        QVERIFY(QDir(target + "/tree/notes/empty").exists());
        QCOMPARE(readFile(target + "/tree/notes/.private"), "note");
        QCOMPARE(QFileInfo(target + "/tree/notes/link").readSymLink(), "../../outside");
        QVERIFY(QFileInfo(target + "/tree/loop").isSymLink());
        QCOMPARE(readFile(dir.filePath("outside")), "unrelated");
        const auto conflict = perform(request("move", tree, target));
        QCOMPARE(conflict.value("status"), "conflict");
        QVERIFY(!conflict.value("canReplace").toBool());
        QCOMPARE(perform(request("link", tree, target, "shortcut")).value("status"), "done");
        QCOMPARE(QFileInfo(target + "/shortcut").symLinkTarget(), tree);
        const auto sameFolder = perform(request("link", tree, dir.path()));
        QCOMPARE(sameFolder.value("status"), "done");
        QCOMPARE(QFileInfo(dir.filePath("tree (2)")).symLinkTarget(), tree);
        const auto before = describe(tree);
        QCOMPARE(perform(request("move", tree, target, "moved")).value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QCOMPARE(before.value("identity"), describe(target + "/moved").value("identity"));
        QCOMPARE(perform(request("rename", target + "/moved", target, "new")).value("status"), "done");
        QCOMPARE(readFile(target + "/new/notes/a"), "other");
    }

    void invalidTargets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(QFile::link(tree, dir.filePath("alias")));
        QCOMPARE(perform(request("copy", tree, tree)).value("status"), "error");
        QCOMPARE(perform(request("move", tree, tree + "/sub")).value("status"), "error");
        QCOMPARE(perform(request("copy", tree, dir.filePath("alias/sub"))).value("status"), "error");
        QCOMPARE(perform(request("copy", tree, dir.filePath("alias"))).value("status"), "error");
        for (const auto *name : {"", ".", "..", "../elsewhere", "a/b"})
            QCOMPARE(perform(request("rename", tree, dir.path(), name)).value("status"), "error");
        QCOMPARE(contents(tree), QStringList{"sub"});
        const auto fifo = tree + "/stream";
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        QVERIFY(describe(fifo).isEmpty());
        QCOMPARE(perform(request("duplicate", tree, dir.path())).value("status"), "error");
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void cancellationAndRevalidation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(QDir().mkpath(target));
        const auto source = tree + "/sub/document";
        const QByteArray data(700000, 'n');
        QVERIFY(writeFile(source, data));
        const auto plan = request("copy", tree, target);
        const auto result = perform(plan, [](qint64 done, qint64) { return done == 0; });
        QCOMPARE(result.value("status"), "cancelled");
        QCOMPARE(readFile(source), data);
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(perform(plan, {}, [](const QVariantMap &) { return false; }).value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        bool edited = false;
        const auto interrupted = perform(plan, [&](qint64 done, qint64) {
            if (done > 0 && !edited)
                edited = writeFile(source, "new data");
            return true;
        });
        QVERIFY(edited);
        QCOMPARE(interrupted.value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(readFile(source), "new data");

        const auto stale = request("copy", source, target);
        QVERIFY(QFile::rename(source, tree + "/original"));
        QVERIFY(writeFile(source, "new contents"));
        QCOMPARE(perform(stale).value("status"), "error");
        const auto changed = request("move", tree, target);
        QVERIFY(QDir().rename(target, dir.filePath("old")));
        QVERIFY(QDir().mkdir(target));
        QCOMPARE(perform(changed).value("status"), "error");
        QCOMPARE(readFile(source), "new contents");
        QVERIFY(contents(target).isEmpty());
    }

    void raceBeforePublication()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        bool raced = false;
        auto changeTarget = [&](qint64 done, qint64) {
            if (done > 0 && !raced)
                raced = writeFile(target, "another file");
            return true;
        };
        auto plan = request("copy", source, dir.path(), "target");
        QCOMPARE(perform(plan, changeTarget).value("status"), "error");
        QVERIFY(raced);
        QCOMPARE(readFile(target), "another file");
        QVERIFY(writeFile(target, "old"));
        raced = false;
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan, changeTarget).value("status"), "error");
        QVERIFY(raced);
        QCOMPARE(readFile(target), "another file");
        QCOMPARE(readFile(source), "new");
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void interruptedStage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        QVERIFY(writeFile(source, "new"));
        const auto plan = request("copy", source, dir.path(), "target");
        QVariantMap checkpoint;
        const auto result = perform(plan, {}, [&](const QVariantMap &saved) {
            checkpoint = saved;
            const auto stage = saved.value("stage").toString();
            return QDir().mkdir(stage) && writeFile(stage + "/item", "other");
        });
        QCOMPARE(result.value("status"), "error");
        const auto stage = checkpoint.value("stage").toString();
        QVERIFY(recover(plan, checkpoint).contains(stage));
        QCOMPARE(readFile(stage + "/item"), "other");
        QCOMPARE(readFile(source), "new");
        QVERIFY(!QFile::exists(dir.filePath("target")));
    }

    void changedStagedSize()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        QVERIFY(writeFile(source, "small"));
        QString stage;
        bool changed = false;
        const auto result = perform(request("copy", source, dir.path(), "target"), [&](qint64 done, qint64 total) {
            if (!changed && total && done == total)
                changed = writeFile(stage + "/item", "larger");
            return true;
        }, [&](const QVariantMap &checkpoint) {
            stage = checkpoint["stage"].toString();
            return true;
        });
        QVERIFY(changed);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(contents(dir.path()), QStringList{"source"});
        QCOMPARE(readFile(source), "small");
    }

    void fileSizeLimit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        const QByteArray data(16384, 'a');
        QVERIFY(writeFile(source, data));
        rlimit previous{};
        QVERIFY(::getrlimit(RLIMIT_FSIZE, &previous) == 0);
        const auto old = std::signal(SIGXFSZ, SIG_IGN);
        QVERIFY(old != SIG_ERR);
        auto restore = qScopeGuard([&] {
            ::setrlimit(RLIMIT_FSIZE, &previous);
            std::signal(SIGXFSZ, old);
        });
        const rlimit limit{128, previous.rlim_max};
        QVERIFY(::setrlimit(RLIMIT_FSIZE, &limit) == 0);
        const auto result = perform(request("copy", source, dir.path(), "target"));
        QVERIFY(::setrlimit(RLIMIT_FSIZE, &previous) == 0);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(source), data);
        QCOMPARE(contents(dir.path()), QStringList{"source"});

        // A separate integration run supplies a tiny, private tmpfs. Never
        // exhaust the storage of the machine running the ordinary suite.
        const auto volume = qEnvironmentVariable("FILES_TEST_FULL_DIR");
        if (volume.isEmpty())
            return;
        struct statfs fs{};
        QVERIFY(::statfs(QFile::encodeName(volume).constData(), &fs) == 0);
        QVERIFY(fs.f_type == TMPFS_MAGIC && fs.f_blocks > 0 && fs.f_bsize > 0
            && fs.f_blocks <= 256 * 1024 / fs.f_bsize);
        QTemporaryDir small(QDir(volume).filePath("full-test-XXXXXX"));
        QVERIFY(small.isValid());
        const auto target = small.filePath("target");
        const QByteArray incoming(512 * 1024, 'x');
        QVERIFY(writeFile(source, incoming));
        QVERIFY(writeFile(target, "old"));
        auto plan = request("move", source, small.path(), "target");
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        const auto full = perform(plan);
        QCOMPARE(full.value("status"), "error");
        QCOMPARE(full.value("message"), result.value("message"));
        QCOMPARE(readFile(source), incoming);
        QCOMPARE(readFile(target), "old");
        QCOMPARE(contents(small.path()), QStringList{"target"});
    }

    void folderHardlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        const auto first = tree + "/left/note";
        const auto outside = dir.filePath("outside");
        QVERIFY(QDir().mkpath(tree + "/left"));
        QVERIFY(QDir().mkpath(tree + "/right/deeper"));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(first, "contents"));
        QVERIFY(writeFile(tree + "/unrelated", "contents"));
        QVERIFY(!::link(QFile::encodeName(first).constData(), QFile::encodeName(outside).constData()));
        for (int i = 0; i < 32; ++i) {
            const auto alias = tree + "/right/deeper/alias-" + QString::number(i);
            QVERIFY(!::link(QFile::encodeName(first).constData(), QFile::encodeName(alias).constData()));
        }

        qint64 bytes = 0;
        const auto result = perform(request("copy", tree, target), [&](qint64 done, qint64 total) {
            if (done < bytes || total < done)
                return false;
            bytes = done;
            return true;
        });
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(bytes, 34 * 8);
        const auto output = target + "/tree/left/note";
        struct stat copied{};
        QVERIFY(!::stat(QFile::encodeName(output).constData(), &copied));
        QCOMPARE(copied.st_nlink, 33u);
        QVERIFY(writeFile(output, "edited"));
        for (int i = 0; i < 32; ++i)
            QCOMPARE(readFile(target + "/tree/right/deeper/alias-" + QString::number(i)), "edited");
        QCOMPARE(readFile(target + "/tree/unrelated"), "contents");
        QCOMPARE(readFile(first), "contents");
        QCOMPARE(readFile(outside), "contents");

        const auto duplicate = perform(request("duplicate", tree, dir.path()));
        QCOMPARE(duplicate.value("status"), "done");
        const auto second = duplicate.value("output").toString();
        QVERIFY(writeFile(second + "/right/deeper/alias-0", "duplicate"));
        QCOMPARE(readFile(second + "/left/note"), "duplicate");
        QCOMPARE(readFile(first), "contents");
        QCOMPARE(readFile(output), "edited");
    }

    void cancelAndRecheckHardlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(tree + "/first", "untouched"));
        QVERIFY(!::link(QFile::encodeName(tree + "/first").constData(), QFile::encodeName(tree + "/second").constData()));
        const auto plan = request("copy", tree, target);
        const auto cancelled = perform(plan, [](qint64 done, qint64 total) { return !total || done < total; });
        QCOMPARE(cancelled.value("status"), "cancelled");
        QVERIFY(contents(target).isEmpty());

        QString stage;
        bool changed = false;
        const auto result = perform(plan, [&](qint64 done, qint64 total) {
            if (!changed && total && done == total)
                changed = writeFile(stage + "/item/first", "different contents");
            return true;
        }, [&](const QVariantMap &checkpoint) {
            stage = checkpoint["stage"].toString();
            return true;
        });
        QVERIFY(changed);
        QCOMPARE(result.value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(readFile(tree + "/first"), "untouched");
        QCOMPARE(readFile(tree + "/second"), "untouched");
    }

    void crossFilesystemHardlinks()
    {
        QTemporaryDir source, other(QDir::current().filePath("files-links-XXXXXX"));
        QVERIFY(source.isValid() && other.isValid());
        struct stat first{}, second{};
        QVERIFY(!::stat(QFile::encodeName(source.path()).constData(), &first));
        QVERIFY(!::stat(QFile::encodeName(other.path()).constData(), &second));
        if (first.st_dev == second.st_dev)
            QSKIP("A second writable file system is required.");
        const auto tree = source.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(writeFile(tree + "/one", "contents"));
        QVERIFY(!::link(QFile::encodeName(tree + "/one").constData(),
                        QFile::encodeName(tree + "/sub/two").constData()));
        const auto moved = perform(request("move", tree, other.path()));
        QCOMPARE(readFile(other.filePath("tree/one")), "contents");
        QCOMPARE(readFile(other.filePath("tree/sub/two")), "contents");
        QCOMPARE(moved.value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QVERIFY(writeFile(other.filePath("tree/one"), "edited after move"));
        QCOMPARE(readFile(other.filePath("tree/sub/two")), "edited after move");
    }

    void crossFilesystem()
    {
        QTemporaryDir source;
        QVERIFY(source.isValid());
        QTemporaryDir other(QDir::current().filePath("files-transfer-XXXXXX"));
        QVERIFY(other.isValid());
        auto device = [](const QString &path) {
            struct stat info{};
            return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? info.st_dev : dev_t{};
        };
        if (device(source.path()) == device(other.path()))
            QSKIP("A second writable file system is required.");
        const auto tree = source.filePath("tree");
        const auto target = other.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        const QByteArray data(600000, 'x');
        QVERIFY(writeFile(tree + "/sub/document", data));
        QVERIFY(QFile::link(tree + "/sub/document", tree + "/link"));
        const auto plan = request("move", tree, other.path());
        QCOMPARE(perform(plan, [](qint64 done, qint64) { return done == 0; }).value("status"), "cancelled");
        QCOMPARE(readFile(tree + "/sub/document"), data);
        QVERIFY(contents(other.path()).isEmpty());
        QCOMPARE(perform(plan).value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QCOMPARE(readFile(target + "/sub/document"), data);
        QVERIFY(QFileInfo(target + "/link").isSymLink());

        if (::geteuid() == 0)
            return;
        const auto keep = source.filePath("retained");
        QVERIFY(writeFile(keep, "retain me"));
        QVERIFY(::chmod(QFile::encodeName(source.path()).constData(), 0500) == 0);
        const auto result = perform(request("move", keep, other.path()));
        QVERIFY(::chmod(QFile::encodeName(source.path()).constData(), 0700) == 0);
        QCOMPARE(result.value("status"), "retained");
        QCOMPARE(readFile(keep), "retain me");
        QCOMPARE(readFile(other.filePath("retained")), "retain me");
    }
};

QTEST_GUILESS_MAIN(TransferEngineTest)
#include "transfer_engine_test.moc"
