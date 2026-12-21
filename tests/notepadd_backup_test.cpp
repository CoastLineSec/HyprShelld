#include "notepadd/editor_tabs.h"
#include "notepadd/note_backup.h"
#include "notepadd/note_storage.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;
using namespace HyprShelld::NoteBackupArchive;

namespace {
Record record(const QString &title, const QString &text)
{
    Record note;
    note.id = NoteStorage::newId();
    note.title = title;
    note.text = text;
    note.updated = 1'760'000'000'123LL;
    return note;
}

bool writeBackup(const QUrl &url, const Backup &backup)
{
    QString error;
    const auto bytes = encode(backup, error);
    QSaveFile file(url.toLocalFile());
    return !bytes.isEmpty() && file.open(QIODevice::WriteOnly)
        && file.write(bytes) == bytes.size() && file.commit();
}

NoteLibrary::Image picture(Qt::GlobalColor color, const QString &caption)
{
    QImage pixels(6, 8, QImage::Format_RGB32);
    pixels.fill(color);
    pixels.setText("Description", "Original metadata");
    QBuffer bytes;
    if (!bytes.open(QIODevice::WriteOnly) || !pixels.save(&bytes, "PNG"))
        return {};
    return {NoteStorage::newId(), bytes.data(), "image/png", caption};
}

QVariantMap entry(const NoteBackup &backup, const QString &id)
{
    for (const auto &item : backup.entries()) {
        const auto row = item.toMap();
        if (row.value("id") == id)
            return row;
    }
    return {};
}

QVariant role(const NoteLibrary &library, const QByteArray &name, int index = 0)
{
    return library.data(library.index(index), library.roleNames().key(name));
}
} // namespace

class NotepaddBackupTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QString root;

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QVERIFY(qputenv("XDG_DATA_HOME", (root + "/data").toUtf8()));
        QVERIFY(qputenv("XDG_STATE_HOME", (root + "/state").toUtf8()));
        QCOMPARE(NoteLibrary::directoryPath(), root + "/data/hyprshelld/notepadd");
    }

    void saveAndRestoreToFreshLibrary()
    {
        const auto first = picture(Qt::yellow, "Café"), second = picture(Qt::blue, "River");
        const auto text = QStringLiteral("\ufeffMontréal 📷\n  Last edit\n");
        QString id, hidden;
        QUrl file;
        {
            EditorTabs tabs;
            tabs.startRecovery();
            auto &library = *tabs.library();
            QVERIFY(library.open());
            const auto other = library.create("Hidden", {});
            const auto removed = library.create("Deleted", "private");
            QVERIFY(other && removed);
            hidden = other->id;
            QVERIFY(library.remove(removed->id, removed->revision));
            auto note = library.create("Album", "before");
            QVERIFY(note);
            id = note->id;
            note->pinned = true;
            note = library.update(*note);
            QVERIFY(note);
            note = library.addImages(id, note->revision, {first, second});
            QVERIFY(note);
            QVERIFY(library.moveImage(id, note->revision, second.id, 0));
            QVERIFY(library.organize(id, {}, "Trips", {"Travel", "Summer"}));
            QVERIFY(library.changeLabel(false, {}, "Unused"));
            QVERIFY(library.setView("Trips", "Travel", true, "title"));
            library.setQuery("River");
            QCOMPARE(library.count(), 1);
            QVERIFY(tabs.openNote(id));
            tabs.current()->setText(text);
            QVERIFY(tabs.current()->modified());
            auto &backup = *tabs.backup();
            QVERIFY(backup.save(QUrl::fromLocalFile(root)));
            QVERIFY(backup.busy());
            QVERIFY(!tabs.current()->modified());
            QTRY_VERIFY(!backup.busy());
            QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
            QVERIFY(backup.filename().endsWith(".notepadd.zip"));
            file = QUrl::fromLocalFile(root + "/" + backup.filename());
        }
        QVERIFY(qputenv("XDG_DATA_HOME", (root + "/fresh").toUtf8()));
        {
            EditorTabs tabs;
            auto &library = *tabs.library();
            QVERIFY(library.open());
            QCOMPARE(library.count(), 0);
            QSignalSpy pending(&library, &NoteLibrary::pendingChange);
            auto &backup = *tabs.backup();
            QVERIFY(backup.inspect(file));
            QTRY_VERIFY(!backup.busy());
            QVERIFY2(backup.reviewing(), qPrintable(backup.error()));
            QCOMPARE(backup.entries().size(), 2);
            QCOMPARE(backup.emptyFolders(), QStringList{"Unused"});
            const auto album = entry(backup, id);
            QCOMPARE(album.value("pictureCount").toInt(), 2);
            QCOMPARE(album.value("preview"), text.simplified());
            QVERIFY(album.value("conflict").toString().isEmpty());
            QCOMPARE(entry(backup, hidden).value("title"), "Hidden");
            QCOMPARE(library.count(), 0);
            QVERIFY(backup.restore({id, hidden}, true));
            QTRY_VERIFY(!backup.busy());
            QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
            QVERIFY(!backup.reviewing());
            QVERIFY(pending.isEmpty());
            QCOMPARE(library.count(), 2);
            QCOMPARE(role(library, "updated"), album.value("updated"));
        }
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.count(), 2);
        QVERIFY(reopened.recentlyDeleted().isEmpty());
        QCOMPARE(reopened.folders(), QStringList({"Trips", "Unused"}));
        QCOMPARE(role(reopened, "noteId"), id);
        QCOMPARE(role(reopened, "folderName"), "Trips");
        QCOMPARE(role(reopened, "noteTags").toStringList(), QStringList({"Travel", "Summer"}));
        const auto note = reopened.read(id);
        QVERIFY(note && note->pinned);
        QCOMPARE(note->text, text);
        QVERIFY(reopened.read(hidden));
        const auto images = reopened.localImages(id, note->revision);
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->first().bytes, second.bytes);
        QCOMPARE(images->first().caption, second.caption);
        QCOMPARE(images->last().bytes, first.bytes);
        QCOMPARE(images->last().caption, first.caption);
        QVERIFY(images->first().id != second.id && images->last().id != first.id);
    }

    void portableBackupLeavesHistoryOnThisComputer()
    {
        QUrl file;
        QString id;
        {
            EditorTabs tabs;
            QVERIFY(tabs.library()->open());
            const auto first = tabs.library()->create("Earlier title", "Earlier private text");
            QVERIFY(first && tabs.openNote(first->id));
            id = first->id;
            tabs.current()->setText("Current text");
            QVERIFY(tabs.renameNote(id, first->revision, "Latest"));
            QVERIFY(tabs.history()->open());
            QVERIFY(!tabs.history()->entries().isEmpty());
            auto &backup = *tabs.backup();
            QVERIFY(backup.save(QUrl::fromLocalFile(root)));
            QTRY_VERIFY(!backup.busy());
            QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
            file = QUrl::fromLocalFile(root + "/" + backup.filename());
            QFile archive(file.toLocalFile());
            QVERIFY(archive.open(QIODevice::ReadOnly));
            const auto data = archive.readAll();
            QVERIFY(data.contains("Current text"));
            QVERIFY(!data.contains("Earlier title"));
            QVERIFY(!data.contains("Earlier private text"));
        }
        QVERIFY(qputenv("XDG_DATA_HOME", (root + "/fresh").toUtf8()));
        EditorTabs recovered;
        QVERIFY(recovered.library()->open());
        QVERIFY(recovered.backup()->inspect(file));
        QTRY_VERIFY(!recovered.backup()->busy());
        QVERIFY(recovered.backup()->restore({id}, false));
        QTRY_VERIFY(!recovered.backup()->busy());
        QVERIFY(recovered.openNote(id));
        QCOMPARE(recovered.current()->text(), "Current text");
        QVERIFY(recovered.history()->open());
        QVERIFY(recovered.history()->entries().isEmpty());
    }

    void emptyFoldersWithoutNotes()
    {
        EditorTabs tabs;
        auto &library = *tabs.library();
        QVERIFY(library.open());
        auto &backup = *tabs.backup();
        const auto directory = QUrl::fromLocalFile(root);
        QVERIFY(backup.save(directory));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(!backup.error().isEmpty());
        QVERIFY(backup.filename().isEmpty());
        QVERIFY(library.changeLabel(false, {}, "Ideas"));
        QVERIFY(backup.save(directory));
        QTRY_VERIFY(!backup.busy());
        QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
        const auto file = QUrl::fromLocalFile(root + "/" + backup.filename());
        QVERIFY(library.changeLabel(false, "Ideas", {}));
        QVERIFY(library.folders().isEmpty());
        QVERIFY(backup.inspect(file));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(backup.reviewing());
        QVERIFY(backup.entries().isEmpty());
        QCOMPARE(backup.emptyFolders(), QStringList{"Ideas"});
        QVERIFY(!backup.restore({}, false));
        QVERIFY(backup.restore({}, true));
        QTRY_VERIFY(!backup.busy());
        QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
        QCOMPARE(library.folders(), QStringList{"Ideas"});
        QCOMPARE(library.count(), 0);
    }

    void unresolvedLocalEditsStopExport()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto note = tabs.library()->create("Work", "Original");
        QVERIFY(note && tabs.openNote(note->id));
        NoteLibrary other;
        QVERIFY(other.open());
        note->text = "Changed elsewhere";
        QVERIFY(other.update(*note));
        tabs.current()->setText("Typing here");
        auto &backup = *tabs.backup();
        QVERIFY(!backup.save(QUrl::fromLocalFile(root)));
        QVERIFY(!backup.busy());
        QVERIFY(!backup.error().isEmpty());
        QVERIFY(QDir(root).entryList({"*.notepadd.zip"}, QDir::Files).isEmpty());
        QCOMPARE(tabs.current()->text(), "Typing here");
        QVERIFY(tabs.current()->modified());
        auto kept = other.read(note->id);
        QVERIFY(kept);
        QCOMPARE(kept->text, "Changed elsewhere");
    }

    void restoreSelectedCopiesFromReviewedSnapshot()
    {
        EditorTabs tabs;
        auto &library = *tabs.library();
        QVERIFY(library.open());
        const auto active = library.create("Plan", "newer local edit");
        const auto removed = library.create("Retired", "in trash");
        QVERIFY(active && removed);
        QVERIFY(library.remove(removed->id, removed->revision));
        auto sameId = record("Plan", "earlier draft");
        sameId.id = active->id;
        auto inTrash = record("Retired", "older copy");
        inTrash.id = removed->id;
        const auto sameTitle = record("PLAN", "title alone");
        auto skipped = record("Not selected", "excluded");
        skipped.folder = "Other";
        const auto file = QUrl::fromLocalFile(root + "/review.notepadd.zip");
        QVERIFY(writeBackup(file, {{"Other", "Empty"}, {sameId, inTrash, sameTitle, skipped}}));
        auto &backup = *tabs.backup();
        QVERIFY(backup.inspect(file));
        QTRY_VERIFY(!backup.busy());
        QVERIFY2(backup.reviewing(), qPrintable(backup.error()));
        QCOMPARE(entry(backup, sameId.id).value("conflict"), "existing");
        QCOMPARE(entry(backup, inTrash.id).value("conflict"), "deleted");
        QCOMPARE(entry(backup, sameTitle.id).value("conflict"), "title");
        QVERIFY(!backup.restore({}, false));
        QVERIFY(!backup.restore({sameId.id, sameId.id}, false));
        QVERIFY(!backup.restore({NoteStorage::newId()}, false));
        QVERIFY(backup.reviewing());

        auto replacement = sameId;
        replacement.text = "replacement file";
        QVERIFY(writeBackup(file, {{}, {replacement}}));
        QVERIFY(backup.restore({sameId.id, inTrash.id, sameTitle.id}, false));
        QTRY_VERIFY(!backup.busy());
        QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
        QCOMPARE(library.count(), 4);
        QVERIFY(library.folders().isEmpty());
        QCOMPARE(library.recentlyDeleted().size(), 1);
        QCOMPARE(library.recentlyDeleted().first().toMap().value("preview"), "in trash");
        QStringList copies;
        for (int i = 0; i < library.count(); ++i) {
            const auto id = role(library, "noteId", i).toString();
            const auto note = library.read(id);
            QVERIFY(note);
            if (id == active->id) {
                QCOMPARE(note->text, active->text);
                QCOMPARE(note->revision, active->revision);
            } else {
                QVERIFY(id != inTrash.id && id != sameTitle.id && id != skipped.id);
                copies.append(note->text);
            }
        }
        copies.sort();
        QCOMPARE(copies, QStringList({"earlier draft", "older copy", "title alone"}));
    }

    void changedConflictRollsBackWholeSelection()
    {
        EditorTabs tabs;
        auto &library = *tabs.library();
        QVERIFY(library.open());
        const auto first = record("Collision", "from backup");
        auto second = record("Photo", "must roll back");
        second.images = {picture(Qt::green, "Forest")};
        second.tags = {"Travel"};
        second.folder = "Trips";
        const auto file = QUrl::fromLocalFile(root + "/rollback.notepadd.zip");
        QVERIFY(writeBackup(file, {{"Trips", "Empty"}, {first, second}}));
        auto &backup = *tabs.backup();
        QVERIFY(backup.inspect(file));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(backup.reviewing());
        // Restore processes records in reverse order. A conflict at the first
        // record must roll back earlier inserts, including pictures and folders.
        const auto local = library.create(first.title, "created during preview");
        QVERIFY(local);
        QVERIFY(backup.restore({first.id, second.id}, true));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(!backup.error().isEmpty());
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.count(), 1);
        QVERIFY(reopened.folders().isEmpty());
        QVERIFY(reopened.tags().isEmpty());
        const auto kept = reopened.read(local->id);
        QVERIFY(kept);
        QCOMPARE(kept->text, local->text);
        QCOMPARE(kept->revision, local->revision);
    }

    void missingPictureDetailsRollBackRestore()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto photo = record("Photo", "Caption required");
        photo.images = {picture(Qt::green, "Forest")};
        const auto file = QUrl::fromLocalFile(root + "/picture.notepadd.zip");
        QVERIFY(writeBackup(file, {{"Ideas"}, {photo}}));
        auto &backup = *tabs.backup();
        QVERIFY(backup.inspect(file));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(backup.reviewing());
        sqlite3 *db = nullptr;
        const auto path = NoteLibrary::directoryPath() + "/notes.sqlite3";
        QCOMPARE(sqlite3_open_v2(QFile::encodeName(path), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
        const int status = sqlite3_exec(db, "CREATE TRIGGER skip_details BEFORE INSERT ON note_image_details"
            " BEGIN SELECT RAISE(IGNORE); END", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        QCOMPARE(status, SQLITE_OK);
        QVERIFY(backup.restore({photo.id}, true));
        QTRY_VERIFY(!backup.busy());
        QVERIFY(!backup.error().isEmpty());
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.count(), 0);
        QVERIFY(reopened.folders().isEmpty());
    }

    void invalidNoteContentsRejectWholeBackup()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto &backup = *tabs.backup();
        const auto file = QUrl::fromLocalFile(root + "/invalid.notepadd.zip");
        const auto valid = record("Good", "still valid");
        auto item = record("Second", "text");
        item.images = {picture(Qt::cyan, "Photo")};
        auto reject = [&](const Record &bad) {
            QVERIFY(writeBackup(file, {{"Trips"}, {valid, bad}}));
            QVERIFY(backup.inspect(file));
            QTRY_VERIFY(!backup.busy());
            QVERIFY(!backup.error().isEmpty());
            QVERIFY(!backup.reviewing());
            QVERIFY(backup.entries().isEmpty());
            QVERIFY(!backup.restore({valid.id}, false));
            QCOMPARE(tabs.library()->count(), 0);
        };
        auto bad = item;
        bad.title = "Two\nlines";
        reject(bad);
        bad = item;
        bad.text.append(QChar::Null);
        reject(bad);
        bad = item;
        bad.folder = "Missing";
        reject(bad);
        bad = item;
        bad.tags = {"Tag", "TAG"};
        reject(bad);
        bad = item;
        bad.images[0].caption = "Caption\nbreak";
        reject(bad);
        bad = item;
        bad.images[0].bytes = "not a PNG";
        reject(bad);
    }
};

QTEST_GUILESS_MAIN(NotepaddBackupTest)
#include "notepadd_backup_test.moc"
