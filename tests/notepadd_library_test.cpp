#include "notepadd/note_library.h"

#include <QAbstractItemModelTester>
#include <QFile>
#include <QScopeGuard>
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

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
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
