#include "notepadd/editor_tabs.h"
#include "notepadd/note_storage.h"

#include <QDir>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class NotepaddHistoryTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    static int execute(const char *sql)
    {
        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        const auto path = QFile::encodeName(NoteLibrary::directoryPath() + "/notes.sqlite3");
        const int status = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, nullptr);
        return status == SQLITE_OK ? sqlite3_exec(db, sql, nullptr, nullptr, nullptr) : status;
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
    }

    void longAutosavesKeepOtherNotes()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        const auto other = tabs.library()->create("Small", "Preexisting");
        QVERIFY(other && tabs.openNote(other->id));
        tabs.current()->setText("Small edit");
        QVERIFY(tabs.flushNotes());
        QString text(2 * 1024 * 1024, 'x');
        const auto big = tabs.library()->create("Large", text);
        QVERIFY(big && tabs.openNote(big->id));
        for (int i = 0; i < 80; ++i) {
            text[i] = 'a';
            tabs.current()->setText(text);
            QVERIFY(tabs.flushRecovery());
        }
        QVERIFY(tabs.openNote(other->id));
        QVERIFY(tabs.history()->open());
        QCOMPARE(tabs.history()->entries().size(), 1);
        QCOMPARE(tabs.history()->entries().first().toMap().value("revision"), other->revision);
    }

    void typingPreservesSessionAndSaveBoundaries()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto &history = *tabs.history();
        const auto first = tabs.library()->create("Typing", "Before");
        QVERIFY(first && tabs.openNote(first->id));
        auto *doc = tabs.current();
        for (int i = 0; i < 200; ++i) {
            if (i == 100)
                QCOMPARE(execute("UPDATE note_versions SET saved_at=saved_at-301000"), SQLITE_OK);
            doc->setText(doc->text() + "x");
            QVERIFY(tabs.flushRecovery());
        }
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 2);
        QCOMPARE(history.entries().last().toMap().value("revision"), first->revision);
        const auto mark = doc->savedNote().revision;
        QVERIFY(tabs.flushNotes());
        doc->setText(doc->text() + "!");
        QVERIFY(tabs.flushRecovery());
        QVERIFY(history.open());
        QCOMPARE(history.entries().first().toMap().value("revision"), mark);
        for (int i = 0; i < 10; ++i) {
            doc->setText(doc->text() + "z");
            QVERIFY(tabs.flushNotes());
            doc->setText(doc->text() + "x");
            QVERIFY(tabs.flushRecovery());
        }
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 13);
    }

    void typingProtectsRemovedText()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto &history = *tabs.history();
        const QString original(1500, 'a');
        const auto first = tabs.library()->create("Deletion", original);
        QVERIFY(first && tabs.openNote(first->id));
        auto *doc = tabs.current();
        for (int i = 0; i < 15; ++i) {
            doc->setText(doc->text().chopped(40));
            QVERIFY(tabs.flushRecovery());
        }
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 1);
        const auto paragraph = QString("word ").repeated(60);
        doc->setText(doc->text() + paragraph);
        QVERIFY(tabs.flushRecovery());
        const auto full = doc->savedNote().revision;
        doc->setText({});
        QVERIFY(tabs.flushRecovery());
        QVERIFY(history.open());
        QCOMPARE(history.entries().first().toMap().value("revision"), full);
        doc->setText(original + paragraph);
        QVERIFY(tabs.flushRecovery());
        for (int i = 0; i < 60; ++i) {
            doc->setText(doc->text().chopped(5));
            QVERIFY(tabs.flushRecovery());
        }
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 5);
    }

    void resumedTypingStoresTheOtherTabsText()
    {
        EditorTabs first;
        QVERIFY(first.library()->open());
        const auto note = first.library()->create("Shared", "Before");
        QVERIFY(note && first.openNote(note->id));
        first.current()->setText("Previous session");
        QVERIFY(first.flushRecovery());
        const auto previous = first.current()->savedNote().revision;
        EditorTabs second;
        QVERIFY(second.library()->open());
        QVERIFY(second.openNote(note->id));
        second.current()->setText("Previous session!");
        QVERIFY(second.flushRecovery());
        QVERIFY(second.history()->open());
        QCOMPARE(second.history()->entries().first().toMap().value("revision"), previous);
        first.current()->setText("Unsaved stale text");
        QVERIFY(!first.flushRecovery());
        QVERIFY(first.current()->modified());
        QCOMPARE(first.current()->text(), "Unsaved stale text");
    }

    void typingChecksClockRetentionAndFailedWrites()
    {
        EditorTabs tabs;
        QVERIFY(tabs.library()->open());
        auto &history = *tabs.history();
        const auto first = tabs.library()->create("Clock", "Old");
        QVERIFY(first && tabs.openNote(first->id));
        auto *doc = tabs.current();
        doc->setText(QString(400, 'y'));
        QVERIFY(tabs.flushRecovery());
        QCOMPARE(execute("UPDATE note_versions SET saved_at=saved_at+86400000"), SQLITE_OK);
        doc->setText(doc->text().chopped(1));
        QVERIFY(tabs.flushRecovery());
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 2);
        QVERIFY(history.configure(false, 30, 128, 100));
        QVERIFY(history.configure(true, 30, 128, 100));
        doc->setText(doc->text() + "x");
        QVERIFY(tabs.flushRecovery());
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 1);
        QCOMPARE(execute("CREATE TRIGGER refuse BEFORE UPDATE ON notes BEGIN SELECT RAISE(ABORT,'busy'); END"), SQLITE_OK);
        doc->setText(doc->text().chopped(10));
        QVERIFY(!tabs.flushRecovery());
        QVERIFY(doc->modified());
        QCOMPARE(execute("DROP TRIGGER refuse"), SQLITE_OK);
        QVERIFY(tabs.flushNotes());
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 1);
        doc->setText("More");
        QVERIFY(tabs.flushRecovery());
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 2);
    }

    void currentEditsSurviveOneVersionLimit()
    {
        QString id;
        {
            EditorTabs tabs;
            auto &history = *tabs.history();
            QVERIFY(history.loadSettings());
            QVERIFY(history.configure(true, 7, 64, 1));
            const auto first = tabs.library()->create("Morning", "Tea\nWalk");
            QVERIFY(first);
            id = first->id;
            QVERIFY(tabs.openNote(id));
            auto *doc = tabs.current();
            doc->setText("Tea\nRead");
            QVERIFY(history.open());
            QVERIFY(!doc->modified());
            QCOMPARE(history.entries().size(), 1);
            QCOMPARE(history.entries().first().toMap().value("revision"), first->revision);
            QCOMPARE(history.comparison().value("added"), 1);
            QCOMPARE(history.comparison().value("removed"), 1);
            QSignalSpy pending(tabs.library(), &NoteLibrary::pendingChange);
            QVERIFY(history.restore());
            QCOMPARE(doc->text(), "Tea\nWalk");
            QCOMPARE(doc->noteId(), id);
            QVERIFY(!doc->modified());
            QVERIFY(!history.restore());
            QVERIFY(pending.isEmpty());
        }
        EditorTabs reopened;
        QVERIFY(reopened.library()->open());
        QVERIFY(reopened.openNote(id));
        auto &history = *reopened.history();
        QVERIFY(history.open());
        QCOMPARE(history.settings().value("count"), 1);
        QCOMPARE(history.entries().size(), 1);
        QVERIFY(history.restore());
        QCOMPARE(reopened.current()->text(), "Tea\nRead");
    }

    void staleAndUncommittedEdits()
    {
        EditorTabs tabs;
        auto &history = *tabs.history();
        QVERIFY(!history.open());
        const auto note = tabs.library()->create("Trip", "A");
        QVERIFY(note && tabs.openNote(note->id));
        auto *doc = tabs.current();
        doc->setText("B");
        QVERIFY(history.open());
        doc->setText("Still typing");
        QVERIFY(!history.restore());
        QVERIFY(doc->modified());
        QCOMPARE(doc->text(), "Still typing");
        QVERIFY(history.open());
        NoteLibrary other;
        QVERIFY(other.open());
        auto remote = other.read(note->id);
        QVERIFY(remote);
        remote->text = "Changed in another window";
        QVERIFY(other.update(*remote));
        QVERIFY(!history.restore());
        QVERIFY(!history.error().isEmpty());
        QCOMPARE(doc->text(), "Still typing");
        doc->setText("Keep this draft");
        QVERIFY(!history.open());
        QVERIFY(history.entries().isEmpty());
        QVERIFY(doc->modified());
        QCOMPARE(doc->text(), "Keep this draft");
        const auto after = other.read(note->id);
        QVERIFY(after);
        QCOMPARE(after->text, remote->text);
    }

    void imagesRenameAndRollback()
    {
        EditorTabs tabs;
        auto &library = *tabs.library();
        QVERIFY(library.open());
        auto note = library.create("First", "Field notes");
        QVERIFY(note);
        const NoteLibrary::Image photo{NoteStorage::newId(), "original bytes", "image/png", "Before"};
        note = library.addImages(note->id, note->revision, {photo});
        QVERIFY(note);
        note = library.setImageCaption(note->id, note->revision, photo.id, "After");
        QVERIFY(note);
        note->title = "Renamed";
        note = library.update(*note);
        QVERIFY(note);
        note->pinned = true;
        note = library.update(*note);
        QVERIFY(note && library.organize(note->id, {}, "Walks", {"North"}));
        QVERIFY(tabs.openNote(note->id));
        auto &history = *tabs.history();
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 3);
        QVERIFY(history.select(1));
        QCOMPARE(history.comparison().value("rows").toList().size(), 4);
        QCOMPARE(execute("CREATE TRIGGER reject_caption BEFORE INSERT ON note_image_details"
                         " BEGIN SELECT RAISE(ABORT,'Full'); END"), SQLITE_OK);
        QVERIFY(!history.restore());
        QCOMPARE(tabs.current()->title(), "Renamed");
        QCOMPARE(tabs.current()->noteRevision(), note->revision);
        QVERIFY(history.open());
        QCOMPARE(history.entries().size(), 3);
        auto pictures = library.localImages(note->id, note->revision);
        QVERIFY(pictures && pictures->size() == 1);
        QCOMPARE(pictures->first().caption, "After");
        QCOMPARE(execute("DROP TRIGGER reject_caption"), SQLITE_OK);
        QVERIFY(history.select(1));
        QSignalSpy replaced(&history, &NoteHistory::picturesReplaced);
        QVERIFY(history.restore());
        QCOMPARE(replaced.size(), 1);
        QCOMPARE(tabs.current()->title(), "First");
        QCOMPARE(tabs.current()->savedNote().pinned, true);
        QCOMPARE(library.folders(), QStringList{"Walks"});
        QCOMPARE(library.tags(), QStringList{"North"});
        pictures = library.localImages(note->id, tabs.current()->noteRevision());
        QVERIFY(pictures && pictures->size() == 1);
        QCOMPARE(pictures->first().caption, "Before");
        QCOMPARE(pictures->first().bytes, photo.bytes);
        QVERIFY(history.open());
        QVERIFY(history.restore());
        QCOMPARE(tabs.current()->title(), "Renamed");
        pictures = library.localImages(note->id, tabs.current()->noteRevision());
        QVERIFY(pictures && pictures->size() == 1);
        QCOMPARE(pictures->first().caption, "After");
    }

    void restoreReorderedAndRemovedPictures()
    {
        EditorTabs tabs;
        auto &library = *tabs.library();
        QVERIFY(library.open());
        const NoteLibrary::Image first{NoteStorage::newId(), "first", "image/png", {}};
        const NoteLibrary::Image second{NoteStorage::newId(), "second", "image/jpeg", {}};
        auto note = library.create("Album", {});
        QVERIFY(note);
        note = library.addImages(note->id, note->revision, {first, second});
        QVERIFY(note);
        note = library.moveImage(note->id, note->revision, second.id, 0);
        QVERIFY(note);
        note = library.removeImage(note->id, note->revision, first.id);
        QVERIFY(note && tabs.openNote(note->id));
        auto &history = *tabs.history();
        QVERIFY(history.open());
        QVERIFY(history.select(1));
        QCOMPARE(history.comparison().value("rows").toList().size(), 3);
        QVERIFY(history.restore());
        auto images = library.localImages(note->id, tabs.current()->noteRevision());
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->first().bytes, first.bytes);
        QCOMPARE(images->last().bytes, second.bytes);
        QVERIFY(history.open());
        QVERIFY(history.restore());
        images = library.localImages(note->id, tabs.current()->noteRevision());
        QVERIFY(images && images->size() == 1);
        QCOMPARE(images->first().id, second.id);
    }

    void changedPreferencesAndPrunedTarget()
    {
        EditorTabs tabs, other;
        auto &history = *tabs.history();
        QVERIFY(history.loadSettings());
        QVERIFY(other.history()->loadSettings());
        QVERIFY(other.history()->configure(true, 5, 85, 2));
        QVERIFY(!history.configure(false, 30, 128, 100));
        QVERIFY(history.loadSettings());
        QCOMPARE(history.settings().value("days"), 5);
        const auto note = tabs.library()->create("Monday", "Today");
        QVERIFY(note && tabs.openNote(note->id));
        tabs.current()->setText("Tomorrow");
        QVERIFY(history.open());
        QVERIFY(other.history()->configure(false, 5, 85, 2));
        QVERIFY(!history.restore());
        QCOMPARE(tabs.current()->text(), "Tomorrow");
        QVERIFY(history.open());
        QVERIFY(history.entries().isEmpty());
        QVERIFY(!history.settings().value("enabled").toBool());
    }
};

QTEST_GUILESS_MAIN(NotepaddHistoryTest)
#include "notepadd_history_test.moc"
