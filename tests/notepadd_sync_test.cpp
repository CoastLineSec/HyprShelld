#include "notepadd/editor_tabs.h"
#include "notepadd/scratch_pad.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <sqlite3.h>

using namespace HyprShelld;

namespace {
const QString account = "f1b3aa49-b569-480c-99a5-eb5a73eaafbb";
const QString key = "0dd9b197-d1a6-42c7-a1b1-b0de1e0a05eb";
const QJsonArray enabled{QJsonObject{{"id",account},{"label","Work"},{"generation",key}}};

QJsonObject list(const QString &tag = {})
{
    QJsonArray rows;
    if (!tag.isEmpty())
        rows.append(QJsonObject{{"id","125"},{"etag",tag}});
    return {{"notes", rows}};
}

QJsonObject note(const QString &tag, const QString &body, bool locked = false)
{
    return {{"note", QJsonObject{{"id","125"},{"etag",tag},{"title","Trip"},{"favorite",false},
                                 {"readonly",locked},{"content",body}}}};
}

QString firstId(NoteLibrary *library)
{
    return library->data(library->index(0),library->roleNames().key("noteId")).toString();
}
}

class NotepaddSyncTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    std::unique_ptr<EditorTabs> tabs;
    NoteLibrary *library;
    NoteSync *sync;
    std::unique_ptr<QSignalSpy> requests;

    void restart()
    {
        tabs.reset();
        tabs = std::make_unique<EditorTabs>();
        tabs->startRecovery();
        library = tabs->library();
        sync = tabs->noteSync();
        requests = std::make_unique<QSignalSpy>(sync, &NoteSync::requested);
        sync->start();
    }

    QJsonObject request()
    {
        return requests->isEmpty() ? QJsonObject{} :
            QJsonDocument::fromJson(requests->first().at(3).toByteArray()).object();
    }

    void reply(const QString &op, const QJsonObject &data, const QString &owner = account,
               const QString &generation = key)
    {
        QCOMPARE(requests->size(), 1);
        QCOMPARE(request()["op"].toString(), op);
        const auto call = requests->takeFirst();
        QCOMPARE(call.at(1).toString(), owner);
        QCOMPARE(call.at(2).toString(), generation);
        sync->complete(call.at(0).toULongLong(), QJsonDocument(data).toJson());
    }

    void accounts(const QJsonArray &rows = enabled)
    {
        if (!sync->busy())
            sync->sync();
        QCOMPARE(requests->size(), 1);
        const auto call = requests->takeFirst();
        QVERIFY(call.at(1).toString().isEmpty());
        sync->complete(call.at(0).toULongLong(), QJsonDocument(rows).toJson());
    }

    void import(bool locked = false)
    {
        accounts();
        reply("list", list("first"));
        reply("get", note("first", "initial", locked));
        QVERIFY(!sync->busy());
        QCOMPARE(library->count(), 0);
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(), 1);
        QVERIFY(tabs->openNote(firstId(library)));
        QCOMPARE(tabs->current()->text(), "initial");
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        for (const auto *name : {"XDG_DATA_HOME","XDG_STATE_HOME","HOME","XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        restart();
    }

    void cleanup() { tabs.reset(); }

    void migrateAndNeverUploadLocalNotes()
    {
        const auto dir = NoteLibrary::directoryPath();
        QVERIFY(QDir().mkpath(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        sqlite3 *db = nullptr;
        const auto path = dir + "/notes.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, R"SQL(
            CREATE TABLE notes(id TEXT PRIMARY KEY,title TEXT,preview TEXT,revision TEXT,pinned INTEGER,updated INTEGER,body TEXT) STRICT;
            INSERT INTO notes VALUES('3fbb370f-a447-497e-81db-a487ba844dc6','Private','old',
                '00cd212c-688c-41d3-b3f0-62363d4bb9d3',1,456,'old');
        )SQL", nullptr,nullptr,nullptr), SQLITE_OK);
        sqlite3_close(db);
        QVERIFY(QFile::setPermissions(path,QFile::ReadOwner | QFile::WriteOwner));
        accounts();
        reply("list",list());
        QCOMPARE(library->count(),1);
        QVERIFY(tabs->openNote(firstId(library)));
        QCOMPARE(tabs->current()->text(),"old");
        QVERIFY(tabs->current()->savedNote().pinned);
        tabs->openScratchPad();
        tabs->current()->setText("private");
        QVERIFY(tabs->flushScratchPad());
        auto *pad = qobject_cast<ScratchPad *>(tabs->current()->pad());
        QVERIFY(!tabs->saveToNotes("Pad", pad->revision(), key));
        QCOMPARE(pad->text(),"private");
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),0);
        accounts();
        reply("list",list());
        QVERIFY(requests->isEmpty());
    }

    void independentAccountsWithSameRemoteId()
    {
        const QString other = "45fe676a-790e-4e42-9727-0b409e57c31c";
        const QString personal = "4feab41b-c51c-4483-b456-451aa2e4bf79";
        const QJsonObject row{{"id", other}, {"label", "Personal"}, {"generation", personal}};
        const QJsonArray both{row, enabled.first()};
        accounts(both);
        reply("list", list("first"));
        reply("get", note("first", "work"));
        reply("list", list("first"), other, personal);
        reply("get", note("first", "home"), other, personal);
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(), 1);
        const auto work = firstId(library);
        QCOMPARE(library->read(work)->text, "work");
        QVERIFY(sync->select(personal));
        QCOMPARE(library->count(), 1);
        const auto homeId = firstId(library);
        QVERIFY(work != homeId);
        QVERIFY(tabs->openNote(homeId));
        QCOMPARE(tabs->current()->text(), "home");
        tabs->current()->setText("edited at home");
        QVERIFY(tabs->flushNotes());
        restart();
        accounts(both);
        reply("list", {{"error", "unavailable"}});
        reply("list", list("first"), other, personal);
        QCOMPARE(request()["content"].toString(), "edited at home");
        reply("update", note("second", "edited at home"), other, personal);
        QCOMPARE(library->read(work)->text, "work");
        QCOMPARE(library->read(homeId)->etag, "second");
        QVERIFY(requests->isEmpty());
    }

    void newGrantNeverInheritsPendingChanges()
    {
        import();
        tabs->current()->setText("pending");
        QVERIFY(tabs->flushNotes());
        const QString fresh = "184eacf3-44c8-45d7-b5bc-952b42cd6801";
        accounts({QJsonObject{{"id", account}, {"label", "Work"}, {"generation", fresh}}});
        reply("list", list("first"), account, fresh);
        reply("get", note("first", "initial"), account, fresh);
        QVERIFY(requests->isEmpty());
        QCOMPARE(tabs->current()->text(), "pending");
        QVERIFY(sync->select(fresh));
        QCOMPARE(library->count(), 1);
        QCOMPARE(library->read(firstId(library))->text, "initial");
        QVERIFY(sync->detach(key, false));
        QCOMPARE(tabs->current()->collection(), "");
        QCOMPARE(tabs->current()->text(), "pending");
    }

    void offlineEditsAndLateAck()
    {
        import();
        const auto id = tabs->current()->noteId();
        tabs->current()->setText("edited");
        QVERIFY(tabs->flushNotes());
        restart();
        accounts();
        reply("list",list("first"));
        QCOMPARE(request()["content"].toString(), "edited");
        QCOMPARE(request()["etag"].toString(), "first");
        QVERIFY(tabs->openNote(id));
        tabs->current()->setText("edited again");
        reply("update",note("second","edited"));
        QCOMPARE(tabs->current()->text(),"edited again");
        QCOMPARE(tabs->current()->syncState(),"queued");
        accounts();
        reply("list",list("second"));
        QCOMPARE(request()["etag"].toString(), "second");
        reply("update",note("third","edited again"));
        QCOMPARE(tabs->current()->syncState(),QString{});
        accounts();
        reply("list",list("fourth"));
        reply("get",note("fourth","remote edit"));
        QCOMPARE(tabs->current()->text(),"remote edit");
        QCOMPARE(tabs->current()->noteId(),id);
    }

    void conflictAndRemoteDelete()
    {
        import();
        tabs->current()->setText("keep me");
        QVERIFY(tabs->flushNotes());
        accounts();
        reply("list",list("first"));
        reply("update",{{"error","conflict"}});
        accounts();
        reply("list",list("second"));
        reply("get",note("second","other device"));
        QCOMPARE(tabs->current()->text(),"keep me");
        QVERIFY(tabs->current()->collection().isEmpty());
        QVERIFY(!sync->notice().isEmpty());
        QCOMPARE(library->count(),1);
        const auto id = firstId(library);
        QCOMPARE(library->read(id)->text,"other device");
        accounts();
        reply("list",list());
        reply("get",{{"error","unavailable"}});
        QCOMPARE(library->count(),1);
        accounts();
        reply("list",list());
        reply("get",{{"error","missing"}});
        QCOMPARE(library->count(),0);
        QVERIFY(sync->select({}));
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(firstId(library))->text,"keep me");
    }

    void pendingDeleteAndReadOnly()
    {
        import(true);
        const auto id = tabs->current()->noteId();
        QVERIFY(tabs->current()->lockedNote());
        tabs->current()->setText("forbidden");
        QCOMPARE(tabs->current()->text(),"initial");
        QVERIFY(!tabs->deleteNote(id, tabs->current()->savedNote().revision));
        accounts();
        reply("list",list("second"));
        reply("get",note("second","writable"));
        QVERIFY(!tabs->current()->lockedNote());
        QVERIFY(tabs->deleteNote(id, tabs->current()->savedNote().revision));
        QCOMPARE(library->count(),0);
        restart();
        accounts();
        reply("list",list("second"));
        QCOMPARE(request()["etag"].toString(),"second");
        reply("delete",{{"deleted", true}});
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),0);
        accounts();
        reply("list",list());
        QVERIFY(requests->isEmpty());
    }

    void deleteDuringUploadUsesNewRevision()
    {
        import();
        tabs->current()->setText("edit");
        QVERIFY(tabs->flushNotes());
        accounts();
        reply("list",list("first"));
        const auto id = tabs->current()->noteId();
        QVERIFY(tabs->deleteNote(id, tabs->current()->savedNote().revision));
        reply("update",note("second","edit"));
        QCOMPARE(library->count(),0);
        QVERIFY(!tabs->openNote(id));
        accounts();
        reply("list",list("second"));
        QCOMPARE(request()["etag"].toString(),"second");
        reply("delete",{{"deleted", true}});
        QCOMPARE(library->count(),0);
    }

    void refusedDeletionDoesNotRetry()
    {
        import();
        const auto id = tabs->current()->noteId();
        QVERIFY(tabs->deleteNote(id, tabs->current()->savedNote().revision));
        accounts();
        reply("list",list("first"));
        reply("delete",{{"error","readonly"}});
        QCOMPARE(library->count(),1);
        reply("get",note("first","initial",true));
        QVERIFY(library->read(id)->readOnly);
        accounts();
        reply("list",list("first"));
        QVERIFY(requests->isEmpty());
    }

    void uncertainCreateIsNeverReplayed()
    {
        accounts();
        reply("list",list());
        QVERIFY(tabs->createNote("Trip",key));
        const auto id = tabs->current()->noteId();
        tabs->current()->setText("new");
        QVERIFY(tabs->flushNotes());
        accounts();
        reply("list",list());
        QCOMPARE(request()["op"].toString(),"create");
        restart();
        accounts();
        reply("list",list("first"));
        reply("get",note("first","new"));
        QVERIFY(!sync->busy());
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),2);
        const auto pending = library->read(id);
        QVERIFY(pending);
        QCOMPARE(pending->state,"uncertain");
        QVERIFY(sync->keepUncertain(id,pending->revision));
        QCOMPARE(library->count(),1);
        accounts();
        reply("list",list("first"));
        QVERIFY(requests->isEmpty());
        QVERIFY(sync->select({}));
        QCOMPARE(library->count(),1);
    }

    void uploadedCopyAndPreflightRetry()
    {
        accounts();
        reply("list",list());
        QVERIFY(tabs->createNote("Private"));
        tabs->current()->setText("copied");
        QVERIFY(tabs->flushNotes());
        QVERIFY(tabs->saveToNotes("Trip",{},key));
        QCOMPARE(tabs->rowCount(),2);
        const auto id = tabs->current()->noteId();
        accounts();
        reply("list",list());
        reply("create",{{"error","unavailable"}});
        QCOMPARE(tabs->current()->syncState(),"queued");
        accounts();
        reply("list",list());
        reply("create",{{"error","denied"}});
        QCOMPARE(tabs->current()->syncState(),"queued");
        accounts();
        reply("list",list());
        reply("create",note("first","copied"));
        QCOMPARE(tabs->current()->noteId(),id);
        QCOMPARE(tabs->current()->savedNote().remote,"125");
        QCOMPARE(tabs->current()->syncState(),"");
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(firstId(library))->title,"Private");
    }

    void revokedAccessAndRetention()
    {
        import();
        tabs->current()->setText("offline");
        QVERIFY(tabs->flushNotes());
        accounts();
        reply("list",list("first"));
        const auto late = requests->takeFirst();
        sync->invalidate();
        sync->complete(late.at(0).toULongLong(), QJsonDocument(note("stale","wrong")).toJson());
        QCOMPARE(tabs->current()->text(),"offline");
        accounts({});
        QCOMPARE(sync->collections().size(),2);
        QVERIFY(sync->collections().last().toMap().value("disconnected").toBool());
        QVERIFY(sync->detach(key,false));
        QCOMPARE(tabs->current()->text(),"offline");
        QCOMPARE(tabs->current()->collection(),"");
        QCOMPARE(sync->collections().size(),1);
        QCOMPARE(library->count(),1);
        QVERIFY(requests->isEmpty());
    }

    void removeCopiesOnlyWhenDisconnected()
    {
        import();
        QVERIFY(!sync->detach(key,true));
        sync->sync();
        sync->complete(requests->takeFirst().at(0).toULongLong(),{});
        QVERIFY(!sync->detach(key,true));
        accounts({});
        QVERIFY(sync->detach(key,true));
        QVERIFY(tabs->current()->noteId().isEmpty());
        QCOMPARE(sync->collections().size(),1);
        QCOMPARE(library->count(),0);
        QVERIFY(requests->isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotepaddSyncTest)
#include "notepadd_sync_test.moc"
