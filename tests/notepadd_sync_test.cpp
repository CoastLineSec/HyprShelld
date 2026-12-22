#include "accountsd/fastmail_note_mime.h"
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

const QString fastId = "e87dbc0a-422b-4a2d-b346-00588370df0d";
const QJsonArray fastAccounts{QJsonObject{{"id",account},{"label","Fastmail"},{"generation",key},{"provider","fastmail"}}};
const QByteArray source = QByteArray("Content-Type: multipart/related\r\n\r\n") + QByteArray("ABC\0DEF", 7);

QJsonObject inventory(const QString &tag, const QString &id = fastId)
{
    return {{"notes",QJsonArray{QJsonObject{{"id",id},{"etag",tag}}}}};
}

QJsonObject message(const QString &tag, const QString &text, const QByteArray &raw = source, const QString &id = fastId)
{
    return {{"note",QJsonObject{{"id",id},{"etag",tag},{"title","Trip"},{"favorite",false},
        {"readonly",false},{"content",text},{"images",1},{"html",true},
        {"original",QString::fromLatin1(raw.toBase64())}}}};
}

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

    QVariant field(const char *role, int row = 0) const
    {
        return library->data(library->index(row), library->roleNames().key(role, -1));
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

    void syncElsewhere(const QJsonArray &accounts, const QJsonObject &listing, const QJsonObject &newer)
    {
        EditorTabs second;
        auto *client = second.noteSync();
        QSignalSpy calls(client, &NoteSync::requested);
        client->start();
        const auto answer = [&](const QString &op, const QJsonDocument &response) {
            QCOMPARE(calls.size(), 1);
            const auto call = calls.takeFirst();
            QCOMPARE(QJsonDocument::fromJson(call.at(3).toByteArray()).object()["op"].toString(), op);
            client->complete(call.at(0).toULongLong(), response.toJson());
        };
        answer({}, QJsonDocument(accounts));
        answer("list", QJsonDocument(listing));
        answer("get", QJsonDocument(newer));
        QVERIFY(!client->busy() && calls.isEmpty());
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

    void loadFastmail(const QByteArray &raw = source)
    {
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QCOMPARE(request()["etag"].toString(),"41:1");
        reply("get",message("41:1","Starting text",raw));
        QVERIFY(!sync->busy());
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),1);
        QVERIFY(tabs->openNote(firstId(library)));
        QCOMPARE(tabs->current()->originalImages(),1);
        QCOMPARE(tabs->current()->text(),"Starting text");
    }

    void verifyOriginal(const QString &id, const QByteArray &expected)
    {
        const auto stored = library->read(id);
        QVERIFY(stored);
        const auto path = QUrl::fromLocalFile(home.filePath(QUuid::createUuid().toString()+".eml"));
        QVERIFY(!library->exportOriginal(id,"stale",path));
        QVERIFY(library->exportOriginal(id,stored->revision,path));
        QVERIFY(!library->exportOriginal(id,stored->revision,path));
        QFile file(path.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(),expected);
        QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QString::fromLatin1(QTest::currentTestFunction()) + "-"
                                        + QString::fromLatin1(QTest::currentDataTag()));
        for (const auto *name : {"XDG_DATA_HOME","XDG_STATE_HOME","HOME","XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        restart();
    }

    void cleanup() { tabs.reset(); }

    void labelsAreLocalToEachAccount()
    {
        const QString other = "45fe676a-790e-4e42-9727-0b409e57c31c";
        const QString personal = "4feab41b-c51c-4483-b456-451aa2e4bf79";
        const QJsonArray both{enabled.first(), QJsonObject{{"id", other}, {"label", "Personal"},
                                                          {"generation", personal}}};
        accounts(both);
        reply("list", list("first"));
        reply("get", note("first", "work", true));
        reply("list", list("first"), other, personal);
        reply("get", note("first", "home"), other, personal);
        QVERIFY(sync->select(key));
        const auto work = firstId(library);
        const auto revision = field("revision").toString();
        QVERIFY(field("lockedNote").toBool());
        QVERIFY(field("labelVersion").toString().isEmpty());
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        QVERIFY(library->changeLabel(false, {}, "Trips"));
        QVERIFY(library->organize(work, {}, "Trips", {"flight"}));
        const auto version = field("labelVersion").toString();
        QVERIFY(!version.isEmpty());
        QCOMPARE(field("revision").toString(), revision);
        QVERIFY(library->setView("Trips", "flight", false, "title-desc"));
        QCOMPARE(firstId(library), work);

        // Both accounts used note 125. Neither labels nor filters cross collections.
        QVERIFY(sync->select(personal));
        const auto homeId = firstId(library);
        QVERIFY(!homeId.isEmpty() && homeId != work);
        QVERIFY(library->folders().isEmpty());
        QVERIFY(library->tags().isEmpty());
        QVERIFY(library->folderFilter().isEmpty());
        QVERIFY(library->tagFilter().isEmpty());
        QVERIFY(library->changeLabel(false, {}, "Trips"));
        QVERIFY(library->organize(homeId, {}, "Trips", {"flight"}));
        QVERIFY(library->changeLabel(false, "Trips", "Holidays"));
        QVERIFY(library->changeLabel(true, "flight", "tickets"));
        QCOMPARE(field("folderName").toString(), "Holidays");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"tickets"});
        QVERIFY(sync->select(key));
        QCOMPARE(library->folders(), QStringList{"Trips"});
        QCOMPARE(library->tags(), QStringList{"flight"});
        QCOMPARE(field("labelVersion").toString(), version);
        QCOMPARE(field("revision").toString(), revision);
        QVERIFY(pending.isEmpty());
        accounts(both);
        reply("list", list("first"));
        reply("list", list("first"), other, personal);
        QVERIFY(requests->isEmpty());
    }

    void labelEditDuringUploadSurvivesAcknowledgement()
    {
        import();
        const auto id = firstId(library);
        QVERIFY(library->changeLabel(false, {}, "Receipts"));
        QVERIFY(library->organize(id, {}, "Receipts", {"pending"}));
        const auto version = field("labelVersion").toString();
        QVERIFY(!version.isEmpty());
        tabs->current()->setText("Paid");
        QVERIFY(tabs->flushNotes());
        const auto revision = tabs->current()->noteRevision();
        accounts();
        reply("list", list("first"));
        const QJsonObject update{{"op", "update"}, {"id", "125"}, {"etag", "first"},
                                 {"title", "Trip"}, {"content", "Paid"}, {"favorite", false}};
        QCOMPARE(request(), update);
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        QVERIFY(library->organize(id, version, "Receipts", {"private"}));
        const auto changed = field("labelVersion").toString();
        QVERIFY(!changed.isEmpty() && changed != version);
        QCOMPARE(field("revision").toString(), revision);
        reply("update", note("second", "Paid"));
        QVERIFY(tabs->current()->syncState().isEmpty());
        QCOMPARE(field("labelVersion").toString(), changed);
        QCOMPARE(field("noteTags").toStringList(), QStringList{"private"});

        QVERIFY(library->setView("Receipts", "private", false, "oldest"));
        accounts();
        reply("list", list("third"));
        QCOMPARE(request(), (QJsonObject{{"op", "get"}, {"id", "125"}}));
        reply("get", note("third", "Paid on another device"));
        QCOMPARE(firstId(library), id);
        QCOMPARE(tabs->current()->text(), "Paid on another device");
        QCOMPARE(field("labelVersion").toString(), changed);
        QVERIFY(pending.isEmpty());
        QVERIFY(requests->isEmpty());

        restart();
        accounts();
        reply("list", list("third"));
        QVERIFY(sync->select(key));
        QCOMPARE(library->sortOrder(), "oldest");
        QVERIFY(library->folderFilter().isEmpty() && library->tagFilter().isEmpty());
        QCOMPARE(field("folderName").toString(), "Receipts");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"private"});
        QVERIFY(requests->isEmpty());
    }

    void conflictKeepsLabelsWithTheOriginalLocalId()
    {
        import();
        const auto id = firstId(library);
        QVERIFY(library->changeLabel(false, {}, "Work"));
        QVERIFY(library->organize(id, {}, "Work", {"draft"}));
        tabs->current()->setText("offline");
        QVERIFY(tabs->flushNotes());
        accounts();
        reply("list", list("second"));
        reply("get", note("second", "remote"));
        QCOMPARE(library->count(), 1);
        QVERIFY(firstId(library) != id);
        QVERIFY(field("folderName").toString().isEmpty());
        QVERIFY(field("noteTags").toStringList().isEmpty());
        QVERIFY(field("labelVersion").toString().isEmpty());
        QVERIFY(library->tags().isEmpty());
        QVERIFY(sync->select({}));
        QVERIFY(library->setView("Work", "draft", false, "recent"));
        QCOMPARE(firstId(library), id);
        QCOMPARE(tabs->current()->text(), "offline");
        QCOMPARE(field("folderName").toString(), "Work");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"draft"});
        QVERIFY(requests->isEmpty());
    }

    void syncRespectsTheActiveFilterAndPinnedOrder()
    {
        import();
        const auto trip = firstId(library);
        QVERIFY(library->organize(trip, {}, {}, {"work"}));
        QVERIFY(library->setView({}, "work", false, "title"));
        const auto refresh = [&](const QString &tag, bool pinned) {
            const QJsonArray rows{list("first")["notes"].toArray().first(),
                                  QJsonObject{{"id", "126"}, {"etag", tag}}};
            auto agenda = note(tag, "Meeting")["note"].toObject();
            agenda["id"] = "126";
            agenda["title"] = "Agenda";
            agenda["favorite"] = pinned;
            accounts();
            reply("list", {{"notes", rows}});
            QCOMPARE(request()["id"].toString(), "126");
            reply("get", {{"note", agenda}});
            QVERIFY(requests->isEmpty());
        };
        refresh("v1", false);
        // Receiving a new account note in a filtered view must not assign that tag to it.
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), trip);
        QVERIFY(library->setView({}, {}, false, "title"));
        QCOMPARE(library->count(), 2);
        QCOMPARE(field("title").toString(), "Agenda");
        QVERIFY(field("noteTags").toStringList().isEmpty());
        QVERIFY(library->setView({}, {}, false, "title-desc"));
        QCOMPARE(firstId(library), trip);
        refresh("v2", true);
        QCOMPARE(field("title").toString(), "Agenda");
        QVERIFY(field("pinned").toBool());
        refresh("v3", false);
        QCOMPARE(firstId(library), trip);
    }

    void pictureFilterIncludesRetainedFastmailImagesOnly()
    {
        loadFastmail();
        const auto photo = firstId(library);
        const QString other = "ba295dec-f8d0-41f1-8c82-19d6b7b03d20";
        const auto rows = QJsonArray{inventory("41:1")["notes"].toArray().first(),
                                     inventory("41:2", other)["notes"].toArray().first()};
        auto plain = message("41:2", "No images", "text-only MIME", other)["note"].toObject();
        plain["title"] = "Agenda";
        plain["images"] = 0;
        accounts(fastAccounts);
        reply("list", {{"notes", rows}});
        reply("get", {{"note", plain}});
        QVERIFY(library->setView({}, {}, false, "title"));
        QCOMPARE(library->count(), 2);
        const auto agenda = firstId(library);
        QVERIFY(agenda != photo);
        QVERIFY(field("hasOriginal").toBool());
        QCOMPARE(field("pictureCount").toInt(), 0);
        QCOMPARE(field("pictureCount", 1).toInt(), 1);
        QCOMPARE(field("localImageCount", 1).toInt(), 0);
        QVERIFY(library->setView({}, {}, true, "title-desc"));
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), photo);
        QVERIFY(library->changeLabel(false, {}, "Trips"));
        QVERIFY(library->organize(photo, {}, "Trips", {"photos"}));
        QVERIFY(library->setView("Trips", "photos", true, "title-desc"));
        QCOMPARE(firstId(library), photo);

        accounts({});
        QVERIFY(sync->detach(key, false));
        QVERIFY(library->collection().isEmpty());
        QVERIFY(!library->picturesOnly());
        QVERIFY(library->folderFilter().isEmpty() && library->tagFilter().isEmpty());
        QCOMPARE(library->count(), 2);
        QVERIFY(library->setView({}, {}, true, "recent"));
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), photo);
        QCOMPARE(field("pictureCount").toInt(), 1);
        QCOMPARE(field("folderName").toString(), "Trips");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"photos"});
        verifyOriginal(photo, source);
        verifyOriginal(agenda, "text-only MIME");
        QVERIFY(requests->isEmpty());
    }

    void fastmailAccountDraftStaysOutOfRecentlyDeleted()
    {
        loadFastmail();
        const auto original = firstId(library);
        const auto revision = tabs->current()->noteRevision();
        QVERIFY(tabs->createNote("Unpublished", key));
        const auto draft = tabs->current()->savedNote();
        QCOMPARE(draft.collection, key);
        QVERIFY(draft.remote.isEmpty());

        // The sidebar can switch collections while an account tab is open.
        QVERIFY(sync->select({}));
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        QVERIFY(tabs->deleteNote(draft.id, draft.revision));
        QVERIFY(!library->read(draft.id));
        QVERIFY(library->recentlyDeleted().isEmpty());
        QVERIFY(!library->restoreNote(original, revision));
        QVERIFY(!library->deleteForever(original, revision));
        QVERIFY(pending.isEmpty());
        QVERIFY(requests->isEmpty());
        accounts(fastAccounts);
        reply("list", inventory("41:1"));
        QVERIFY(requests->isEmpty());
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), original);
        verifyOriginal(original, source);
    }

    void historyStartsOnlyAfterKeepingALocalCopy()
    {
        loadFastmail();
        const auto id = firstId(library);
        auto *history = tabs->history();
        tabs->current()->setText("Account edit");
        QVERIFY(tabs->flushNotes());
        QVERIFY(!history->open());
        QVERIFY(history->entries().isEmpty());
        accounts({});
        QVERIFY(sync->detach(key, false));
        QVERIFY(history->open());
        QVERIFY(history->entries().isEmpty());
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        tabs->current()->setText("Local edit");
        QVERIFY(history->open());
        QCOMPARE(history->entries().size(), 1);
        QVERIFY(history->restore());
        QCOMPARE(tabs->current()->text(), "Account edit");
        verifyOriginal(id, source);
        QVERIFY(history->open());
        QVERIFY(history->restore());
        QCOMPARE(tabs->current()->text(), "Local edit");
        verifyOriginal(id, source);
        QVERIFY(pending.isEmpty());
        QVERIFY(requests->isEmpty());
    }

    void retainedFastmailOriginalRestoresIndependentlyOfAccount()
    {
        loadFastmail();
        const auto id = firstId(library);
        QVERIFY(library->organize(id, {}, "Trips", {"photos"}));
        tabs->current()->setText("Local edits");
        QVERIFY(tabs->flushNotes());
        accounts({});
        QVERIFY(sync->detach(key, false));
        QVERIFY(tabs->current()->collection().isEmpty());
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        QVERIFY(tabs->deleteNote(id, tabs->current()->noteRevision()));
        QCOMPARE(library->count(), 0);
        const auto deleted = library->recentlyDeleted();
        QCOMPARE(deleted.size(), 1);
        const auto item = deleted.first().toMap();
        QCOMPARE(item.value("noteId").toString(), id);
        QCOMPARE(item.value("pictureCount").toInt(), 1);
        QCOMPARE(item.value("folderName").toString(), "Trips");
        QCOMPARE(item.value("noteTags").toStringList(), QStringList{"photos"});
        const auto revision = item.value("revision").toString();
        QVERIFY(!revision.isEmpty());
        QVERIFY(!tabs->openNote(id));
        QVERIFY(library->originalMessage(id, revision).isEmpty());
        QVERIFY(pending.isEmpty());
        QVERIFY(requests->isEmpty());

        // Reconnecting the same mailbox must import a separate account record.
        restart();
        accounts(fastAccounts);
        reply("list", inventory("41:2"));
        reply("get", message("41:2", "New server version", "second original"));
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(), 1);
        const auto remote = firstId(library);
        QVERIFY(remote != id);
        QVERIFY(sync->select({}));
        QSignalSpy uploads(library, &NoteLibrary::pendingChange);
        QVERIFY(library->restoreNote(id, revision));
        QVERIFY(library->recentlyDeleted().isEmpty());
        QCOMPARE(firstId(library), id);
        const auto restored = library->read(id);
        QVERIFY(restored);
        QVERIFY(restored->collection.isEmpty() && restored->remote.isEmpty() && restored->state.isEmpty());
        QCOMPARE(restored->text, "Local edits");
        QCOMPARE(field("pictureCount").toInt(), 1);
        QCOMPARE(field("folderName").toString(), "Trips");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"photos"});
        verifyOriginal(id, source);
        verifyOriginal(remote, "second original");
        QVERIFY(uploads.isEmpty());
        QVERIFY(requests->isEmpty());
    }

    void backupIncludesOnlyActiveLocalCopiesAndPreservesOriginals()
    {
        const auto raw = Accounts::FastmailNoteMime::encode(fastId, "Trip", "Original itinerary");
        auto row = Accounts::FastmailNoteMime::decode(raw);
        QVERIFY(!row.isEmpty());
        row.insert("id", fastId);
        row.insert("etag", "41:1");
        row.insert("favorite", false);
        row.insert("readonly", false);
        row.insert("original", QString::fromLatin1(raw.toBase64()));
        accounts(fastAccounts);
        reply("list", inventory("41:1"));
        reply("get", {{"note", row}});
        QVERIFY(sync->select(key));
        const auto id = firstId(library);
        QVERIFY(tabs->openNote(id));
        accounts({});
        QVERIFY(sync->detach(key, false));
        tabs->current()->setText("Revised itinerary");
        QVERIFY(tabs->flushNotes());

        // The account copy, unpublished draft and deleted note must all stay out.
        accounts(fastAccounts);
        reply("list", inventory("41:1"));
        reply("get", {{"note", row}});
        QVERIFY(library->create("Unpublished", "Account only", key));
        const auto discarded = library->create("Discarded", "Deleted");
        QVERIFY(discarded && library->remove(discarded->id, discarded->revision));
        QSignalSpy pending(library, &NoteLibrary::pendingChange);
        auto *backup = tabs->backup();
        QVERIFY(backup->save(QUrl::fromLocalFile(home.path())));
        QTRY_VERIFY(!backup->busy());
        QVERIFY2(backup->error().isEmpty(), qPrintable(backup->error()));
        const auto file = QUrl::fromLocalFile(home.filePath(backup->filename()));
        QVERIFY(tabs->deleteNote(id, tabs->current()->noteRevision()));
        QVERIFY(backup->inspect(file));
        QTRY_VERIFY(!backup->busy());
        QVERIFY2(backup->error().isEmpty(), qPrintable(backup->error()));
        QCOMPARE(backup->entries().size(), 1);
        const auto entry = backup->entries().first().toMap();
        QCOMPARE(entry.value("id").toString(), id);
        QCOMPARE(entry.value("conflict").toString(), "deleted");
        QVERIFY(backup->restore({id}, false));
        QTRY_VERIFY(!backup->busy());
        QVERIFY2(backup->error().isEmpty(), qPrintable(backup->error()));
        QCOMPARE(library->recentlyDeleted().size(), 2);
        QCOMPARE(library->count(), 1);
        const auto restored = library->read(firstId(library));
        QVERIFY(restored && restored->id != id);
        QVERIFY(restored->collection.isEmpty() && restored->remote.isEmpty() && restored->state.isEmpty());
        QCOMPARE(restored->text, "Revised itinerary");
        verifyOriginal(restored->id, raw);
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(), 2);
        QVERIFY(pending.isEmpty());
        QVERIFY(requests->isEmpty());
    }

    void fastmailLocalDraftAndChangedSource()
    {
        const auto raw = source + QByteArray(5*1024*1024,'x');
        loadFastmail(raw);
        auto *doc = tabs->current();
        const auto id = doc->noteId();
        QVERIFY(!library->remove(id,doc->noteRevision()));
        QSignalSpy uploads(library,&NoteLibrary::pendingChange);
        doc->setText("Keep this version");
        QVERIFY(tabs->flushNotes());
        QVERIFY(uploads.isEmpty());
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QVERIFY(requests->isEmpty());
        restart();
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QVERIFY(sync->select(key));
        QVERIFY(tabs->openNote(id));
        QCOMPARE(tabs->current()->text(),"Keep this version");
        verifyOriginal(id,raw);
        QVERIFY(sync->publish(id,tabs->current()->noteRevision()));
        accounts(fastAccounts);
        reply("list",inventory("41:2"));
        reply("get",message("41:2","From iPhone","Other source"));
        QVERIFY(requests->isEmpty());
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(firstId(library))->text,"From iPhone");
        verifyOriginal(firstId(library),"Other source");
        QVERIFY(sync->select({}));
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(id)->text,"Keep this version");
        QVERIFY(library->read(id)->title.endsWith("(conflict)"));
        verifyOriginal(id,raw);
    }

    void fastmailExportRestrictionsAndRollback()
    {
        loadFastmail();
        const auto id = firstId(library);
        const auto revision = tabs->current()->noteRevision();
        const auto link = home.filePath("link");
        QVERIFY(QFile::link(home.path(), link));
        for (const auto &path : {link + "/linked.eml", NoteLibrary::directoryPath() + "/export.eml",
                                 home.filePath("note.txt")}) {
            QVERIFY(!library->exportOriginal(id,revision,QUrl::fromLocalFile(path)));
            QVERIFY(!QFile::exists(path));
        }
        tabs->current()->setText("Unsaved work");
        QVERIFY(tabs->flushNotes());
        sqlite3 *db = nullptr;
        const auto path = NoteLibrary::directoryPath() + "/notes.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db),SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "CREATE TRIGGER stop_fork BEFORE UPDATE OF id ON note_originals"
                                  " BEGIN SELECT RAISE(ABORT,'storage failure'); END",nullptr,nullptr,nullptr),SQLITE_OK);
        sqlite3_close(db);
        QVERIFY(sync->publish(id,tabs->current()->noteRevision()));
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QVERIFY(requests->isEmpty());
        restart();
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(id)->text,"Unsaved work");
        QCOMPARE(library->read(id)->state,"queued");
        verifyOriginal(id,source);
    }

    void fastmailPublishNewTextCopy()
    {
        loadFastmail();
        auto *doc = tabs->current();
        doc->setText("Edited");
        QVERIFY(sync->publish(doc->noteId(),doc->noteRevision()));
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        const auto copy = request()["uuid"].toString();
        QVERIFY(!QUuid(copy).isNull() && copy != fastId);
        QCOMPARE(request()["content"].toString(),"Edited");
        QVERIFY(!request().contains("original"));
        QVERIFY(!request().contains("id"));
        QCOMPARE(library->count(),2);
        const auto restored = firstId(library);
        QVERIFY(restored != doc->noteId());
        QCOMPARE(library->read(restored)->text,"Starting text");
        verifyOriginal(restored,source);
        reply("create",{{"created",true}});
        QCOMPARE(doc->syncState(),"uncertain");
        accounts(fastAccounts);
        const QJsonArray rows{inventory("41:1")["notes"].toArray().first(),
                              inventory("41:2",copy)["notes"].toArray().first()};
        reply("list",{{"notes",rows}});
        QCOMPARE(request()["id"].toString(),copy);
        reply("get",message("41:2","Edited","fresh",copy));
        QVERIFY(requests->isEmpty());
        QCOMPARE(library->count(),2);
        QCOMPARE(doc->savedNote().remote,copy);
        QVERIFY(doc->syncState().isEmpty());
        QVERIFY(!sync->publish(doc->noteId(),doc->noteRevision()));
        accounts(fastAccounts);
        reply("list",{{"notes",rows}});
        QVERIFY(requests->isEmpty());
        verifyOriginal(restored,source);
        verifyOriginal(doc->noteId(),"fresh");
    }

    void fastmailLostAcknowledgementAndNewerEdits()
    {
        accounts(fastAccounts);
        reply("list",list());
        QVERIFY(sync->select(key));
        QVERIFY(tabs->createNote("Trip",key));
        auto *doc = tabs->current();
        doc->setText("Published");
        const auto id = doc->noteId();
        QVERIFY(sync->publish(id,doc->noteRevision()));
        accounts(fastAccounts);
        reply("list",list());
        const auto copy = request()["uuid"].toString();
        QVERIFY(!QUuid(copy).isNull());
        doc->setText("Another change");
        QVERIFY(tabs->flushNotes());
        reply("create",{{"error","uncertain"}});
        restart();
        accounts(fastAccounts);
        reply("list",list());
        QVERIFY(requests->isEmpty());
        QCOMPARE(library->read(id)->state,"uncertain");
        QVERIFY(!sync->publish(id,library->read(id)->revision));
        accounts(fastAccounts);
        reply("list",inventory("7:5",copy));
        reply("get",message("7:5","Published","new",copy));
        QCOMPARE(library->read(id)->collection,QString{});
        QCOMPARE(library->read(id)->text,"Another change");
        QVERIFY(sync->select(key));
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(firstId(library))->text,"Published");
        QVERIFY(requests->isEmpty());
    }

    void fastmailNoSilentPublishOrDelete()
    {
        loadFastmail();
        auto *doc = tabs->current();
        const auto id = doc->noteId();
        doc->setText("New text");
        QVERIFY(sync->publish(id,doc->noteRevision()));
        accounts(fastAccounts);
        doc->setText("Changed while listing");
        QVERIFY(tabs->flushNotes());
        reply("list",inventory("41:1"));
        QVERIFY(requests->isEmpty());
        QVERIFY(sync->publish(id,doc->noteRevision()));
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        const auto restored = firstId(library);
        doc->setText("Typed while uploading");
        reply("create",{{"error","denied"}});
        QCOMPARE(doc->savedNote().remote,QString{});
        QCOMPARE(doc->savedNote().text,"Typed while uploading");
        QCOMPARE(doc->syncState(),"queued");
        accounts(fastAccounts);
        reply("list",inventory("41:1"));
        QVERIFY(requests->isEmpty());
        accounts(fastAccounts);
        reply("list",list());
        QCOMPARE(library->read(restored)->collection,QString{});
        QCOMPARE(doc->collection(),key);
        QCOMPARE(doc->text(),"Typed while uploading");
        verifyOriginal(restored,source);
    }

    void fastmailDuplicatesAndAccountBoundaries()
    {
        loadFastmail();
        const auto id = firstId(library);
        const auto extra = fastId + ":41:2";
        const QJsonArray rows{inventory("41:1")["notes"].toArray().first(),
                              inventory("41:2",extra)["notes"].toArray().first()};
        accounts(fastAccounts);
        reply("list",{{"notes",rows}});
        reply("get",message("41:2","Second","other",extra));
        QCOMPARE(library->count(),2);
        const auto second = firstId(library);
        accounts(fastAccounts);
        reply("list",inventory("41:2"));
        QVERIFY(requests->isEmpty());
        QCOMPARE(library->count(),1);
        QCOMPARE(library->read(id)->collection,QString{});
        verifyOriginal(id,source);
        verifyOriginal(second,"other");
        accounts();
        QVERIFY(requests->isEmpty()); // A generation cannot change providers.
        accounts(fastAccounts);
        reply("list",{{"notes",QJsonArray{inventory("41:2")["notes"].toArray().first(),
            inventory("41:3",fastId+":41:3")["notes"].toArray().first()}}});
        reply("get",message("41:4","Mismatched version","bad",fastId+":41:3"));
        QCOMPARE(library->count(),1);
        const auto revision = library->read(second)->revision;
        accounts({});
        QVERIFY(sync->detach(key,true));
        QVERIFY(!library->read(second));
        QVERIFY(!library->exportOriginal(second,revision,QUrl::fromLocalFile(home.filePath("removed.eml"))));
        verifyOriginal(id,source);
    }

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

    void delayedNextcloudReply_data()
    {
        QTest::addColumn<QString>("action");
        for (const auto name : {"get", "missing", "update", "delete"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void delayedNextcloudReply()
    {
        QFETCH(QString, action);
        import();
        const auto id = firstId(library);
        if (action == "update") {
            tabs->current()->setText("edited");
            QVERIFY(tabs->flushNotes());
        } else if (action == "delete") {
            QVERIFY(tabs->deleteNote(id, tabs->current()->noteRevision()));
        }
        accounts();
        reply("list", action == "missing" ? list() : list(action == "get" ? "second" : "first"));
        QCOMPARE(request()["op"].toString(), action == "missing" ? "get" : action);

        // A second session sharing the cache has already synced a later version.
        const QString body = action == "update" ? "edited" : "fresh";
        syncElsewhere(enabled, list("third"), note("third", body));
        const auto current = library->read(id);
        QVERIFY(current && current->etag == "third");
        if (action == "missing")
            reply("get", {{"error", "missing"}});
        else if (action == "delete")
            reply("delete", {{"deleted", true}});
        else
            reply(action, note("second", action == "update" ? body : "stale"));
        QVERIFY(!sync->busy() && requests->isEmpty());
        const auto after = library->read(id);
        QVERIFY(after);
        QCOMPARE(after->revision, current->revision);
        QCOMPARE(after->text, body);
        QCOMPARE(after->etag, "third");
        QVERIFY(after->state.isEmpty());
        QCOMPARE(sync->status(), "Up to date");
        if (action != "delete")
            QCOMPARE(tabs->current()->savedNote().etag, "third");
        accounts();
        reply("list", list("third"));
        QVERIFY(requests->isEmpty());
    }

    void delayedFastmailReply_data()
    {
        QTest::addColumn<bool>("missing");
        QTest::newRow("late inventory") << true;
        QTest::newRow("late message") << false;
    }

    void delayedFastmailReply()
    {
        QFETCH(bool, missing);
        loadFastmail();
        const auto id = firstId(library);
        accounts(fastAccounts);
        if (!missing)
            reply("list", inventory("41:2"));

        syncElsewhere(fastAccounts, inventory("41:3"), message("41:3", "New version", "New original"));
        if (missing)
            reply("list", list());
        else
            reply("get", message("41:2", "Old version", "Old original"));

        QVERIFY(!sync->busy() && requests->isEmpty());
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), id);
        QCOMPARE(tabs->current()->text(), "New version");
        QCOMPARE(tabs->current()->savedNote().etag, "41:3");
        QCOMPARE(tabs->current()->collection(), key);
        verifyOriginal(id, "New original");
        QVERIFY(sync->select({}));
        QCOMPARE(library->count(), 0);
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
        QVERIFY(library->recentlyDeleted().isEmpty());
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
        QVERIFY(sync->select({}));
        const auto pending = library->read(id);
        QVERIFY(pending);
        QCOMPARE(pending->state, "deleting");
        QVERIFY(library->recentlyDeleted().isEmpty());
        QVERIFY(!library->restoreNote(id, pending->revision));
        QVERIFY(!library->deleteForever(id, pending->revision));
        restart();
        accounts();
        reply("list",list("second"));
        QCOMPARE(request()["etag"].toString(),"second");
        reply("delete",{{"deleted", true}});
        QVERIFY(library->recentlyDeleted().isEmpty());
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

    void changedRemoteNoteRestoresLabelsAfterPendingDeletion()
    {
        import();
        const auto id = firstId(library);
        QVERIFY(library->changeLabel(false, {}, "Trips"));
        QVERIFY(library->organize(id, {}, "Trips", {"flight"}));
        const auto version = field("labelVersion").toString();
        QVERIFY(!version.isEmpty());
        QVERIFY(library->setView("Trips", {}, false, "title"));
        QVERIFY(tabs->deleteNote(id, tabs->current()->noteRevision()));
        QCOMPARE(library->count(), 0);
        QVERIFY(library->tags().isEmpty());

        accounts();
        reply("list", list("second"));
        reply("get", note("second", "Changed elsewhere"));
        QCOMPARE(library->folderFilter(), "Trips");
        QCOMPARE(library->count(), 1);
        QCOMPARE(firstId(library), id);
        QCOMPARE(field("folderName").toString(), "Trips");
        QCOMPARE(field("noteTags").toStringList(), QStringList{"flight"});
        QCOMPARE(field("labelVersion").toString(), version);
        QCOMPARE(library->tags(), QStringList{"flight"});
        QVERIFY(requests->isEmpty());
    }

    void refusedDeletionDoesNotRetry()
    {
        import();
        const auto id = tabs->current()->noteId();
        QVERIFY(library->organize(id, {}, {}, {"flight"}));
        QVERIFY(tabs->deleteNote(id, tabs->current()->savedNote().revision));
        QVERIFY(library->tags().isEmpty());
        accounts();
        reply("list",list("first"));
        reply("delete",{{"error","readonly"}});
        QCOMPARE(library->count(),1);
        QCOMPARE(library->tags(), QStringList{"flight"});
        QCOMPARE(field("noteTags").toStringList(), QStringList{"flight"});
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
