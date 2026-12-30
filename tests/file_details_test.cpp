#include "files/file_details.h"
#include "files/file_model.h"
#include "files/file_recovery.h"
#include "files/transfer_engine.h"
#include "files/transfer_queue.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

using namespace HyprShelld;

namespace {
enum class Cache { Local, ClosePending, Current, PeerEdit, Offline };
std::atomic_int mountQueries{}, serverReads{};
std::atomic<Cache> cache{Cache::Local};
}

extern "C" int fstatfs(int fd, struct statfs *fs) noexcept
{
    const int result = ::syscall(SYS_fstatfs, fd, fs);
    if (!result && cache != Cache::Local) {
        ++mountQueries;
        fs->f_type = SMB2_SUPER_MAGIC;
    }
    return result;
}

// The local close timestamp is stale until the client refreshes it.
extern "C" int lstat(const char *path, struct stat *info) noexcept
{
    const int result = ::syscall(SYS_newfstatat, AT_FDCWD, path, info, AT_SYMLINK_NOFOLLOW);
    if (!result && cache == Cache::ClosePending && QByteArrayView(path).endsWith("/received"))
        --info->st_ctim.tv_sec;
    return result;
}

extern "C" int fstatat(int parent, const char *name, struct stat *info, int flags) noexcept
{
    const int result = ::syscall(SYS_newfstatat, parent, name, info, flags);
    if (!result && cache == Cache::ClosePending && !strcmp(name, "original.trashinfo"))
        --info->st_ctim.tv_sec;
    return result;
}

// Only the server sees a second client's same-size write until cache expiry.
extern "C" int statx(int parent, const char *name, int flags, unsigned mask, struct statx *info) noexcept
{
    const int result = ::syscall(SYS_statx, parent, name, flags, mask, info);
    if (!result && cache != Cache::Local && (flags & AT_STATX_FORCE_SYNC))
        ++serverReads;
    if (!result && (flags & AT_STATX_FORCE_SYNC) && (!strcmp(name, "received") || !strcmp(name, "original"))) {
        if (cache == Cache::PeerEdit)
            ++info->stx_ctime.tv_sec;
        if (cache == Cache::Offline) {
            errno = EIO;
            return -1;
        }
    }
    return result;
}

class FileDetailsTest : public QObject {
    Q_OBJECT
private slots:
    void permissions()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath("sample.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("notes"), 5);
        file.close();
        const auto source = Transfers::describe(path);
        FileDetails details;
        QVERIFY(!details.inspect(source).value("error").toString().isEmpty());
        details.setEnabled(true);
        const auto info = details.inspect(source);
        QVERIFY(info.value("editable").toBool());
        QCOMPARE(info.value("name").toString(), "sample.txt");
        auto change = [&](const QVariantMap &data, int mode) {
            return details.apply(data, mode, data.value("uid").toLongLong(), data.value("gid").toLongLong());
        };
        QVERIFY(!change(info, 04755).isEmpty());
        const int mode = info.value("mode").toInt() == 0600 ? 0640 : 0600;
        QCOMPARE(change(info, mode), "");
        QCOMPARE(details.inspect(Transfers::describe(path)).value("mode").toInt(), mode);
        QVERIFY(!change(info, 0777).isEmpty());
        const auto link = temp.filePath("pointer");
        QVERIFY(QFile::link(path, link));
        const auto linked = details.inspect(Transfers::describe(link));
        QVERIFY(!linked.value("editable").toBool());
        QVERIFY(!change(linked, 0777).isEmpty());
        QCOMPARE(linked.value("linkTarget").toString(), path);
        const auto before = details.inspect(Transfers::describe(path));
        QVERIFY(QFile::rename(path, temp.filePath("other")));
        QVERIFY(QFile::link(temp.filePath("other"), path));
        QVERIFY(!change(before, 0777).isEmpty());
    }

    void smbUndo_data()
    {
        QTest::addColumn<QString>("operation");
        QTest::addColumn<int>("response");
        for (const char *op : {"copy", "move", "rename", "trash"}) {
            QTest::addRow("%s-close", op) << QString(op) << int(Cache::Current);
            QTest::addRow("%s-peer-edit", op) << QString(op) << int(Cache::PeerEdit);
            QTest::addRow("%s-no-reply", op) << QString(op) << int(Cache::Offline);
        }
    }

    void smbUndo()
    {
        QFETCH(QString, operation);
        QFETCH(int, response);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto original = dir.filePath("original");
        const auto output = dir.filePath("received");
        qputenv("XDG_STATE_HOME", QFile::encodeName(dir.filePath("state")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(dir.filePath("data")));
        QFile source(original);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write("old"), 3);
        source.close();
        const auto reset = qScopeGuard([] { cache = Cache::Local; });
        cache = Cache(response) == Cache::Current ? Cache::ClosePending : Cache::Current;
        FileModel model;
        FileDetails details;
        FileRecovery recovery;
        TransferQueue transfers;
        details.setEnabled(true);
        details.observe(&model, &recovery, &transfers);
        transfers.setLauncher([] { return runTransferWorker() == 0; });
        transfers.setEnabled(true);
        recovery.setEnabled(true);
        if (operation == "trash") {
            recovery.trash({Transfers::describe(original)});
            QTRY_VERIFY(!recovery.busy());
            QCOMPARE(recovery.error(), "");
            QVERIFY(recovery.canUndo());
            recovery.refresh();
            QTRY_VERIFY(!recovery.busy());
            QVERIFY(recovery.canUndo());
        } else if (operation == "rename") {
            model.setEnabled(true);
            model.navigate(dir.path());
            QTRY_VERIFY(!model.busy());
            const auto rows = model.rowsNamed({"original"});
            QCOMPARE(rows.size(), 1);
            QVERIFY(model.beginEdit(rows.first().toInt()));
            model.renameItem("original", "received");
            QTRY_VERIFY(!model.busy());
            QVERIFY(details.canUndo());
        } else {
            QVERIFY(transfers.enqueue(operation, {Transfers::describe(original)},
                                      Transfers::describe(dir.path()), {"received"}));
            QTRY_VERIFY(!transfers.busy());
            QVERIFY(details.canUndo());
        }
        cache = Cache(response);
        if (operation == "trash")
            recovery.undo();
        else
            details.undo(&recovery, &transfers);
        QTRY_VERIFY(!recovery.busy() && !transfers.busy());
        const bool unchanged = cache == Cache::Current;
        QCOMPARE(details.error().isEmpty() && recovery.error().isEmpty(), unchanged);
        QCOMPARE(QFile::exists(original), unchanged || operation == "copy");
        QCOMPARE(QFile::exists(operation == "trash" ? dir.filePath("data/Trash/files/original") : output), !unchanged);
    }

    void smbBatchUndo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVariantList outputs;
        for (int i = 0; i < 16; ++i) {
            const auto folder = dir.filePath(QString::number(i % 2));
            QVERIFY(QDir().mkpath(folder));
            QFile file(folder + '/' + QString::number(i));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.close();
            outputs.append(Transfers::describe(file.fileName()));
        }
        FileModel model;
        FileDetails details;
        FileRecovery recovery;
        TransferQueue transfers;
        details.setEnabled(true);
        details.observe(&model, &recovery, &transfers);
        emit transfers.finishedOperation(outputs, {}, {});
        const auto reset = qScopeGuard([] { cache = Cache::Local; });
        cache = Cache::Current;
        mountQueries = serverReads = 0;
        // Leave Trash disabled so the counts only include the Undo check.
        details.undo(&recovery, &transfers);
        QCOMPARE(details.error(), "");
        QVERIFY(!details.canUndo());
        QCOMPARE(serverReads.load(), 16);
        QCOMPARE(mountQueries.load(), 2);
    }

    void smbTrashScan()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qputenv("XDG_DATA_HOME", QFile::encodeName(dir.filePath("data")));
        const auto bin = dir.filePath("data/Trash/");
        QVERIFY(QDir().mkpath(bin + "files"));
        QVERIFY(QDir().mkpath(bin + "info"));
        for (int i = 0; i < 300; ++i) {
            const QString key = i ? QString::number(i) : QStringLiteral("original");
            QFile data(bin + "files/" + key), info(bin + "info/" + key + ".trashinfo");
            QVERIFY(data.open(QIODevice::WriteOnly));
            QVERIFY(info.open(QIODevice::WriteOnly));
            QVERIFY(info.write("[Trash Info]\nPath=" + QFile::encodeName(dir.filePath(key))
                               + "\nDeletionDate=2026-01-01T12:00:00\n") > 0);
        }
        FileRecovery recovery;
        recovery.setEnabled(true);
        const auto reset = qScopeGuard([] { cache = Cache::Local; });
        cache = Cache::ClosePending;
        mountQueries = serverReads = 0;
        recovery.refresh();
        QTRY_VERIFY(!recovery.busy());
        QCOMPARE(recovery.error(), "");
        QCOMPARE(recovery.items().size(), 300);
        QCOMPARE(serverReads.load(), 600);
        QCOMPARE(mountQueries.load(), 1);
        auto id = [&](const QString &key) {
            for (const auto &row : recovery.items()) {
                if (row.toMap().value("key").toString() == key)
                    return row.toMap().value("id").toString();
            }
            return QString();
        };
        cache = Cache::Current;
        recovery.restore(id("original"));
        QTRY_VERIFY(!recovery.busy());
        QCOMPARE(recovery.error(), "");
        QVERIFY(QFile::exists(dir.filePath("original")));
        recovery.purge(id("1"), true);
        QTRY_VERIFY(!recovery.busy());
        QCOMPARE(recovery.error(), "");
        QCOMPARE(recovery.items().size(), 298);
    }

    void changedUndo()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("report.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        FileModel model;
        FileDetails details;
        FileRecovery recovery;
        TransferQueue transfers;
        details.setEnabled(true);
        details.observe(&model, &recovery, &transfers);
        emit model.itemChanged(Transfers::describe(path), "old.txt");
        QVERIFY(details.canUndo());
        QCOMPARE(file.write("new"), 3);
        file.close();
        details.undo(&recovery, &transfers);
        QVERIFY(!details.error().isEmpty());
        QVERIFY(QFile::exists(path));
        details.setEnabled(false);
        QVERIFY(!details.canUndo());
    }
};

QTEST_GUILESS_MAIN(FileDetailsTest)
#include "file_details_test.moc"
