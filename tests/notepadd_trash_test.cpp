#include "notepadd/note_library.h"

#include <QAbstractItemModelTester>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>

using HyprShelld::NoteLibrary;

namespace {
constexpr qint64 retention = 30LL * 24 * 60 * 60 * 1000;

NoteLibrary::Image picture(const QByteArray &bytes)
{
    return {QUuid::createUuid().toString(QUuid::WithoutBraces), bytes, "image/png"};
}

QVariantMap deleted(const NoteLibrary &library, const QString &id)
{
    for (const auto &entry : library.recentlyDeleted()) {
        const auto row = entry.toMap();
        if (row.value("noteId").toString() == id)
            return row;
    }
    return {};
}

QVariant role(const NoteLibrary &library, const QByteArray &name)
{
    return library.data(library.index(0), library.roleNames().key(name));
}

// Change one deletion date in the isolated database to simulate elapsed time.
bool runSql(const char *sql)
{
    sqlite3 *db = nullptr;
    const auto close = qScopeGuard([&] { sqlite3_close(db); });
    const auto path = QFile::encodeName(NoteLibrary::directoryPath() + "/notes.sqlite3");
    return sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK
        && sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK && sqlite3_changes(db) == 1;
}

int storedRows()
{
    sqlite3 *db = nullptr;
    sqlite3_stmt *rows = nullptr;
    const auto close = qScopeGuard([&] { sqlite3_finalize(rows); sqlite3_close(db); });
    const auto path = QFile::encodeName(NoteLibrary::directoryPath() + "/notes.sqlite3");
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK
        || sqlite3_prepare_v2(db, R"SQL(
            SELECT (SELECT count(*) FROM notes)
                 + (SELECT count(*) FROM note_images)
                 + (SELECT count(*) FROM note_image_details)
                 + (SELECT count(*) FROM note_labels)
        )SQL", -1, &rows, nullptr) != SQLITE_OK || sqlite3_step(rows) != SQLITE_ROW)
        return -1;
    return sqlite3_column_int(rows, 0);
}
} // namespace

class NotepaddTrashTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QVERIFY(qputenv("XDG_STATE_HOME", (root + "/state").toUtf8()));
        QCOMPARE(NoteLibrary::directoryPath(), root + "/hyprshelld/notepadd");
    }

    void restoreCompleteNoteAfterRestart()
    {
        const auto first = picture(QByteArray("a\0b", 3)), second = picture("second");
        const auto body = QStringLiteral("Café\n  Field notes 📷");
        QString id, revision;
        {
            NoteLibrary library;
            QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
            QSignalSpy pending(&library, &NoteLibrary::pendingChange);
            QVERIFY(library.open());
            auto note = library.create("Album", body);
            QVERIFY(note);
            id = note->id;
            note->pinned = true;
            note = library.update(*note);
            QVERIFY(note);
            note = library.addImages(id, note->revision, {first, second});
            QVERIFY(note);
            note = library.setImageCaption(id, note->revision, second.id, "North summit");
            QVERIFY(note);
            note = library.moveImage(id, note->revision, second.id, 0);
            QVERIFY(note);
            QVERIFY(library.organize(id, {}, "Trips", {"Travel"}));
            const auto labels = role(library, "labelVersion").toString();
            const auto before = QDateTime::currentMSecsSinceEpoch();
            QVERIFY(library.remove(id, note->revision));
            QCOMPARE(library.count(), 0);
            QCOMPARE(library.recentlyDeleted().size(), 1);
            const auto item = deleted(library, id);
            revision = item.value("revision").toString();
            QVERIFY(!revision.isEmpty() && revision != note->revision);
            const auto when = item.value("deletedAt").toLongLong();
            QVERIFY(when >= before && when <= QDateTime::currentMSecsSinceEpoch());
            QCOMPARE(item.value("expiresAt").toLongLong(), when + retention);
            QCOMPARE(item.value("title"), "Album");
            QCOMPARE(item.value("preview"), body.simplified());
            QCOMPARE(item.value("pictureCount").toInt(), 2);
            QVERIFY(item.value("pinned").toBool());
            QCOMPARE(item.value("folderName"), "Trips");
            QCOMPARE(item.value("noteTags").toStringList(), QStringList{"Travel"});
            QVERIFY(library.tags().isEmpty());
            for (const auto *query : {"Album", "Field notes", "summit", "Trips", "Travel"}) {
                library.setQuery(query);
                QCOMPARE(library.count(), 0);
            }
            library.setQuery({});
            QVERIFY(!library.read(id));
            QVERIFY(!library.localImages(id, revision));
            QVERIFY(!library.organize(id, labels, {}, {}));
            QVERIFY(!library.setImageCaption(id, revision, first.id, "changed"));
            QVERIFY(!library.remove(id, revision));
            // Even knowing the new revision must not let a normal save revive the note.
            note->revision = revision;
            note->text = "changed";
            QVERIFY(!library.update(*note));
            QVERIFY(library.changeLabel(false, "Trips", {}));
            QVERIFY(library.folders().isEmpty());
            QVERIFY(pending.isEmpty());
        }

        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.count(), 0);
        QCOMPARE(deleted(reopened, id).value("folderName"), "Trips");
        QVERIFY(reopened.restoreNote(id, revision));
        QVERIFY(reopened.recentlyDeleted().isEmpty());
        QVERIFY(reopened.setView("Trips", "Travel", true, "recent"));
        reopened.setQuery("summit");
        QCOMPARE(reopened.count(), 1);
        const auto note = reopened.read(id);
        QVERIFY(note && note->pinned && note->revision != revision);
        QCOMPARE(note->text, body);
        const auto images = reopened.localImages(id, note->revision);
        QVERIFY(images);
        QCOMPARE(images->size(), 2);
        QCOMPARE(images->first().id, second.id);
        QCOMPARE(images->first().caption, "North summit");
        QCOMPARE(images->first().bytes, second.bytes);
        QCOMPARE(images->last().id, first.id);
        QCOMPARE(images->last().bytes, first.bytes);
        QVERIFY(images->last().caption.isEmpty());
    }

    void staleConfirmationsCannotAffectAnotherDeletion()
    {
        NoteLibrary a, b;
        QVERIFY(a.open());
        auto note = a.create("Plan", "first");
        QVERIFY(note);
        const auto id = note->id;
        QVERIFY(!a.restoreNote(id, note->revision));
        QVERIFY(!a.deleteForever(id, note->revision));
        QVERIFY(a.remove(id, note->revision));
        const auto previous = deleted(a, id).value("revision").toString();
        QVERIFY(b.open());
        QVERIFY(b.restoreNote(id, previous));
        note = b.read(id);
        QVERIFY(note);
        note->text = "updated";
        note = b.update(*note);
        QVERIFY(note);
        QVERIFY(b.remove(id, note->revision));
        const auto current = deleted(b, id).value("revision").toString();
        QVERIFY(!current.isEmpty() && current != previous);
        QVERIFY(!a.restoreNote(id, previous));
        QVERIFY(!a.deleteForever(id, previous));
        QVERIFY(a.refreshDeleted());
        QCOMPARE(deleted(a, id).value("preview"), "updated");
        QCOMPARE(deleted(a, id).value("revision"), current);
        QVERIFY(a.deleteForever(id, current));
        QVERIFY(a.recentlyDeleted().isEmpty());
        QVERIFY(!b.restoreNote(id, current));
        QCOMPARE(storedRows(), 0);
    }

    void lockedStorageKeepsTheOriginalDeletion()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        const auto note = library.create("Draft", "keep");
        QVERIFY(note);
        QVERIFY(library.remove(note->id, note->revision));
        const auto entry = deleted(library, note->id);
        const auto revision = entry.value("revision").toString();
        QVERIFY(!revision.isEmpty());
        sqlite3 *other = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(other); });
        const auto path = QFile::encodeName(NoteLibrary::directoryPath() + "/notes.sqlite3");
        QCOMPARE(sqlite3_open_v2(path, &other, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!library.restoreNote(note->id, revision));
        QVERIFY(!library.deleteForever(note->id, revision));
        QVERIFY(!library.error().isEmpty());
        QCOMPARE(library.count(), 0);
        QCOMPARE(deleted(library, note->id), entry);
        QCOMPARE(sqlite3_exec(other, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(library.restoreNote(note->id, revision));
        QVERIFY(library.error().isEmpty());
        QCOMPARE(role(library, "preview"), "keep");
    }

    void purgeOnOpenAndRefresh()
    {
        QString recent;
        {
            NoteLibrary library;
            QVERIFY(library.open());
            QVERIFY(library.create("Active", "keep"));
            for (const auto *name : {"Startup", "Refresh", "Recent"}) {
                auto note = library.create(name, "deleted");
                QVERIFY(note);
                note = library.addImages(note->id, note->revision, {picture("bytes")});
                QVERIFY(note);
                QVERIFY(library.organize(note->id, {}, {}, {"Tag"}));
                QVERIFY(library.remove(note->id, note->revision));
                recent = note->id;
            }
        }
        QVERIFY(runSql("UPDATE notes SET deleted_at=(unixepoch()-31*86400)*1000 WHERE title='Startup'"));
        QVERIFY(runSql("UPDATE notes SET deleted_at=(unixepoch()-29*86400)*1000 WHERE title='Recent'"));
        NoteLibrary library;
        QVERIFY(library.open());
        QCOMPARE(library.recentlyDeleted().size(), 2);
        // One active row plus a note, label, picture and caption row per retained deletion.
        QCOMPARE(storedRows(), 1 + 2 * 4);
        QVERIFY(runSql("UPDATE notes SET deleted_at=(unixepoch()-30*86400)*1000 WHERE title='Refresh'"));
        QVERIFY(library.refreshDeleted());
        QCOMPARE(library.recentlyDeleted().size(), 1);
        QCOMPARE(storedRows(), 1 + 4);
        const auto revision = deleted(library, recent).value("revision").toString();
        QVERIFY(!revision.isEmpty());
        QVERIFY(runSql("UPDATE notes SET deleted_at=(unixepoch()-31*86400)*1000 WHERE title='Recent'"));
        QVERIFY(!library.restoreNote(recent, revision));
        QVERIFY(!library.deleteForever(recent, revision));
        QVERIFY(library.refreshDeleted());
        QVERIFY(library.recentlyDeleted().isEmpty());
        QCOMPARE(storedRows(), 1);
        QCOMPARE(role(library, "title"), "Active");
    }

    void expiryWhileLibraryStaysOpen()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        const auto soon = library.create("Soon", {});
        const auto later = library.create("Later", {});
        QVERIFY(soon && later);
        QVERIFY(library.remove(soon->id, soon->revision));
        QVERIFY(library.remove(later->id, later->revision));
        const auto due = QDateTime::currentMSecsSinceEpoch() + 500;
        QVERIFY(runSql("UPDATE notes SET deleted_at=" + QByteArray::number(due - retention) + " WHERE title='Soon'"));
        QVERIFY(library.refreshDeleted());
        QCOMPARE(library.recentlyDeleted().size(), 2);
        QSignalSpy changes(&library, &NoteLibrary::recentlyDeletedChanged);
        QTRY_COMPARE(changes.size(), 1);
        QVERIFY(QDateTime::currentMSecsSinceEpoch() >= due);
        QCOMPARE(library.recentlyDeleted().size(), 1);
        QVERIFY(!deleted(library, later->id).isEmpty());
        QCOMPARE(storedRows(), 1);
    }
};

QTEST_GUILESS_MAIN(NotepaddTrashTest)
#include "notepadd_trash_test.moc"
