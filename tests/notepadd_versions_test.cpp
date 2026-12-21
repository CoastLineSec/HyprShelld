#include "notepadd/note_storage.h"
#include "notepadd/note_versions.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;
using NoteVersions::Limits;

class NotepaddVersionsTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    sqlite3 *db = nullptr;

    bool connectStorage()
    {
        const auto path = QFile::encodeName(NoteLibrary::directoryPath() + "/notes.sqlite3");
        return sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK
            && sqlite3_exec(db, "PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF", nullptr, nullptr, nullptr) == SQLITE_OK;
    }

    bool setLimits(const Limits &settings)
    {
        NoteStorage::Transaction transaction(db);
        return transaction && NoteVersions::configure(db, settings) && transaction.commit();
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QCOMPARE(NoteLibrary::directoryPath(), root + "/hyprshelld/notepadd");
        NoteLibrary library;
        QVERIFY(library.open());
        QVERIFY(connectStorage());
    }

    void cleanup()
    {
        QCOMPARE(sqlite3_close(db), SQLITE_OK);
        db = nullptr;
    }

    void preferencesPersistAndDisableClearsHistory()
    {
        const Limits defaults{true, 30, 128, 100};
        QVERIFY(NoteVersions::limits(db) == defaults);
        const Limits maximum{true, 365, 2048, 500};
        QVERIFY(setLimits(maximum));
        const QList<Limits> invalid{{true, 0, 64, 1}, {true, 366, 64, 1}, {true, 1, 63, 1},
                                    {true, 1, 2049, 1}, {true, 1, 64, 0}, {true, 1, 64, 501}};
        for (const auto &settings : invalid) {
            QVERIFY(!setLimits(settings));
            QVERIFY(NoteVersions::limits(db) == maximum);
        }

        NoteLibrary library;
        QVERIFY(library.open());
        auto note = library.create("Journal", "Monday");
        QVERIFY(note);
        note->text = "Tuesday";
        note = library.update(*note);
        QVERIFY(note);
        QVERIFY(NoteVersions::usage(db) > 0);
        Limits settings{false, 1, 64, 1};
        QVERIFY(setLimits(settings));
        QCOMPARE(sqlite3_close(db), SQLITE_OK);
        db = nullptr;
        QVERIFY(connectStorage());
        QVERIFY(NoteVersions::limits(db) == settings);
        QCOMPARE(NoteVersions::usage(db), 0);
        note->text = "Wednesday";
        note = library.update(*note);
        QVERIFY(note);
        QCOMPARE(NoteVersions::usage(db), 0);

        settings.enabled = true;
        QVERIFY(setLimits(settings));
        const auto revision = note->revision;
        note->title = "Renamed";
        QVERIFY(library.update(*note));
        const auto version = NoteVersions::read(db, note->id, revision);
        QVERIFY(version);
        QCOMPARE(version->title, "Journal");
        QCOMPARE(version->text, "Wednesday");
    }

    void countAppliesPerNoteAndIgnoresUnchangedContent()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        auto note = library.create("First", "initial");
        auto other = library.create("Second", "independent");
        QVERIFY(note && other);
        const auto original = other->revision;
        other->text = "new";
        QVERIFY(library.update(*other));
        note->pinned = true;
        note = library.update(*note);
        QVERIFY(note);
        QVERIFY(library.organize(note->id, {}, "Trips", {"Travel"}));
        const auto empty = NoteVersions::list(db, note->id);
        QVERIFY(empty && empty->isEmpty());

        QStringList revisions;
        for (int i = 0; i < 4; ++i) {
            revisions.prepend(note->revision);
            note->text = QString::number(i);
            note = library.update(*note);
            QVERIFY(note);
            if (i == 2) {
                QVERIFY(setLimits({true, 30, 128, 2}));
                QVERIFY(!NoteVersions::read(db, note->id, revisions.last()));
            }
        }
        const auto entries = NoteVersions::list(db, note->id);
        QVERIFY(entries);
        QCOMPARE(entries->size(), 2);
        for (int i = 0; i < 2; ++i)
            QCOMPARE(entries->at(i).toMap().value("revision"), revisions.at(i));
        QVERIFY(!NoteVersions::read(db, note->id, revisions.at(2)));
        QVERIFY(NoteVersions::read(db, other->id, original));
        QVERIFY(!NoteVersions::read(db, note->id, original));
    }

    void failedSaveRollsBackCheckpointAndEviction()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        QVERIFY(setLimits({true, 30, 128, 1}));
        auto note = library.create("Journal", "First");
        QVERIFY(note);
        const auto first = note->revision;
        note->text = "Second";
        note = library.update(*note);
        QVERIFY(note);
        const auto usage = NoteVersions::usage(db);
        QVERIFY(usage > 0);
        NoteStorage::Transaction setup(db);
        NoteStorage::Statement reject(db, "CREATE TRIGGER reject_edit BEFORE UPDATE OF body ON notes"
                                        " WHEN NEW.body='Rejected' BEGIN SELECT RAISE(ABORT,'failed'); END");
        QVERIFY(setup && reject.run() && setup.commit());
        note->text = "Rejected";
        QVERIFY(!library.update(*note));
        QCOMPARE(NoteVersions::usage(db), usage);
        QVERIFY(NoteVersions::read(db, note->id, first));
        QVERIFY(!NoteVersions::read(db, note->id, note->revision));
        const auto current = library.read(note->id);
        QVERIFY(current);
        QCOMPARE(current->revision, note->revision);
        QCOMPARE(current->text, "Second");
        note->text = "Third";
        QVERIFY(library.update(*note));
        QVERIFY(!NoteVersions::read(db, note->id, first));
        QVERIFY(NoteVersions::read(db, note->id, note->revision));
    }

    void expiredVersionsDisappearBeforeCleanup()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        auto note = library.create("Journal", "before");
        QVERIFY(note);
        const auto revision = note->revision;
        note->text = "during";
        note = library.update(*note);
        QVERIFY(note);
        const auto newer = note->revision;
        note->text = "after";
        QVERIFY(library.update(*note));
        constexpr qint64 day = 24 * 60 * 60 * 1000;
        const auto now = QDateTime::currentMSecsSinceEpoch();
        NoteStorage::Transaction age(db);
        NoteStorage::Statement change(db, "UPDATE note_versions SET saved_at=CASE WHEN revision=? THEN ? ELSE ? END");
        QVERIFY(age && change.run({revision, QString::number(now - 30 * day), QString::number(now - 2 * day)})
            && sqlite3_changes(db) == 2 && age.commit());
        QVERIFY(!NoteVersions::read(db, note->id, revision));
        const auto entries = NoteVersions::list(db, note->id);
        QVERIFY(entries && entries->size() == 1);
        QCOMPARE(entries->first().toMap().value("revision"), newer);
        const auto bytes = NoteVersions::usage(db);
        NoteStorage::Transaction purge(db);
        QVERIFY(purge && NoteVersions::prune(db) && purge.commit());
        QVERIFY(NoteVersions::usage(db) < bytes);
        QVERIFY(NoteVersions::read(db, note->id, newer));
        QVERIFY(setLimits({true, 1, 128, 100}));
        QVERIFY(!NoteVersions::read(db, note->id, newer));
        QCOMPARE(NoteVersions::usage(db), 0);
        const auto kept = library.read(note->id);
        QVERIFY(kept);
        QCOMPARE(kept->text, "after");
    }

    void imageBytesSharedUntilLastReference()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        auto note = library.create("Album", "Morning");
        QVERIFY(note);
        const NoteLibrary::Image photo{NoteStorage::newId(), QByteArray(65536, 'x'), "image/png", "Hills"};
        note = library.addImages(note->id, note->revision, {photo});
        QVERIFY(note);
        const auto before = note->revision;
        note->text = "Afternoon";
        note = library.update(*note);
        QVERIFY(note);
        note = library.setImageCaption(note->id, note->revision, photo.id, "Mountains");
        QVERIFY(note);
        const auto after = note->revision;
        note = library.removeImage(note->id, note->revision, photo.id);
        QVERIFY(note);
        const auto bytes = NoteVersions::usage(db);
        QVERIFY(bytes >= photo.bytes.size() && bytes < 2 * photo.bytes.size());
        const auto original = NoteVersions::read(db, note->id, before);
        QVERIFY(original && original->images.size() == 1);
        QCOMPARE(original->images.first().caption, "Hills");
        QVERIFY(setLimits({true, 1, 64, 1}));
        QVERIFY(!NoteVersions::read(db, note->id, before));
        QVERIFY(library.remove(note->id, note->revision));
        QVERIFY(!NoteVersions::read(db, note->id, after));
        QCOMPARE(library.recentlyDeleted().size(), 1);
        QVERIFY(library.restoreNote(note->id, library.recentlyDeleted().first().toMap().value("revision").toString()));
        const auto last = NoteVersions::read(db, note->id, after);
        QVERIFY(last && last->images.size() == 1);
        QCOMPARE(last->images.first().caption, "Mountains");
        QCOMPARE(last->images.first().bytes, photo.bytes);
        note = library.read(note->id);
        QVERIFY(note);
        QVERIFY(library.remove(note->id, note->revision));
        QCOMPARE(library.recentlyDeleted().size(), 1);
        QVERIFY(library.deleteForever(note->id, library.recentlyDeleted().first().toMap().value("revision").toString()));
        QCOMPARE(NoteVersions::usage(db), 0);
    }

    void storageBudgetSharedAcrossNotes()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        constexpr qint64 limit = 64 * 1024 * 1024;
        auto note = library.create("Archive", QString(NoteStorage::maxBytes, 'a'));
        QVERIFY(note);
        const auto oldestId = note->id, oldestRevision = note->revision;
        QString latest;
        for (int i = 0; i < 33; ++i) {
            if (i == 16) {
                note = library.create("Current", QString(NoteStorage::maxBytes, 'b'));
                QVERIFY(note);
            }
            latest = note->revision;
            note->text[0] = QChar('C' + i);
            note = library.update(*note);
            QVERIFY(note);
        }
        QVERIFY(NoteVersions::usage(db) > limit);
        QVERIFY(setLimits({true, 30, 64, 100}));
        QVERIFY(NoteVersions::usage(db) <= limit);
        QVERIFY(!NoteVersions::read(db, oldestId, oldestRevision));
        QVERIFY(NoteVersions::read(db, note->id, latest));
        const auto before = note->revision;
        note->text = "Final";
        QVERIFY(library.update(*note));
        const auto bytes = NoteVersions::usage(db);
        QVERIFY(bytes <= limit && bytes > limit - 2 * NoteStorage::maxBytes);
        QVERIFY(NoteVersions::read(db, note->id, before));
        const auto first = library.read(oldestId);
        QVERIFY(first);
        QCOMPARE(first->text.size(), NoteStorage::maxBytes);
    }
};

QTEST_GUILESS_MAIN(NotepaddVersionsTest)
#include "notepadd_versions_test.moc"
