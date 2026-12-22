#include "notepadd/editor_tabs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>
#include <sqlite3.h>
#include <sys/stat.h>

using HyprShelld::AppearancePreferences;
using HyprShelld::DraftStore;
using HyprShelld::EditorAppearance;
using HyprShelld::EditorTabs;
using HyprShelld::NoteLibrary;
using HyprShelld::SpellingPreferences;
using HyprShelld::StatisticsPreferences;

namespace {
const auto untitled = QStringLiteral("One\u00a0more idea — 猫\n\n");

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

int editUntilKilled(const QString &path, bool resumed)
{
    EditorTabs tabs;
    tabs.startRecovery();
    if (!tabs.recoveryEnabled() || !tabs.recoveryError().isEmpty())
        return 1;
    if (!tabs.openFile(QUrl::fromLocalFile(path)))
        return 2;
    if (resumed) {
        if (tabs.rowCount() != 2 || !tabs.current()->recovered() || tabs.current()->text() != "first edit\n")
            return 3;
        tabs.current()->setText("second edit\n");
    } else {
        tabs.current()->setText("first edit\n");
        tabs.newTab();
        tabs.current()->setText(untitled);
    }

    // Wait for the normal idle timer. No explicit save or shutdown hooks.
    if (!QTest::qWaitFor([&] { return !tabs.recoveryPending(); }, 5000) || !tabs.recoveryError().isEmpty())
        return 4;
    std::puts("ready");
    std::fflush(stdout);
    return QCoreApplication::exec();
}

int saveNoteUntilKilled()
{
    EditorTabs tabs;
    tabs.startRecovery();
    if (!tabs.setRecoveryEnabled(false) || !tabs.createNote("Hike"))
        return 1;
    tabs.current()->setText(untitled);
    if (!QTest::qWaitFor([&] { return !tabs.modified(); }, 5000))
        return 2;
    std::puts("ready");
    std::fflush(stdout);
    return QCoreApplication::exec();
}

int interruptibleWrite(const QString &path)
{
    // Leave a real, unfinished rollback journal for the next editor startup.
    sqlite3 *db = nullptr;
    const auto close = qScopeGuard([&] { sqlite3_close(db); });
    if (sqlite3_open_v2(QFile::encodeName(path), &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK
        || sqlite3_exec(db, "BEGIN IMMEDIATE; DELETE FROM drafts", nullptr, nullptr, nullptr) != SQLITE_OK
        || sqlite3_db_cacheflush(db) != SQLITE_OK)
        return 5;
    std::puts("ready");
    std::fflush(stdout);
    return QCoreApplication::exec();
}
} // namespace

class NotepaddRecoveryTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    void interruptEditor(const QString &path, const QString &mode)
    {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("NOTEPADD_TEST_INPUT", path);
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        child.start(QCoreApplication::applicationFilePath(), {mode});
        QVERIFY(child.waitForStarted(2000));
        QVERIFY2(child.waitForReadyRead(8000), qPrintable(QString("Editor exited with %1").arg(child.exitCode())));
        QCOMPARE(child.readLine(), "ready\n");
        child.kill();
        QVERIFY(child.waitForFinished(2000));
        QCOMPARE(child.exitStatus(), QProcess::CrashExit);
    }

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        for (const auto *name : {"HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME",
                                 "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
    }

    void savedNoteSurvivesInterruptWithDraftsOff()
    {
        interruptEditor(home.path(), "--saved-note");
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(!tabs.recoveryEnabled());
        QVERIFY(tabs.library()->open());
        QCOMPARE(tabs.library()->count(), 1);
        auto *model = tabs.library();
        const auto id = model->data(model->index(0), model->roleNames().key("noteId")).toString();
        QVERIFY(tabs.openNote(id));
        QCOMPARE(tabs.current()->text(), untitled);
        QCOMPARE(tabs.current()->title(), "Hike");
        tabs.current()->setText("Changed");
        QVERIFY(tabs.setRecoveryEnabled(true));
        QVERIFY(tabs.current()->draft().isEmpty());
        QVERIFY(!tabs.recoveryPending());
        QVERIFY(tabs.setRecoveryEnabled(false));
        QVERIFY(tabs.flushRecovery());
        QCOMPARE(model->read(id)->text, "Changed");
    }

    void convertDraftAndProtectStorage()
    {
        QString id;
        {
            EditorTabs tabs;
            tabs.startRecovery();
            tabs.current()->setText(untitled);
            QVERIFY(tabs.flushRecovery());
            QVERIFY(tabs.saveToNotes("Field notes"));
            id = tabs.current()->noteId();
            QVERIFY(!id.isEmpty());
            QVERIFY(!tabs.modified());
            const auto db = QUrl::fromLocalFile(NoteLibrary::directoryPath() + "/notes.sqlite3");
            QVERIFY(!tabs.openFile(db));
            QVERIFY(!tabs.saveAs(db, true));
            QCOMPARE(tabs.library()->read(id)->text, untitled);
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QCOMPARE(tabs.rowCount(), 1);
        QVERIFY(tabs.current()->text().isEmpty());
        QVERIFY(tabs.openNote(id));
        QCOMPARE(tabs.current()->text(), untitled);
    }

    void staleNotesPreserveBothVersions()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.createNote("Ideas"));
        const auto id = tabs.current()->noteId();
        const auto revision = tabs.current()->savedNote().revision;
        NoteLibrary other;
        QVERIFY(other.open());
        auto newer = other.read(id).value();
        newer.text = "other window";
        QVERIFY(other.update(newer));
        QVERIFY(!tabs.deleteNote(id, revision));
        QVERIFY(!tabs.renameNote(id, revision, "changed"));
        QVERIFY(!tabs.pinNote(id, revision, true));
        QVERIFY(tabs.openNote(id));
        QVERIFY(!tabs.error().isEmpty());
        tabs.current()->setText("local edits");
        tabs.newTab();
        QVERIFY(!tabs.closeTab(0));
        tabs.setCurrentIndex(0);
        QVERIFY(tabs.modified());
        QVERIFY(!tabs.current()->noteError().isEmpty());
        QVERIFY(tabs.saveToNotes("Local copy"));
        QCOMPARE(tabs.library()->count(), 2);
        QVERIFY(tabs.current()->noteId() != id);
        QCOMPARE(other.read(tabs.current()->noteId())->text, "local edits");
        QCOMPARE(other.read(id)->text, "other window");
        QVERIFY(!tabs.modified());
    }

    void failedSaveWaitsForExplicitRetry()
    {
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.createNote("Ideas"));
        const auto id = tabs.current()->noteId();
        tabs.current()->setText("pending");
        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        const auto path = NoteLibrary::directoryPath() + "/notes.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!tabs.flushNotes());
        QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!tabs.flushRecovery());
        QVERIFY(tabs.library()->read(id)->text.isEmpty());
        QVERIFY(tabs.modified());
        QVERIFY(tabs.flushNotes());
        QCOMPARE(tabs.library()->read(id)->text, "pending");
        QVERIFY(!tabs.modified());
    }

    void repeatedCrashAndExternalChange()
    {
        const auto path = home.filePath("original #1.txt");
        const auto copy = home.filePath("copy.txt");
        const auto signature = QByteArray::fromHex("efbbbf");
        const auto initial = signature + "on disk\r\n";
        QVERIFY(writeFile(path, initial));
        interruptEditor(path, "--edit");
        QCOMPARE(readFile(path), initial);
        interruptEditor(path, "--resume");
        QCOMPARE(readFile(path), initial);
        QVERIFY(writeFile(path, "newer disk version"));
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QCOMPARE(tabs.rowCount(), 2);
            QVERIFY(tabs.openFile(QUrl::fromLocalFile(path)));
            QCOMPARE(tabs.rowCount(), 2);
            QCOMPARE(tabs.current()->text(), "second edit\n");
            QVERIFY(tabs.current()->recovered());
            QVERIFY(tabs.current()->originalChanged());
            QVERIFY(!tabs.current()->save());
            QVERIFY(!tabs.saveAs(QUrl::fromLocalFile(path), true));
            QVERIFY(tabs.saveAs(QUrl::fromLocalFile(copy), false));
            QCOMPARE(readFile(copy), signature + "second edit\r\n");
            QCOMPARE(readFile(path), "newer disk version");
        }
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QCOMPARE(tabs.rowCount(), 1);
            QVERIFY(tabs.current()->recovered());
            QVERIFY(tabs.current()->fileUrl().isEmpty());
            QCOMPARE(tabs.current()->text(), untitled);
            QVERIFY(tabs.discardRecovery());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QCOMPARE(tabs.rowCount(), 1);
        QVERIFY(!tabs.modified());
        QVERIFY(tabs.current()->text().isEmpty());
    }

    void disableClearsCopiesAndPersists()
    {
        {
            EditorTabs tabs;
            tabs.startRecovery();
            tabs.current()->setText(untitled);
            QVERIFY(tabs.flushRecovery());
            QVERIFY(tabs.setRecoveryEnabled(false));
            QCOMPARE(tabs.current()->text(), untitled);
            QVERIFY(tabs.modified());
            tabs.current()->setText("edited while disabled");
            QVERIFY(!tabs.recoveryPending());
        }
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QVERIFY(!tabs.recoveryEnabled());
            QVERIFY(!tabs.modified());
            tabs.current()->setText(QString(4 * 1024 * 1024 + 1, 'x'));
            QVERIFY(!tabs.setRecoveryEnabled(true));
            QVERIFY(!tabs.recoveryEnabled());
            QVERIFY(!tabs.recoveryError().isEmpty());
        }
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QVERIFY(!tabs.recoveryEnabled());
            tabs.current()->setText("only this survives");
            QVERIFY(tabs.setRecoveryEnabled(true));
            QVERIFY(tabs.flushRecovery());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(tabs.recoveryEnabled());
        QCOMPARE(tabs.rowCount(), 1);
        QCOMPARE(tabs.current()->text(), "only this survives");
    }

    void statisticsPreferencesSurviveRecoveryChanges()
    {
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        const StatisticsPreferences defaults{true, true, false, false, false, 200};
        const StatisticsPreferences custom{false, true, true, false, true, 50};
        const StatisticsPreferences hidden{false, false, false, false, false, 1000};
        {
            DraftStore store;
            QVERIFY(!store.setStatisticsPreferences(custom));
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(store.commit({{1, "saved draft"}}, true, 1));
            QVERIFY(store.setCodePreferences({2, false, true}));
        }
        {
            // An existing store with drafts and code settings has no statistics table.
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.statisticsPreferences(), defaults);
            QVERIFY(store.setStatisticsPreferences(custom));
            for (int speed : {49, 1001}) {
                auto invalid = defaults;
                invalid.wordsPerMinute = speed;
                QVERIFY(!store.setStatisticsPreferences(invalid));
            }
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.statisticsPreferences(), custom);
            QCOMPARE(drafts.value(1), "saved draft");
            QCOMPARE(selected, 1);
            QVERIFY(store.commit({}, false, 0));
            QCOMPARE(store.statisticsPreferences(), custom);
            QVERIFY(store.setStatisticsPreferences(hidden));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(!enabled);
            QVERIFY(drafts.isEmpty());
            QCOMPARE(store.statisticsPreferences(), hidden);
            QCOMPARE(store.codePreferences().width, 2);
            QVERIFY(store.commit({}, true, 0));
            QCOMPARE(store.statisticsPreferences(), hidden);
            QVERIFY(store.setStatisticsPreferences({}));
            QCOMPARE(store.statisticsPreferences(), defaults);
        }
    }

    void statisticsPreferencesRejectFailedAndInvalidWrites()
    {
        DraftStore store;
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        QVERIFY(store.open(drafts, enabled, selected));
        const StatisticsPreferences custom{true, false, false, true, true, 325};
        QVERIFY(store.setStatisticsPreferences(custom));
        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        const auto path = DraftStore::directoryPath() + "/drafts.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!store.setStatisticsPreferences({}));
        QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QCOMPARE(store.statisticsPreferences(), custom);
        for (const auto *update : {"UPDATE statistics SET wpm=0", "UPDATE statistics SET words=2"}) {
            QCOMPARE(sqlite3_exec(db, update, nullptr, nullptr, nullptr), SQLITE_OK);
            QCOMPARE(store.statisticsPreferences(), StatisticsPreferences{});
            QVERIFY(store.setStatisticsPreferences(custom));
            QCOMPARE(store.statisticsPreferences(), custom);
        }
    }

    void spellingPreferencesSurviveRecoveryChanges()
    {
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        const SpellingPreferences defaults{true, false, {}};
        const SpellingPreferences custom{true, true, "en_US-large"};
        const SpellingPreferences disabled{false, false, "de_DE"};
        {
            DraftStore store;
            QVERIFY(!store.setSpellingPreferences(custom));
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(store.commit({{1, "saved draft"}}, true, 1));
            QVERIFY(store.setStatisticsPreferences({true, false, false, true, false, 300}));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.spellingPreferences(), defaults);
            QVERIFY(store.setSpellingPreferences(custom));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.spellingPreferences(), custom);
            QCOMPARE(drafts.value(1), "saved draft");
            QCOMPARE(selected, 1);
            QVERIFY(store.commit({}, false, 0));
            QCOMPARE(store.spellingPreferences(), custom);
            QVERIFY(store.setSpellingPreferences(disabled));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(!enabled);
            QVERIFY(drafts.isEmpty());
            QCOMPARE(store.spellingPreferences(), disabled);
            QCOMPARE(store.statisticsPreferences().wordsPerMinute, 300);
            QVERIFY(store.commit({}, true, 0));
            QCOMPARE(store.spellingPreferences(), disabled);
            QVERIFY(store.setSpellingPreferences({}));
            QCOMPARE(store.spellingPreferences(), defaults);
        }
    }

    void spellingPreferencesRejectInvalidAndFailedWrites()
    {
        DraftStore store;
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        QVERIFY(store.open(drafts, enabled, selected));
        const SpellingPreferences custom{false, true, QString(64, u'a')};
        QVERIFY(store.setSpellingPreferences(custom));
        for (const auto &tag : QStringList{"../en", "-us", "3en", "en US", "é", "en\n", QString(65, u'a'),
                                           QStringLiteral("en\0US")})
            QVERIFY(!store.setSpellingPreferences({true, false, tag}));
        QCOMPARE(store.spellingPreferences(), custom);

        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        const auto path = DraftStore::directoryPath() + "/drafts.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!store.setSpellingPreferences({}));
        QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QCOMPARE(store.spellingPreferences(), custom);
        for (const auto *update : {"UPDATE spelling SET enabled=2", "UPDATE spelling SET code_mode=-1",
                                   "UPDATE spelling SET language='en'||char(0)||'US'"}) {
            QCOMPARE(sqlite3_exec(db, update, nullptr, nullptr, nullptr), SQLITE_OK);
            QCOMPARE(store.spellingPreferences(), SpellingPreferences{});
            QVERIFY(store.setSpellingPreferences(custom));
        }
    }

    void appearancePreferencesSurviveRecoveryChanges()
    {
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        const AppearancePreferences defaults{{{}, 16, 100, true}, {{}, 16, 100, false}};
        const AppearancePreferences custom{{"Écriture 日本語", 40, 200, false}, {"Mono [Test]", 10, 100, true}};
        {
            DraftStore store;
            QVERIFY(!store.setAppearancePreferences(custom));
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(store.commit({{1, "saved draft"}}, true, 1));
            QVERIFY(store.setSpellingPreferences({false, false, "fr_FR"}));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.appearancePreferences(), defaults);
            QVERIFY(store.setAppearancePreferences(custom));
        }
        auto changed = custom;
        changed.regular = {QString(128, u'文'), 17, 125, true};
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QCOMPARE(store.appearancePreferences(), custom);
            QCOMPARE(drafts.value(1), "saved draft");
            QCOMPARE(selected, 1);
            QVERIFY(store.commit({}, false, 0));
            QCOMPARE(store.appearancePreferences(), custom);
            QVERIFY(store.setAppearancePreferences(changed));
        }
        {
            DraftStore store;
            QVERIFY(store.open(drafts, enabled, selected));
            QVERIFY(!enabled);
            QVERIFY(drafts.isEmpty());
            QCOMPARE(store.appearancePreferences(), changed);
            QCOMPARE(store.spellingPreferences().language, "fr_FR");
            QVERIFY(store.setAppearancePreferences({}));
            QCOMPARE(store.appearancePreferences(), defaults);
        }
    }

    void appearancePreferencesRejectInvalidAndFailedWrites()
    {
        DraftStore store;
        DraftStore::Records drafts;
        bool enabled;
        qint64 selected;
        QVERIFY(store.open(drafts, enabled, selected));
        const AppearancePreferences custom{{"Book", 18, 130, true}, {"Mono", 13, 110, false}};
        QVERIFY(store.setAppearancePreferences(custom));
        for (const EditorAppearance &invalid : QList<EditorAppearance>{
                 {"Bad\nName"}, {QStringLiteral("hide\0suffix")}, {QString(1, QChar(0xd800))},
                 {QString(129, u'a')}, {" "}, {"Bad\u2028Name"}, {"Bad\u202eName"},
                 {{}, 9}, {{}, 41}, {{}, 16, 99}, {{}, 16, 201}}) {
            QVERIFY(!store.setAppearancePreferences({invalid, {}}));
            QVERIFY(!store.setAppearancePreferences({{}, invalid}));
        }
        QCOMPARE(store.appearancePreferences(), custom);

        sqlite3 *db = nullptr;
        const auto close = qScopeGuard([&] { sqlite3_close(db); });
        const auto path = DraftStore::directoryPath() + "/drafts.sqlite3";
        QCOMPARE(sqlite3_open(QFile::encodeName(path), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY(!store.setAppearancePreferences({}));
        QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        QCOMPARE(store.appearancePreferences(), custom);
        for (const auto *update : {"UPDATE appearance SET size=4294967312", "UPDATE appearance SET code_spacing=99",
                                   "UPDATE appearance SET wrap=2", "UPDATE appearance SET code_wrap=-1",
                                   "UPDATE appearance SET family=CAST(x'FF' AS TEXT)",
                                   "UPDATE appearance SET code_family='A'||char(0)||'B'"}) {
            QCOMPARE(sqlite3_exec(db, update, nullptr, nullptr, nullptr), SQLITE_OK);
            QCOMPARE(store.appearancePreferences(), AppearancePreferences{});
            QVERIFY(store.setAppearancePreferences(custom));
            QCOMPARE(store.appearancePreferences(), custom);
        }
    }

    void concurrentSessionKeepsBothEdits()
    {
        const auto path = home.filePath("shared.txt");
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(writeFile(path, "original"));
        {
            EditorTabs second;
            {
                EditorTabs first;
                first.startRecovery();
                QVERIFY(first.openFile(url));
                first.current()->setText("older draft");
                QVERIFY(first.flushRecovery());
                second.startRecovery();
                QVERIFY(!second.recoveryError().isEmpty());
                QVERIFY(second.openFile(url));
                second.current()->setText("newer draft");
                QVERIFY(!second.flushRecovery());
            }
            QVERIFY(second.flushRecovery());
            QCOMPARE(second.rowCount(), 2);
            QCOMPARE(second.current()->text(), "newer draft");
            second.setCurrentIndex(1);
            QCOMPARE(second.current()->text(), "older draft");
            QVERIFY(!second.current()->save());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QCOMPARE(tabs.rowCount(), 2);
        QCOMPARE(tabs.current()->text(), "newer draft");
        tabs.setCurrentIndex(0);
        QCOMPARE(tabs.current()->text(), "older draft");
        QCOMPARE(readFile(path), "original");
    }

    void recoversLastCommitAfterInterruptedWrite()
    {
        {
            EditorTabs tabs;
            tabs.startRecovery();
            tabs.current()->setText(untitled);
            QVERIFY(tabs.flushRecovery());
        }
        const auto dbPath = DraftStore::directoryPath() + "/drafts.sqlite3";
        interruptEditor(dbPath, "--interrupt-write");
        QVERIFY(QFile::exists(dbPath + "-journal"));
        EditorTabs recovered;
        recovered.startRecovery();
        QVERIFY(recovered.recoveryError().isEmpty());
        QCOMPARE(recovered.current()->text(), untitled);
    }

    void checkpointsDuringContinuousTyping()
    {
        QString latest;
        {
            EditorTabs tabs;
            tabs.startRecovery();
            tabs.current()->setText("begin");
            QTimer typing;
            connect(&typing, &QTimer::timeout, this, [&] {
                tabs.current()->setText(tabs.current()->text() + 'x');
            });
            // Another keystroke can run in the same event loop turn as the
            // checkpoint. Observe completion at the signal itself.
            connect(&tabs, &EditorTabs::recoveryChanged, this, [&] {
                if (!tabs.recoveryPending())
                    typing.stop();
            });
            typing.start(100);
            QTRY_VERIFY_WITH_TIMEOUT(!typing.isActive(), 4200);
            QVERIFY(tabs.recoveryError().isEmpty());
            latest = tabs.current()->text();
            QVERIFY(latest.size() > 20);
        }
        EditorTabs recovered;
        recovered.startRecovery();
        QCOMPARE(recovered.current()->text(), latest);
    }

    void lockedDatabasePreservesCheckpointAndSupportsRetry()
    {
        const auto dbPath = DraftStore::directoryPath() + "/drafts.sqlite3";
        {
            EditorTabs tabs;
            tabs.startRecovery();
            tabs.current()->setText("first");
            QVERIFY(tabs.flushRecovery());
            struct stat info{};
            QVERIFY(!::stat(QFile::encodeName(DraftStore::directoryPath()), &info));
            QCOMPARE(info.st_mode & 0777, 0700);
            QVERIFY(!::stat(QFile::encodeName(dbPath), &info));
            QCOMPARE(info.st_mode & 0777, 0600);
            sqlite3 *db = nullptr;
            QCOMPARE(sqlite3_open(QFile::encodeName(dbPath), &db), SQLITE_OK);
            const auto close = qScopeGuard([&] { sqlite3_close(db); });
            QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
            tabs.current()->setText("second");
            QVERIFY(!tabs.flushRecovery());
            QVERIFY(tabs.recoveryPending());
            QVERIFY(!tabs.recoveryError().isEmpty());
            QVERIFY(!tabs.setRecoveryEnabled(false));
            QVERIFY(tabs.recoveryEnabled());
            QVERIFY(!tabs.discardRecovery());
            QCOMPARE(tabs.current()->text(), "second");
            QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
            QVERIFY(tabs.flushRecovery());
            QVERIFY(tabs.recoveryError().isEmpty());
            QVERIFY(!tabs.recoveryPending());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QCOMPARE(tabs.current()->text(), "second");
    }

    void isolateOversizedAndDamagedDrafts()
    {
        {
            EditorTabs tabs;
            tabs.startRecovery();
            for (int i = 0; i < 24; ++i) {
                if (i)
                    tabs.newTab();
                tabs.current()->setText(QString::number(i));
            }
            QVERIFY(tabs.flushRecovery());
            tabs.current()->setText(QString(4 * 1024 * 1024 + 1, 'x'));
            tabs.setCurrentIndex(0);
            tabs.current()->setText("updated independently");
            QVERIFY(!tabs.flushRecovery());
            QVERIFY(!tabs.recoveryError().isEmpty());
        }
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QCOMPARE(tabs.rowCount(), 24);
            QCOMPARE(tabs.current()->text(), "updated independently");
            tabs.setCurrentIndex(23);
            QCOMPARE(tabs.current()->text(), "23");
        }
        const auto dbPath = DraftStore::directoryPath() + "/drafts.sqlite3";
        sqlite3 *db = nullptr;
        QCOMPARE(sqlite3_open(QFile::encodeName(dbPath), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "UPDATE drafts SET data=x'00' WHERE id=2", nullptr, nullptr, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_close(db), SQLITE_OK);
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QCOMPARE(tabs.rowCount(), 23);
            QVERIFY(!tabs.recoveryError().isEmpty());
            tabs.newTab();
            tabs.current()->setText("extra");
            QVERIFY(!tabs.flushRecovery());
            tabs.closeTab(0);
            QVERIFY(tabs.flushRecovery());
        }
        EditorTabs tabs;
        tabs.startRecovery();
        QCOMPARE(tabs.rowCount(), 23);
        QCOMPARE(tabs.current()->text(), "extra");
        QVERIFY(tabs.setRecoveryEnabled(false));
        QVERIFY(tabs.recoveryError().isEmpty());
    }

    void rejectsSharedAndLinkedStorage()
    {
        const auto path = DraftStore::directoryPath();
        QVERIFY(QDir().mkpath(path));
        QVERIFY(!::chmod(QFile::encodeName(path), 0755));
        EditorTabs tabs;
        tabs.startRecovery();
        QVERIFY(!tabs.recoveryError().isEmpty());
        QVERIFY(!::chmod(QFile::encodeName(path), 0700));
        const auto unrelated = home.filePath("unrelated.txt");
        QVERIFY(writeFile(unrelated, "preserve"));
        QVERIFY(QFile::link(unrelated, path + "/drafts.sqlite3"));
        tabs.current()->setText("private");
        QVERIFY(!tabs.flushRecovery());
        QCOMPARE(readFile(unrelated), "preserve");
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 2 && qEnvironmentVariableIsSet("NOTEPADD_TEST_INPUT")) {
        const auto path = qEnvironmentVariable("NOTEPADD_TEST_INPUT");
        if (QByteArrayView(argv[1]) == "--interrupt-write")
            return interruptibleWrite(path);
        if (QByteArrayView(argv[1]) == "--saved-note")
            return saveNoteUntilKilled();
        return editUntilKilled(path, QByteArrayView(argv[1]) == "--resume");
    }
    NotepaddRecoveryTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "notepadd_recovery_test.moc"
