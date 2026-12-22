#include "notepadd/note_library.h"

#include <QAbstractItemModelTester>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>
#include <sys/stat.h>
#include <unistd.h>

using HyprShelld::NoteLibrary;

class NotepaddLibraryTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    static QString database()
    {
        return NoteLibrary::directoryPath() + "/notes.sqlite3";
    }

    static QVariant role(const NoteLibrary &library, int row, const QByteArray &name)
    {
        return library.data(library.index(row), library.roleNames().key(name));
    }

    static NoteLibrary::Image picture(QByteArray bytes = QByteArray("a\0b", 3), QByteArray type = "image/png")
    {
        return {QUuid::createUuid().toString(QUuid::WithoutBraces), bytes, type};
    }

    static int downgrade(sqlite3 *db, int version)
    {
        QByteArray sql = R"SQL(
            DROP TRIGGER version_image_identity;
            DROP TABLE version_images;
            DROP TABLE version_blobs;
            DROP TABLE note_versions;
            DROP TABLE version_settings;
        )SQL";
        if (version < 6)
            sql += R"SQL(
            DROP INDEX notes_deleted;
            DROP TRIGGER note_folder_restore;
            ALTER TABLE notes DROP COLUMN deleted_at;
        )SQL";
        if (version < 5)
            sql += R"SQL(
                DROP TRIGGER note_folder_cleanup;
                DROP TRIGGER note_folder_retention;
                DROP TABLE note_labels;
                DROP TABLE note_folders;
                DROP TABLE note_view;
            )SQL";
        if (version < 4)
            sql += "DROP TABLE note_image_details;";
        if (version < 3)
            sql += "DROP TABLE note_images;";
        sql += "PRAGMA user_version=" + QByteArray::number(version);
        return sqlite3_exec(db, sql.constData(), nullptr, nullptr, nullptr);
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QString::fromLatin1(QTest::currentTestFunction())
                                        + QString::fromLatin1(QTest::currentDataTag()));
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QVERIFY(qputenv("XDG_STATE_HOME", (root + "/state").toUtf8()));
        QCOMPARE(database(), root + "/hyprshelld/notepadd/notes.sqlite3");
    }

    void roundTrip()
    {
        QString id, revision;
        const QString text = QStringLiteral("\ufeffFirst\n  second\t🐾\n");
        {
            NoteLibrary library;
            QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
            QVERIFY(!library.available());
            QVERIFY(!library.create("Closed", text));
            QVERIFY(!library.error().isEmpty());
            QVERIFY(library.open());
            QVERIFY(library.available());
            QVERIFY(library.error().isEmpty());
            auto first = library.create("  Favorite  ", text);
            QVERIFY(first);
            QCOMPARE(first->title, "Favorite");
            id = first->id;
            QVERIFY(!QUuid::fromString(id).isNull());
            QVERIFY(!QUuid::fromString(first->revision).isNull());
            QVERIFY(library.create("Favorite", {}));
            QCOMPARE(library.count(), 2);
            QVERIFY(role(library, 0, "noteId").toString() != id);
            first->title = "Renamed";
            first->pinned = true;
            const auto pinned = library.update(*first);
            QVERIFY(pinned);
            revision = pinned->revision;
            QVERIFY(revision != first->revision);
            QVERIFY(library.create("More recent", "another body"));
            QCOMPARE(role(library, 0, "title"), "Renamed");
            QCOMPARE(role(library, 0, "preview"), QStringLiteral("\ufeffFirst second 🐾"));
            QVERIFY(role(library, 0, "pinned").toBool());
            QCOMPARE(role(library, 0, "revision"), revision);
            QVERIFY(role(library, 0, "updated").toLongLong() > 0);
            QVERIFY(library.open());
            QCOMPARE(library.count(), 3);
            struct stat st{};
            QVERIFY(!::stat(QFile::encodeName(database()), &st));
            QCOMPARE(st.st_mode & 0777, 0600);
            QVERIFY(!::stat(QFile::encodeName(NoteLibrary::directoryPath()), &st));
            QCOMPARE(st.st_mode & 0777, 0700);
            QVERIFY(!QFile::exists(qEnvironmentVariable("XDG_STATE_HOME") + "/hyprshelld/notepadd"));
        }
        {
            NoteLibrary library;
            QVERIFY(library.open());
            QCOMPARE(role(library, 0, "noteId"), id);
            const auto note = library.read(id);
            QVERIFY(note);
            QCOMPARE(note->text, text);
            QCOMPARE(note->title, "Renamed");
            QCOMPARE(note->revision, revision);
            QVERIFY(note->pinned);
            QVERIFY(library.remove(id, revision));
            QCOMPARE(library.count(), 2);
        }
        NoteLibrary library;
        QVERIFY(library.open());
        QCOMPARE(library.count(), 2);
        QVERIFY(!library.read(id));
        QVERIFY(!library.error().isEmpty());
        library.clearError();
        QVERIFY(library.error().isEmpty());
    }

    void imageOrderAndRecovery()
    {
        const auto first = picture();
        const auto second = picture("second", "image/jpeg");
        const auto third = picture("third", "image/webp");
        QString id, revision;
        {
            NoteLibrary library;
            QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
            QSignalSpy pending(&library, &NoteLibrary::pendingChange);
            QVERIFY(library.open());
            const auto note = library.create("Pictures", "original");
            QVERIFY(note);
            id = note->id;
            const auto empty = library.localImages(id, note->revision);
            QVERIFY(empty && empty->isEmpty());
            const auto updated = role(library, 0, "updated").toLongLong();
            auto saved = library.addImages(id, note->revision, {first, second});
            QVERIFY(saved && saved->revision != note->revision);
            QVERIFY(role(library, 0, "updated").toLongLong() > updated);
            QCOMPARE(role(library, 0, "localImageCount").toInt(), 2);
            auto both = library.localImages(id, saved->revision);
            QVERIFY(both && both->size() == 2);
            QCOMPARE(both->at(0).bytes, first.bytes);
            QCOMPARE(both->at(1).id, second.id);
            saved->text = "new text";
            saved->title = "Renamed";
            saved->pinned = true;
            saved = library.update(*saved);
            QVERIFY(saved && saved->localImageCount == 2);
            QCOMPARE(role(library, 0, "localImageCount").toInt(), 2);
            saved = library.removeImage(id, saved->revision, first.id);
            QVERIFY(saved && saved->localImageCount == 1);
            saved = library.addImages(id, saved->revision, {third});
            QVERIFY(saved);
            revision = saved->revision;
            QVERIFY(pending.isEmpty());
        }
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(role(reopened, 0, "localImageCount").toInt(), 2);
        const auto note = reopened.read(id);
        QVERIFY(note && note->pinned && note->localImageCount == 2);
        QCOMPARE(note->text, "new text");
        const auto images = reopened.localImages(id, revision);
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->at(0).id, second.id);
        QCOMPARE(images->at(0).mimeType, second.mimeType);
        QCOMPARE(images->at(0).bytes, second.bytes);
        QCOMPARE(images->at(1).id, third.id);
        QCOMPARE(images->at(1).mimeType, third.mimeType);
        QCOMPARE(images->at(1).bytes, third.bytes);
        QVERIFY(reopened.remove(id, revision));
        QVERIFY(!reopened.localImages(id, revision));
        const auto deleted = reopened.recentlyDeleted();
        QCOMPARE(deleted.size(), 1);
        const auto entry = deleted.first().toMap();
        QCOMPARE(entry.value("noteId"), id);
        QCOMPARE(entry.value("pictureCount").toInt(), 2);
        const auto deletedRevision = entry.value("revision").toString();
        QVERIFY(!deletedRevision.isEmpty() && deletedRevision != revision);
        const auto replacement = reopened.create("After removal", "");
        QVERIFY(replacement);
        // The original still owns these IDs until permanent deletion cascades.
        QVERIFY(!reopened.addImages(replacement->id, replacement->revision, *images));
        QVERIFY(!reopened.deleteForever(id, revision));
        QVERIFY(reopened.deleteForever(id, deletedRevision));
        QVERIFY(reopened.recentlyDeleted().isEmpty());
        QVERIFY(reopened.addImages(replacement->id, replacement->revision, *images));
    }

    void migrateOrganizedLibrary_data()
    {
        QTest::addColumn<int>("schema");
        QTest::newRow("organized") << 5;
        QTest::newRow("recently deleted") << 6;
    }

    void migrateOrganizedLibrary()
    {
        QFETCH(int, schema);
        auto image = picture();
        image.caption = "First light";
        std::optional<NoteLibrary::Note> note;
        QString labelVersion;
        {
            NoteLibrary old;
            QVERIFY(old.open());
            note = old.create("Sunrise", "field notes");
            QVERIFY(note);
            note = old.addImages(note->id, note->revision, {image});
            QVERIFY(note);
            QVERIFY(old.organize(note->id, {}, "Walks", {"Morning"}));
            labelVersion = role(old, 0, "labelVersion").toString();
            QVERIFY(!labelVersion.isEmpty());
            QVERIFY(old.setView({}, {}, false, "title-desc"));
        }
        {
            sqlite3 *db = nullptr;
            const auto close = qScopeGuard([&] { sqlite3_close(db); });
            QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
            QCOMPARE(downgrade(db, schema), SQLITE_OK);
        }
        QString deletedRevision;
        {
            NoteLibrary upgraded;
            QVERIFY(upgraded.open());
            QCOMPARE(upgraded.count(), 1);
            QVERIFY(upgraded.recentlyDeleted().isEmpty());
            QCOMPARE(upgraded.sortOrder(), "title-desc");
            QCOMPARE(role(upgraded, 0, "noteId"), note->id);
            QCOMPARE(role(upgraded, 0, "revision"), note->revision);
            QCOMPARE(role(upgraded, 0, "labelVersion"), labelVersion);
            QCOMPARE(role(upgraded, 0, "folderName"), "Walks");
            QCOMPARE(role(upgraded, 0, "noteTags").toStringList(), QStringList{"Morning"});
            {
                sqlite3 *db = nullptr;
                const auto close = qScopeGuard([&] { sqlite3_close(db); });
                QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READONLY, nullptr), SQLITE_OK);
                sqlite3_stmt *row = nullptr;
                const auto finalize = qScopeGuard([&] { sqlite3_finalize(row); });
                QCOMPARE(sqlite3_prepare_v2(db, "SELECT user_version,deleted_at FROM pragma_user_version,notes",
                                            -1, &row, nullptr), SQLITE_OK);
                QCOMPARE(sqlite3_step(row), SQLITE_ROW);
                QCOMPARE(sqlite3_column_int(row, 0), 7);
                QCOMPARE(sqlite3_column_type(row, 1), SQLITE_INTEGER);
                QCOMPARE(sqlite3_column_int64(row, 1), 0);
            }
            QVERIFY(upgraded.remove(note->id, note->revision));
            const auto rows = upgraded.recentlyDeleted();
            QCOMPARE(rows.size(), 1);
            deletedRevision = rows.first().toMap().value("revision").toString();
            QVERIFY(!deletedRevision.isEmpty() && deletedRevision != note->revision);
        }
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.count(), 0);
        QVERIFY(reopened.restoreNote(note->id, deletedRevision));
        const auto restored = reopened.read(note->id);
        QVERIFY(restored);
        QCOMPARE(restored->text, note->text);
        QCOMPARE(role(reopened, 0, "folderName"), "Walks");
        QCOMPARE(role(reopened, 0, "noteTags").toStringList(), QStringList{"Morning"});
        const auto pictures = reopened.localImages(note->id, restored->revision);
        QVERIFY(pictures && pictures->size() == 1);
        QCOMPARE(pictures->first().caption, image.caption);
        QCOMPARE(pictures->first().bytes, image.bytes);
    }

    void migrateCaptionedLibrary()
    {
        const auto first = picture(), second = picture("second");
        std::optional<NoteLibrary::Note> note;
        {
            NoteLibrary old;
            QVERIFY(old.open());
            note = old.create("Trail", "journal");
            QVERIFY(note);
            note = old.addImages(note->id, note->revision, {first, second});
            QVERIFY(note);
            note = old.setImageCaption(note->id, note->revision, second.id, "North summit");
            QVERIFY(note);
            note = old.moveImage(note->id, note->revision, second.id, 0);
            QVERIFY(note);
        }
        {
            sqlite3 *db = nullptr;
            const auto close = qScopeGuard([&] { sqlite3_close(db); });
            QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
            QCOMPARE(downgrade(db, 4), SQLITE_OK);
            QCOMPARE(sqlite3_exec(db, R"SQL(
                CREATE TRIGGER protect_notes BEFORE UPDATE ON notes
                    BEGIN SELECT RAISE(ABORT,'rewrote note'); END;
            )SQL", nullptr, nullptr, nullptr), SQLITE_OK);
        }
        NoteLibrary library;
        QVERIFY(library.open());
        QCOMPARE(library.sortOrder(), "recent");
        QVERIFY(library.setView("*", {}, true, "title"));
        library.setQuery("summit");
        QCOMPARE(library.count(), 1);
        QCOMPARE(role(library, 0, "matchedCaption"), "North summit");
        QVERIFY(library.organize(note->id, {}, "Walks", {"Day trips"}));
        QCOMPARE(library.count(), 0);
        QVERIFY(library.setView("Walks", "Day trips", true, "title"));
        QCOMPARE(library.count(), 1);
        QCOMPARE(role(library, 0, "revision"), note->revision);
        const auto images = library.localImages(note->id, note->revision);
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->first().caption, "North summit");
        QCOMPARE(images->first().bytes, second.bytes);
        QCOMPARE(images->last().bytes, first.bytes);
    }

    void migrateImageOrderAndCaptions()
    {
        const auto first = picture(), second = picture("2"), third = picture("3");
        const auto other = picture("different"), extra = picture("added later");
        std::optional<NoteLibrary::Note> a, b;
        {
            NoteLibrary old;
            QVERIFY(old.open());
            a = old.create("First", "unchanged");
            b = old.create("Second", "account copy");
            QVERIFY(a && b);
            a = old.addImages(a->id, a->revision, {first});
            b = old.addImages(b->id, b->revision, {other});
            QVERIFY(a && b);
            a = old.addImages(a->id, a->revision, {second, third});
            QVERIFY(a);
        }
        {
            // Version 3 interleaved image positions across all notes.
            sqlite3 *db = nullptr;
            const auto close = qScopeGuard([&] { sqlite3_close(db); });
            QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
            QCOMPARE(downgrade(db, 3), SQLITE_OK);
            QCOMPARE(sqlite3_exec(db, R"SQL(
                INSERT INTO note_originals(id,images,mime,title,preview,body)
                    SELECT id,1,x'410042',title,preview,body FROM notes WHERE title='First';
                CREATE TRIGGER protect_bytes BEFORE UPDATE ON note_images
                    BEGIN SELECT RAISE(ABORT,'rewrote an image'); END;
            )SQL", nullptr, nullptr, nullptr), SQLITE_OK);
        }
        const QString label = QStringLiteral("Café 🐾 <plain text>");
        {
            NoteLibrary library;
            QVERIFY(library.open());
            QSignalSpy pending(&library, &NoteLibrary::pendingChange);
            auto images = library.localImages(a->id, a->revision);
            QVERIFY(images && images->size() == 3);
            QCOMPARE(images->at(0).id, first.id);
            QCOMPARE(images->at(1).id, second.id);
            QCOMPARE(images->at(2).id, third.id);
            QVERIFY(images->first().caption.isEmpty());
            const auto originalRevision = a->revision;
            a = library.setImageCaption(a->id, a->revision, first.id, "  " + label + "  ");
            QVERIFY(a && a->revision != originalRevision);
            const auto captionRevision = a->revision;
            a = library.moveImage(a->id, a->revision, first.id, 2);
            QVERIFY(a && a->revision != captionRevision);
            images = library.localImages(a->id, a->revision);
            QVERIFY(images && images->size() == 3);
            QCOMPARE(images->at(0).id, second.id);
            QCOMPARE(images->at(1).id, third.id);
            QCOMPARE(images->at(2).caption, label);
            a = library.moveImage(a->id, a->revision, first.id, 1);
            QVERIFY(a);
            a = library.removeImage(a->id, a->revision, second.id);
            QVERIFY(a);
            a = library.addImages(a->id, a->revision, {extra});
            QVERIFY(a && a->localImageCount == 3 && a->imageCount == 1);
            QCOMPARE(a->text, "unchanged");
            QVERIFY(pending.isEmpty());
        }
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        const auto images = reopened.localImages(a->id, a->revision);
        QVERIFY(images && images->size() == 3);
        QCOMPARE(images->at(0).id, first.id);
        QCOMPARE(images->at(0).bytes, first.bytes);
        QCOMPARE(images->at(0).caption, label);
        QCOMPARE(images->at(1).id, third.id);
        QCOMPARE(images->at(2).id, extra.id);
        QCOMPARE(reopened.originalMessage(a->id, a->revision), QByteArray("A\0B", 3));
        const auto others = reopened.localImages(b->id, b->revision);
        QVERIFY(others && others->size() == 1);
        QCOMPARE(others->first().bytes, other.bytes);
        QVERIFY(others->first().caption.isEmpty());
    }

    void imageEditValidationAndRollback()
    {
        NoteLibrary library, second;
        QVERIFY(library.open());
        auto first = picture();
        first.caption = "  Initial  ";
        const auto last = picture();
        auto note = library.create("Test", "");
        QVERIFY(note);
        note = library.addImages(note->id, note->revision, {first, last});
        QVERIFY(note && second.open());
        const auto id = note->id, initial = note->revision;
        const auto initialTime = role(library, 0, "updated");
        const auto samePosition = library.moveImage(id, initial, last.id, 1);
        const auto sameCaption = library.setImageCaption(id, initial, first.id, " Initial ");
        QVERIFY(samePosition && samePosition->revision == initial);
        QVERIFY(sameCaption && sameCaption->revision == initial);
        for (const int index : {-1, 2, 1000})
            QVERIFY(!library.moveImage(id, initial, first.id, index));
        const auto missing = picture().id;
        QVERIFY(!library.moveImage(id, initial, missing, 0));
        QVERIFY(!library.setImageCaption(id, initial, missing, "Absent"));
        for (const auto &invalid : QStringList{"\ntext", "text\r", "a\tb", "a\u2028b", "a\u2029b",
                                                QString(1, QChar(0)), QString(1, QChar(0xd800)),
                                                QString(239, 'a') + "🐈"}) {
            QVERIFY(!library.setImageCaption(id, initial, first.id, invalid));
        }
        QCOMPARE(role(library, 0, "updated"), initialTime);
        const QString longest = QString(238, 'a') + "🐈";
        note = library.setImageCaption(id, initial, first.id, longest);
        QVERIFY(note && note->revision != initial);
        QVERIFY(!second.setImageCaption(id, initial, first.id, "stale"));
        QVERIFY(!second.moveImage(id, initial, last.id, 0));
        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "CREATE TRIGGER stop_move AFTER UPDATE OF ordinal ON note_image_details"
                                  " BEGIN SELECT RAISE(FAIL,'interrupted'); END", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!library.moveImage(id, note->revision, last.id, 0));
        QVERIFY(!library.removeImage(id, note->revision, first.id));
        auto images = second.localImages(id, note->revision);
        QVERIFY(images && images->size() == 2);
        QCOMPARE(images->first().id, first.id);
        QCOMPARE(images->first().caption, longest);
        QCOMPARE(images->last().id, last.id);
        note = library.setImageCaption(id, note->revision, first.id, "   ");
        QVERIFY(note);
        images = second.localImages(id, note->revision);
        QVERIFY(images && images->size() == 2 && images->first().caption.isEmpty());
    }

    void imageRollbackAndStaleRevisions()
    {
        NoteLibrary a, b;
        QVERIFY(a.open());
        const auto note = a.create("Photo", "text");
        QVERIFY(note);
        QVERIFY(b.open());
        const auto first = picture(), second = picture();
        const auto saved = b.addImages(note->id, note->revision, {first});
        QVERIFY(saved);
        QVERIFY(!a.localImages(note->id, note->revision));
        QVERIFY(!a.addImages(note->id, note->revision, {second}));
        QVERIFY(!a.removeImage(note->id, note->revision, first.id));
        QVERIFY(!a.update(*note));
        const auto updated = role(a, 0, "updated");
        // The first insert succeeds before the unique constraint fails on the second.
        a.clearError();
        std::optional<NoteLibrary::Note> duringError;
        const auto observer = connect(&a, &NoteLibrary::errorChanged, &a, [&] {
            if (!a.error().isEmpty())
                duringError = a.read(note->id);
        });
        QVERIFY(!a.addImages(note->id, saved->revision, {second, first}));
        disconnect(observer);
        QVERIFY(duringError && duringError->revision == saved->revision && duringError->localImageCount == 1);
        QVERIFY(!a.removeImage(note->id, saved->revision, second.id));
        QVERIFY(!a.error().isEmpty());
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(role(reopened, 0, "updated"), updated);
        QCOMPARE(role(reopened, 0, "revision"), saved->revision);
        const auto images = reopened.localImages(note->id, saved->revision);
        QVERIFY(images && images->size() == 1);
        QCOMPARE(images->first().id, first.id);
        QVERIFY(reopened.addImages(note->id, saved->revision, {second}));
    }

    void imageLimits()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        const auto note = library.create("Bounds", "body");
        QVERIFY(note);
        const auto add = [&](const QList<NoteLibrary::Image> &images) {
            return library.addImages(note->id, note->revision, images);
        };
        QVERIFY(!add({}));
        QVERIFY(!add({picture({})}));
        QVERIFY(!add({picture("bytes", "image/svg+xml")}));
        QVERIFY(!add({{"not-a-uuid", "data", "image/png"}}));
        QVERIFY(!add({picture(QByteArray(NoteLibrary::maxImageBytes + 1, 'x'))}));
        QList<NoteLibrary::Image> pictures;
        for (int i = 0; i < NoteLibrary::maxImages; ++i)
            pictures.append(picture());
        const auto full = add(pictures);
        QVERIFY(full);
        QVERIFY(!library.addImages(note->id, full->revision, {picture()}));
        const auto large = library.create("Large", "");
        QVERIFY(large);
        pictures.clear();
        const QByteArray bytes(NoteLibrary::maxImageBytes, 'x');
        for (int i = 0; i < NoteLibrary::maxTotalImageBytes / NoteLibrary::maxImageBytes; ++i)
            pictures.append(picture(bytes));
        const auto maximum = library.addImages(large->id, large->revision, pictures);
        QVERIFY(maximum);
        QVERIFY(!library.addImages(large->id, maximum->revision, {picture("x")}));
        const auto stored = library.localImages(large->id, maximum->revision);
        QVERIFY(stored);
        QCOMPARE(stored->size(), pictures.size());
        QCOMPARE(stored->last().bytes, bytes);
    }

    void migrateRetainedOriginalAndExcludeAccounts()
    {
        QString id, revision;
        {
            NoteLibrary initial;
            QVERIFY(initial.open());
            const auto note = initial.create("Retained", "text");
            QVERIFY(note);
            id = note->id;
            revision = note->revision;
            QVERIFY(initial.create("Remote", "account"));
            QVERIFY(initial.create("Locked", "readonly"));
        }
        {
            sqlite3 *db = nullptr;
            const auto close = qScopeGuard([&] { sqlite3_close(db); });
            QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &db, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
            QCOMPARE(downgrade(db, 2), SQLITE_OK);
            QCOMPARE(sqlite3_exec(db, R"SQL(
                INSERT INTO note_originals(id,images,mime,title,preview,body)
                    SELECT id,1,x'410042',title,preview,body FROM notes WHERE title='Retained';
                UPDATE notes SET collection='account' WHERE title='Remote';
                UPDATE notes SET readonly=1 WHERE title='Locked';
            )SQL", nullptr, nullptr, nullptr), SQLITE_OK);
        }
        NoteLibrary library;
        QVERIFY(library.open());
        QCOMPARE(library.originalMessage(id, revision), QByteArray("A\0B", 3));
        const auto image = picture();
        const auto changed = library.addImages(id, revision, {image});
        QVERIFY(changed && changed->localImageCount == 1 && changed->imageCount == 1);
        QCOMPARE(library.originalMessage(id, changed->revision), QByteArray("A\0B", 3));
        library.setQuery("Locked");
        for (const auto &collection : {QString{}, QStringLiteral("account")}) {
            if (!collection.isEmpty())
                library.setQuery({});
            QVERIFY(library.select(collection));
            QCOMPARE(library.count(), 1);
            const auto other = role(library, 0, "noteId").toString();
            const auto version = role(library, 0, "revision").toString();
            QVERIFY(!library.localImages(other, version));
            QVERIFY(!library.addImages(other, version, {picture()}));
            QVERIFY(!library.removeImage(other, version, image.id));
            QVERIFY(!library.moveImage(other, version, image.id, 0));
            QVERIFY(!library.setImageCaption(other, version, image.id, "Cannot change"));
        }
        const auto removed = library.removeImage(id, changed->revision, image.id);
        QVERIFY(removed && !removed->localImageCount);
        QCOMPARE(library.originalMessage(id, removed->revision), QByteArray("A\0B", 3));
    }

    void literalSearchAndEdits()
    {
        NoteLibrary library;
        QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(library.open());
        auto alpha = library.create("Café", QString(159, 'a') + "🐈\nПРИВЕТ %_.*");
        QVERIFY(alpha);
        QVERIFY(role(library, 0, "preview").toString().isValidUtf16());
        QVERIFY(library.create("Tea", "plain"));
        for (const auto &query : {"CAFÉ", "привет", "%_.*", "🐈"}) {
            library.setQuery(query);
            QCOMPARE(library.count(), 1);
            QCOMPARE(role(library, 0, "noteId"), alpha->id);
        }
        library.setQuery("привет");
        alpha->text = "disappears";
        alpha = library.update(*alpha);
        QVERIFY(alpha);
        QCOMPARE(library.count(), 0);
        auto other = library.create("Unrelated", "hello");
        QVERIFY(other);
        QCOMPARE(library.count(), 0);
        other->title = "Привет!";
        QVERIFY(library.update(*other));
        QCOMPARE(library.count(), 1);
        QCOMPARE(role(library, 0, "noteId"), other->id);
        library.setQuery({});
        QCOMPARE(library.count(), 3);
        QVERIFY(library.open());
        library.setQuery("DISAPPEARS");
        QCOMPARE(library.count(), 1);
    }

    void bounds()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        for (const auto &title : {QString{}, QString("  "), QString("one\ntwo"), QString(121, 'a')})
            QVERIFY(!library.create(title, "text"));
        QVERIFY(!library.create("invalid", QChar(0)));
        QVERIFY(!library.create("invalid", QChar(0xd800)));
        for (auto marker : {QChar(0xfdd0), QChar(0xfdd1)})
            QVERIFY(!library.create("invalid", marker));
        const auto note = library.create(QString(120, 'b'), QString(1024 * 1024, QChar(0x00e9)));
        QVERIFY(note);
        auto large = *note;
        large.text.append('!');
        QVERIFY(!library.update(large));
        QVERIFY(!library.error().isEmpty());
        const auto preserved = library.read(note->id);
        QVERIFY(preserved);
        QCOMPARE(preserved->revision, note->revision);
        QCOMPARE(preserved->text, note->text);
        QVERIFY(library.error().isEmpty());
    }

    void staleRevisionNeverOverwrites()
    {
        NoteLibrary a, b;
        QVERIFY(a.open());
        auto original = a.create("Original", "before");
        QVERIFY(original);
        QVERIFY(b.open());
        auto second = b.read(original->id);
        QVERIFY(second);
        second->text = "after";
        const auto saved = b.update(*second);
        QVERIFY(saved);
        QVERIFY(a.read(original->id));
        QCOMPARE(role(a, 0, "revision"), saved->revision);
        original->title = "stale rename";
        QVERIFY(!a.update(*original));
        QVERIFY(!a.error().isEmpty());
        QVERIFY(!a.remove(original->id, original->revision));
        const auto current = a.read(original->id);
        QVERIFY(current);
        QCOMPARE(current->title, "Original");
        QCOMPARE(current->text, "after");
        QVERIFY(a.remove(current->id, current->revision));
        QVERIFY(!b.update(*saved));
        QVERIFY(!b.read(saved->id));
        QCOMPARE(b.count(), 0);
    }

    void busyWriterAndRetry()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        auto note = library.create("Keep", "old");
        QVERIFY(note);
        sqlite3 *other = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(other); });
        QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &other, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        note->text = "retry";
        QVERIFY(!library.update(*note));
        QVERIFY(!library.error().isEmpty());
        QVERIFY(!library.remove(note->id, note->revision));
        QCOMPARE(role(library, 0, "preview"), "old");
        QCOMPARE(sqlite3_exec(other, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(library.update(*note));
        QVERIFY(library.error().isEmpty());
        QCOMPARE(role(library, 0, "preview"), "retry");
    }

    void damagedNotePreservesOtherNotes()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        const auto first = library.create("First", "unchanged");
        const auto second = library.create("Second", "text");
        QVERIFY(first);
        QVERIFY(second);
        sqlite3 *other = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(other); });
        QCOMPARE(sqlite3_open_v2(QFile::encodeName(database()), &other, SQLITE_OPEN_READWRITE, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_exec(other, "UPDATE notes SET body=CAST(x'ff' AS TEXT) WHERE title='Second'",
                              nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(library.open());
        QVERIFY(!library.read(second->id));
        QVERIFY(!library.error().isEmpty());
        const auto saved = library.read(first->id);
        QVERIFY(saved);
        QCOMPARE(saved->text, "unchanged");
        QCOMPARE(library.count(), 2);
    }

    void refuseUnsafeStorageAndRetry()
    {
        NoteLibrary library;
        const auto path = NoteLibrary::directoryPath();
        QVERIFY(QDir().mkpath(path));
        QVERIFY(!::chmod(QFile::encodeName(path), 0755));
        QVERIFY(!library.open());
        QVERIFY(!library.available());
        QVERIFY(!QFile::exists(database()));
        QVERIFY(!::chmod(QFile::encodeName(path), 0700));
        const auto target = home.filePath("untouched");
        QFile file(target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("unrelated"), 9);
        file.close();
        QVERIFY(!::chmod(QFile::encodeName(target), 0600));
        for (const auto &name : {database(), database() + "-journal", database() + "-wal", database() + "-shm"}) {
            QVERIFY(QFile::link(target, name));
            QVERIFY(!library.open());
            QVERIFY(QFile::remove(name));
        }
        QVERIFY(!::link(QFile::encodeName(target), QFile::encodeName(database())));
        QVERIFY(!library.open());
        QVERIFY(QFile::remove(database()));
        QVERIFY(library.open());
        QVERIFY(library.available());
        QVERIFY(library.error().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "unrelated");
    }
};

QTEST_GUILESS_MAIN(NotepaddLibraryTest)
#include "notepadd_library_test.moc"
