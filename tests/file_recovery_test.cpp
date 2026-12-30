#include "files/file_recovery.h"
#include "files_no_replace_fixture.h"
#include "files/transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <fcntl.h>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <unistd.h>

using namespace HyprShelld;
using Transfers::describe;

namespace {

bool writeFile(const QString &path, const QByteArray &contents = "original")
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

struct Fixture {
    QTemporaryDir folder;
    const QString bin = folder.filePath("data/Trash");
    const QString name = folder.filePath("report");
    FileRecovery recovery;

    Fixture()
    {
        if (folder.isValid() && qputenv("XDG_DATA_HOME", QFile::encodeName(folder.filePath("data"))))
            recovery.setEnabled(true);
    }

    QString id() const { return recovery.items().value(0).toMap().value("id").toString(); }
    QStringList ids() const
    {
        QStringList result;
        for (const auto &item : recovery.items())
            result.append(item.toMap().value("id").toString());
        return result;
    }
};

} // namespace

namespace {
std::atomic_bool loseTrashLookup = false;
std::atomic_int createError = 0;
std::atomic_bool lostDirectoryReply, lostUnlinkReply;
}

extern "C" int statx(int dir, const char *name, int flags, unsigned mask, struct statx *info) noexcept
{
    if ((flags & AT_STATX_FORCE_SYNC) && !strcmp(name, "report")
        && !NoReplaceUnavailable::loseRenameReply && loseTrashLookup.exchange(false)) {
        errno = EIO;
        return -1;
    }
    return ::syscall(SYS_statx, dir, name, flags, mask, info);
}

extern "C" int linkat(int src, const char *from, int dst, const char *to, int flags) noexcept
{
    if (!strcmp(from, "report")) {
        if (const int error = createError.exchange(0)) {
            errno = error;
            return -1;
        }
    }
    return ::syscall(SYS_linkat, src, from, dst, to, flags);
}

extern "C" int renameat(int from, const char *source, int to, const char *target) noexcept
{
    const int result = ::syscall(SYS_renameat, from, source, to, target);
    if (!result && !strcmp(source, "report") && lostDirectoryReply.exchange(false)) {
        errno = EIO;
        return -1;
    }
    return result;
}

extern "C" int unlinkat(int dir, const char *name, int flags) noexcept
{
    const int result = ::syscall(SYS_unlinkat, dir, name, flags);
    if (!result && !strcmp(name, "report") && lostUnlinkReply.exchange(false)) {
        errno = EIO;
        return -1;
    }
    return result;
}

class FileRecoveryTest final : public QObject {
    Q_OBJECT

private slots:
    void lostTrashReply_data()
    {
        QTest::addColumn<QString>("operation");
        for (const auto *operation : {"rename", "unlink", "folder"})
            QTest::newRow(operation) << QString::fromLatin1(operation);
    }

    void lostTrashReply()
    {
        QFETCH(QString, operation);
        Fixture f;
        const bool folder = operation == "folder";
        const auto child = folder ? "/child" : "";
        if (folder)
            QVERIFY(QDir().mkdir(f.name));
        QVERIFY(writeFile(f.name + child));
        {
            NoReplaceUnavailable fixture;
            NoReplaceUnavailable::active = operation != "rename";
            NoReplaceUnavailable::loseRenameReply = operation == "rename";
            lostDirectoryReply = folder;
            lostUnlinkReply = operation == "unlink";
            f.recovery.trash({describe(f.name)});
            QTRY_VERIFY(!f.recovery.busy());
        }
        QVERIFY(!QFile::exists(f.name));
        const auto stored = f.bin + "/files/report";
        QCOMPARE(readFile(stored + child), "original");
        QVERIFY(QFile::exists(f.bin + "/info/report.trashinfo"));
        QVERIFY(f.recovery.error().contains(stored));
        QVERIFY(!f.id().isEmpty());
        f.recovery.restore(f.id());
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(readFile(f.name + child), "original");
    }

    void trashLookup_data()
    {
        QTest::addColumn<bool>("lost");
        QTest::newRow("lost") << true;
        QTest::newRow("permission") << false;
    }

    void trashLookup()
    {
        QFETCH(bool, lost);
        Fixture f;
        QVERIFY(writeFile(f.name));
        NoReplaceUnavailable fixture;
        const auto reset = qScopeGuard([] { loseTrashLookup = false; });
        NoReplaceUnavailable::active = false;
        NoReplaceUnavailable::denyRename = !lost;
        NoReplaceUnavailable::loseRenameReply = lost;
        loseTrashLookup = lost;
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!NoReplaceUnavailable::denyRename && !NoReplaceUnavailable::loseRenameReply && !loseTrashLookup);
        const auto stored = f.bin + "/files/report";
        QCOMPARE(QFile::exists(f.bin + "/info/report.trashinfo"), lost);
        QCOMPARE(QFile::exists(stored), lost);
        QCOMPARE(QFile::exists(f.name), !lost);
        QCOMPARE(readFile(lost ? stored : f.name), "original");
        const auto text = f.recovery.error();
        QCOMPARE(text.contains(f.name) && text.contains(stored), lost);
        QVERIFY(text.contains(lost ? "before deleting either" : "permissions"));
    }

    void delayedTrashAndRestore()
    {
        for (bool restore : {false, true}) {
            Fixture f;
            QVERIFY(writeFile(f.name));
            if (restore) {
                f.recovery.trash({describe(f.name)});
                QTRY_VERIFY(!f.recovery.busy());
                QVERIFY(!f.id().isEmpty());
            }
            NoReplaceUnavailable fixture;
            createError = EIO;
            if (restore)
                f.recovery.restore(f.id());
            else
                f.recovery.trash({describe(f.name)});
            QTRY_VERIFY(!f.recovery.busy());
            QCOMPARE(createError.load(), 0);
            const auto text = f.recovery.error();
            QVERIFY(text.contains("before deleting either"));
            QVERIFY(text.contains(f.name) && text.contains(f.bin + "/files/report"));
            QVERIFY(QFile::exists(f.bin + "/info/report.trashinfo"));
        }
    }

    void trashWithoutFlags()
    {
        NoReplaceUnavailable fixture;
        trashAndUndo();
        if (!QTest::currentTestFailed())
            hardLinkBatch();
        if (!QTest::currentTestFailed())
            symlinks();
    }

    void trashAndUndo()
    {
        Fixture f;
        const auto text = f.folder.filePath("100% # 你好.txt");
        QVERIFY(writeFile(text));
        QVERIFY(QDir().mkdir(f.name));
        QVERIFY(writeFile(f.name + "/child"));
        f.recovery.trash({describe(text), describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QVERIFY(!QFile::exists(text));
        QVERIFY(!QFile::exists(f.name));
        QCOMPARE(f.recovery.items().size(), 2);
        QVERIFY(f.recovery.canUndo());
        const auto metadata = readFile(f.bin + "/info/100% # 你好.txt.trashinfo");
        QVERIFY(metadata.startsWith("[Trash Info]\nPath=/"));
        QVERIFY(metadata.contains("100%25%20%23%20"));
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(readFile(text), "original");
        QCOMPARE(readFile(f.name + "/child"), "original");
        QVERIFY(f.recovery.items().isEmpty());
        QVERIFY(!f.recovery.canUndo());
    }

    void restartAndConflict()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        const auto id = f.id();
        QVERIFY(!id.isEmpty());
        FileRecovery reopened;
        reopened.setEnabled(true);
        reopened.refresh();
        QTRY_VERIFY(!reopened.busy());
        QVERIFY(writeFile(f.name, "new"));
        reopened.restore(id);
        QTRY_VERIFY(!reopened.busy());
        QVERIFY(!reopened.error().isEmpty());
        QCOMPARE(readFile(f.name), "new");
        QVERIFY(QFile::rename(f.name, f.name + ".new"));
        reopened.restore(id);
        QTRY_VERIFY(!reopened.busy());
        QCOMPARE(reopened.error(), QString());
        QCOMPARE(readFile(f.name), "original");
        QCOMPARE(readFile(f.name + ".new"), "new");
    }

    void restoreMissingFolders()
    {
        Fixture f;
        const auto origin = f.folder.filePath("Old");
        const auto destination = f.folder.filePath("New # 100%");
        QVERIFY(QDir().mkpath(origin + "/Folder"));
        QVERIFY(QDir().mkdir(destination));
        QVERIFY(writeFile(origin + "/Folder/child", "nested"));
        QVERIFY(writeFile(origin + "/東京.txt", "personal"));
        QVERIFY(writeFile(f.name));
        f.recovery.trash({describe(f.name), describe(origin + "/Folder"), describe(origin + "/東京.txt")});
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.items().size(), 3);
        QVERIFY(QDir().rmdir(origin));
        auto chosen = f.ids();
        const auto untouched = std::find_if(chosen.begin(), chosen.end(), [](const auto &id) {
            return id.contains("/report/");
        });
        QVERIFY(untouched != chosen.end());
        chosen.erase(untouched);
        f.recovery.restoreSelected(chosen);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QCOMPARE(f.recovery.items().size(), 3);
        QCOMPARE(f.recovery.localFolder(QUrl::fromLocalFile(destination)), destination);
        QVERIFY(f.recovery.localFolder(QUrl("file://host/folder")).isEmpty());
        QVERIFY(f.recovery.localFolder(QUrl("smb://host/folder")).isEmpty());
        f.recovery.restoreTo(chosen, destination, false);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(readFile(destination + "/Folder/child"), "nested");
        QCOMPARE(readFile(destination + "/東京.txt"), "personal");
        QCOMPARE(f.recovery.items().size(), 1);
        QVERIFY(!QFile::exists(f.name));
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(readFile(f.name), "original");
    }

    void restoreConflicts()
    {
        Fixture f;
        const auto first = f.folder.filePath("first");
        const auto second = f.folder.filePath("second");
        const auto to = f.folder.filePath("to");
        for (const auto &path : {first, second, to})
            QVERIFY(QDir().mkdir(path));
        QVERIFY(writeFile(first + "/A.txt", "one"));
        QVERIFY(writeFile(second + "/A.txt", "two"));
        QVERIFY(writeFile(first + "/A (2).txt", "three"));
        QVERIFY(writeFile(to + "/A.txt", "keep"));
        f.recovery.trash({describe(first + "/A.txt"), describe(second + "/A.txt"), describe(first + "/A (2).txt")});
        QTRY_VERIFY(!f.recovery.busy());
        const auto ids = f.ids();
        QCOMPARE(ids.size(), 3);
        f.recovery.restoreTo(ids, to, false);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QCOMPARE(f.recovery.items().size(), 3);
        QVERIFY(!QFile::exists(to + "/A (2).txt"));
        QVERIFY(!QFile::exists(to + "/A (3).txt"));
        f.recovery.restoreTo(ids, to, true);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QVERIFY(f.recovery.items().isEmpty());
        QCOMPARE(readFile(to + "/A.txt"), "keep");
        QCOMPARE(readFile(to + "/A (2).txt"), "three");
        const QSet<QByteArray> copies{readFile(to + "/A (3).txt"), readFile(to + "/A (4).txt")};
        QCOMPARE(copies, (QSet<QByteArray>{"one", "two"}));
    }

    void restoreToRejectsStaleOrUnsafe()
    {
        Fixture f;
        const auto alt = f.folder.filePath("alias");
        const auto to = f.folder.filePath("destination");
        QVERIFY(QDir().mkdir(to));
        QVERIFY(QFile::link(to, alt));
        QVERIFY(writeFile(f.name));
        QVERIFY(writeFile(f.name + "2"));
        f.recovery.trash({describe(f.name), describe(f.name + "2")});
        QTRY_VERIFY(!f.recovery.busy());
        const auto ids = f.ids();
        QCOMPARE(ids.size(), 2);
        for (const auto &destination : QStringList{{}, "relative", alt, f.bin + "/files", to + "/../destination"}) {
            f.recovery.restoreTo(ids, destination, true);
            QTRY_VERIFY(!f.recovery.busy());
            QVERIFY(!f.recovery.error().isEmpty());
            QCOMPARE(f.recovery.items().size(), 2);
        }
        f.recovery.restoreTo({ids.first(), "unknown"}, to, false);
        QVERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        f.recovery.restoreTo({ids.first(), ids.first()}, to, false);
        QVERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        const auto last = f.recovery.items().last().toMap()["key"].toString();
        QVERIFY(writeFile(f.bin + "/files/" + last, "changed"));
        f.recovery.restoreTo(ids, to, true);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QCOMPARE(f.recovery.items().size(), 2);
        QVERIFY(QDir(to).isEmpty());
        f.recovery.restoreSelected(f.ids());
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QVERIFY(f.recovery.items().isEmpty());
        QCOMPARE(readFile(f.folder.filePath(last)), "changed");
    }

    void restoreLinkedSubset()
    {
        Fixture f;
        const auto alias = f.name + "2";
        const auto to = f.folder.filePath("restored");
        QVERIFY(QDir().mkdir(to));
        QVERIFY(writeFile(f.name));
        QVERIFY(::link(QFile::encodeName(f.name).constData(), QFile::encodeName(alias).constData()) == 0);
        f.recovery.trash({describe(f.name), describe(alias)});
        QTRY_VERIFY(!f.recovery.busy());
        const auto first = f.recovery.items().first().toMap()["name"].toString();
        f.recovery.restoreTo({f.id()}, to, false);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(f.recovery.items().size(), 1);
        QVERIFY(f.recovery.canUndo());
        const auto remaining = f.recovery.items().first().toMap()["path"].toString();
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(f.recovery.items().isEmpty());
        QVERIFY(writeFile(remaining, "shared"));
        QCOMPARE(readFile(to + "/" + first), "shared");
    }

    void hardLinkBatch()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        const auto original = QFile::encodeName(f.name);
        QStringList paths{f.name};
        for (int i = 1; i < 32; ++i) {
            paths.append(f.name + QString::number(i));
            QVERIFY(::link(original.constData(), QFile::encodeName(paths.last()).constData()) == 0);
        }
        const auto selection = [&] {
            QVariantList items;
            for (const auto &path : paths)
                items.append(describe(path));
            return items;
        };
        const auto selected = selection();
        f.recovery.trash(selected);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(f.recovery.items().size(), selected.size());
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(f.recovery.items().size(), 0);
        for (const auto &path : paths)
            QCOMPARE(readFile(path), "original");

        // An independent write still invalidates the reviewed revision.
        const auto previous = selection();
        QVERIFY(writeFile(f.name, "updated"));
        f.recovery.erase(previous, true);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        for (const auto &path : paths)
            QCOMPARE(readFile(path), "updated");

        const auto current = selection();
        f.recovery.erase(current.mid(0, 16), true);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        for (const auto &path : paths.mid(0, 16))
            QVERIFY(!QFile::exists(path));
        f.recovery.trash(selection().mid(16));
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.items().size(), 16);
        f.recovery.empty(true);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QVERIFY(f.recovery.items().isEmpty());
    }

    void externalRecord()
    {
        Fixture f;
        QVERIFY(QDir().mkpath(f.bin + "/files"));
        QVERIFY(QDir().mkpath(f.bin + "/info"));
        const auto metadata = f.bin + "/info/report.trashinfo";
        QVERIFY(writeFile(f.bin + "/files/report"));
        QVERIFY(writeFile(metadata, "[Trash Info]\r\nPath=" + QFile::encodeName(f.name)
                          + "\r\nDeletionDate=2026-01-02T12:00:00\r\n"));
        f.recovery.refresh();
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.items().size(), 1);
        QCOMPARE(f.recovery.items().first().toMap().value("path").toString(), f.name);
        f.recovery.restore(f.id());
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(readFile(f.name), "original");
    }

    void duplicateNames()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        const auto first = f.id();
        QVERIFY(writeFile(f.name, "new"));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.items().size(), 2);
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(readFile(f.name), "new");
        QCOMPARE(first, f.id());
        f.recovery.purge(first, false);
        QVERIFY(!f.recovery.busy());
        QCOMPARE(first, f.id());
        f.recovery.purge(first, true);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(f.recovery.items().isEmpty());
        QCOMPARE(readFile(f.name), "new");
    }

    void emptyIsSnapshotOnly()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.items().size(), 1);
        QCOMPARE(f.recovery.items().first().toMap().value("root").toString(), f.bin);
        const auto second = f.folder.filePath("another");
        QVERIFY(writeFile(second));
        FileRecovery other;
        other.setEnabled(true);
        other.trash({describe(second)});
        QTRY_VERIFY(!other.busy());
        QCOMPARE(other.items().size(), 2);
        f.recovery.empty(false);
        QVERIFY(!f.recovery.busy());
        QVERIFY(QFile::exists(f.bin + "/files/report"));
        f.recovery.empty(true);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QCOMPARE(f.recovery.items().size(), 1);
        QVERIFY(!QFile::exists(f.bin + "/files/report"));
        QCOMPARE(readFile(f.bin + "/files/another"), "original");
        QVERIFY(!f.recovery.canUndo());
    }

    void changedSelection()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        const auto original = describe(f.name);
        QVERIFY(QFile::rename(f.name, f.name + ".old"));
        QVERIFY(writeFile(f.name, "new"));
        f.recovery.erase({original}, true);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        f.recovery.clearError();
        f.recovery.trash({original});
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QCOMPARE(readFile(f.name), "new");
        QCOMPARE(readFile(f.name + ".old"), "original");
    }

    void changedTrashEntry()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        const auto stale = f.id();
        const auto path = f.bin + "/files/report";
        QVERIFY(writeFile(path, "newer version"));
        f.recovery.purge(stale, true);
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QVERIFY(!f.recovery.canUndo());
        QCOMPARE(readFile(path), "newer version");
        const auto metadata = f.bin + "/info/report.trashinfo";
        QVERIFY(writeFile(metadata, "[Trash Info]\nPath=../../escaped\nDeletionDate=2026-01-02T12:00:00\n"));
        f.recovery.restore(f.id());
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QVERIFY(f.recovery.items().isEmpty());
        QCOMPARE(readFile(path), "newer version");
    }

    void symlinks()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        const auto dir = f.folder.filePath("folder");
        QVERIFY(QDir().mkdir(dir));
        QVERIFY(QFile::link(f.name, dir + "/alias"));
        f.recovery.trash({describe(dir + "/alias")});
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(readFile(f.name), "original");
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(QFileInfo(dir + "/alias").isSymbolicLink());
        const auto outside = f.folder.filePath("elsewhere");
        QVERIFY(QDir().mkdir(outside));
        QVERIFY(writeFile(outside + "/child"));
        QVERIFY(QFile::link(outside, dir + "/link"));
        f.recovery.erase({describe(dir)}, false);
        QVERIFY(!f.recovery.busy());
        QVERIFY(QFile::exists(dir));
        f.recovery.erase({describe(dir)}, true);
        QTRY_VERIFY(!f.recovery.busy());
        QCOMPARE(f.recovery.error(), QString());
        QVERIFY(!QFile::exists(dir));
        QCOMPARE(readFile(f.name), "original");
        QCOMPARE(readFile(outside + "/child"), "original");
    }

    void unsafeTrashFolder()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        QVERIFY(QDir().mkpath(f.bin + "/info"));
        QVERIFY(QFile::link(f.folder.path(), f.bin + "/files"));
        f.recovery.trash({describe(f.name)});
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QCOMPARE(readFile(f.name), "original");
    }

    void originalParentChanged()
    {
        Fixture f;
        const auto dir = f.folder.filePath("parent");
        QVERIFY(QDir().mkdir(dir));
        QVERIFY(writeFile(dir + "/report"));
        f.recovery.trash({describe(dir + "/report")});
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(QDir().rename(dir, dir + ".old"));
        QVERIFY(QDir().mkdir(dir));
        f.recovery.undo();
        QTRY_VERIFY(!f.recovery.busy());
        QVERIFY(!f.recovery.error().isEmpty());
        QVERIFY(!QFile::exists(dir + "/report"));
        QCOMPARE(readFile(f.bin + "/files/report"), "original");
        QVERIFY(f.recovery.canUndo());
    }

    void disabled()
    {
        Fixture f;
        QVERIFY(writeFile(f.name));
        f.recovery.setEnabled(false);
        f.recovery.trash({describe(f.name)});
        f.recovery.erase({describe(f.name)}, true);
        f.recovery.refresh();
        QVERIFY(!f.recovery.busy());
        QVERIFY(f.recovery.items().isEmpty());
        QCOMPARE(readFile(f.name), "original");
    }
};

QTEST_GUILESS_MAIN(FileRecoveryTest)
#include "file_recovery_test.moc"
