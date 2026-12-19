#include "files/file_recovery.h"
#include "files/transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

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
};

} // namespace

class FileRecoveryTest final : public QObject {
    Q_OBJECT

private slots:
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
