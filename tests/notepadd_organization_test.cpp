#include "notepadd/editor_tabs.h"
#include "notepadd/note_library.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld;

namespace {
QVariant role(const NoteLibrary &library, const QByteArray &name, int row = 0)
{
    return library.data(library.index(row), library.roleNames().key(name));
}

QStringList titles(const NoteLibrary &library)
{
    QStringList result;
    for (int i = 0; i < library.count(); ++i)
        result.append(role(library, "title", i).toString());
    return result;
}

NoteLibrary::Image picture()
{
    return {QUuid::createUuid().toString(QUuid::WithoutBraces), QByteArray("a\0b", 3), "image/png"};
}
} // namespace

class NotepaddOrganizationTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

private slots:
    void init()
    {
        QVERIFY(home.isValid());
        const auto root = home.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        for (const auto *name : {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_RUNTIME_DIR"})
            QVERIFY(qputenv(name, root.toUtf8()));
        QVERIFY(qputenv("XDG_STATE_HOME", (root + "/state").toUtf8()));
        QCOMPARE(NoteLibrary::directoryPath(), root + "/hyprshelld/notepadd");
    }

    void labelsSurviveAutosaveAndRestart()
    {
        QString id, version, revision;
        {
            EditorTabs tabs;
            tabs.startRecovery();
            QVERIFY(tabs.createNote("Journal"));
            auto *doc = tabs.current();
            auto &library = *tabs.library();
            QSignalSpy pending(&library, &NoteLibrary::pendingChange);
            id = doc->noteId();
            const auto before = doc->noteRevision();
            QVERIFY(role(library, "labelVersion").toString().isEmpty());
            QVERIFY(library.changeLabel(false, {}, "Trips"));
            doc->setText("Still typing");
            QVERIFY(library.organize(id, {}, "Trips", {"#Summer"}));
            version = role(library, "labelVersion").toString();
            QVERIFY(!version.isEmpty());
            QCOMPARE(role(library, "revision"), before);
            QVERIFY(doc->modified());
            QTRY_VERIFY(!doc->modified());
            QVERIFY(doc->noteRevision() != before);
            QCOMPARE(role(library, "labelVersion"), version);
            QVERIFY(tabs.pinNote(id, doc->noteRevision(), true));
            revision = doc->noteRevision();
            QCOMPARE(role(library, "labelVersion"), version);
            QCOMPARE(role(library, "folderName"), "Trips");
            QCOMPARE(role(library, "noteTags").toStringList(), QStringList{"Summer"});
            QVERIFY(library.setView("Trips", "Summer", true, "title-desc"));
            QCOMPARE(library.count(), 0);
            QVERIFY(pending.isEmpty());
        }
        NoteLibrary reopened;
        QVERIFY(reopened.open());
        QCOMPARE(reopened.sortOrder(), "title-desc");
        QVERIFY(reopened.folderFilter().isEmpty());
        QVERIFY(reopened.tagFilter().isEmpty());
        QVERIFY(!reopened.picturesOnly());
        QCOMPARE(reopened.count(), 1);
        QCOMPARE(role(reopened, "labelVersion"), version);
        QCOMPARE(role(reopened, "folderName"), "Trips");
        QCOMPARE(role(reopened, "noteTags").toStringList(), QStringList{"Summer"});
        const auto restored = reopened.read(id);
        QVERIFY(restored && restored->pinned);
        QCOMPARE(restored->revision, revision);
        QCOMPARE(restored->text, "Still typing");
    }

    void rejectStaleLabelsWithoutBlockingText()
    {
        NoteLibrary a, b;
        QVERIFY(a.open());
        const auto note = a.create("Plan", "draft");
        QVERIFY(note);
        QVERIFY(a.changeLabel(false, {}, "Work"));
        QVERIFY(a.organize(note->id, {}, "Work", {"Urgent"}));
        const auto version = role(a, "labelVersion").toString();
        QVERIFY(!version.isEmpty());
        QVERIFY(b.open());
        QVERIFY(b.organize(note->id, version, {}, {"Ready"}));
        const auto next = role(b, "labelVersion").toString();
        QVERIFY(!next.isEmpty() && next != version);
        QVERIFY(!a.organize(note->id, version, "Work", {"Stale"}));
        QVERIFY(!a.error().isEmpty());
        QVERIFY(!a.organize(note->id, {}, {}, {}));
        // A pending text save from the first session must keep the new labels.
        auto edit = *note;
        edit.text = "final";
        const auto saved = a.update(edit);
        QVERIFY(saved);
        QVERIFY(a.open());
        QCOMPARE(role(a, "labelVersion"), next);
        QCOMPARE(role(a, "noteTags").toStringList(), QStringList{"Ready"});
        QVERIFY(role(a, "folderName").toString().isEmpty());
        QCOMPARE(a.tags(), QStringList{"Ready"});
        QVERIFY(a.remove(saved->id, saved->revision));
        QVERIFY(a.tags().isEmpty());
        QCOMPARE(a.folders(), QStringList{"Work"});
        QVERIFY(!b.organize(note->id, next, "Work", {"Gone"}));
    }

    void renameAndRemoveLabelsKeepNotes()
    {
        NoteLibrary library;
        QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(library.open());
        QVERIFY(library.changeLabel(false, {}, "Drafts"));
        const auto first = library.create("One", "original");
        QVERIFY(first);
        QVERIFY(library.organize(first->id, {}, "Drafts", {"Todo"}));
        QVERIFY(library.setView("Drafts", "Todo", false, "title"));
        const auto second = library.create("Two", "new");
        QVERIFY(second);
        QCOMPARE(library.count(), 2);
        QCOMPARE(role(library, "folderName", 1), "Drafts");
        QCOMPARE(role(library, "noteTags", 1).toStringList(), QStringList{"Todo"});
        const auto before = role(library, "labelVersion", 1).toString();
        QVERIFY(!before.isEmpty());
        QVERIFY(library.setView({}, {}, false, "title"));
        QVERIFY(library.changeLabel(false, "Drafts", "Filed"));
        QVERIFY(library.changeLabel(true, "Todo", "Done"));
        QCOMPARE(library.folders(), QStringList{"Filed"});
        QCOMPARE(library.tags(), QStringList{"Done"});
        QVERIFY(!library.organize(second->id, before, {}, {}));
        for (int row = 0; row < 2; ++row) {
            QCOMPARE(role(library, "folderName", row), "Filed");
            QCOMPARE(role(library, "noteTags", row).toStringList(), QStringList{"Done"});
        }
        QVERIFY(library.changeLabel(false, "Filed", {}));
        QVERIFY(library.setView("*", "Done", false, "title"));
        QCOMPARE(library.count(), 2);
        QVERIFY(library.changeLabel(true, "Done", {}));
        QVERIFY(library.setView("*", {}, false, "title"));
        QVERIFY(library.folders().isEmpty());
        QVERIFY(library.tags().isEmpty());
        QCOMPARE(titles(library), QStringList({"One", "Two"}));
        for (const auto &original : {*first, *second}) {
            const auto kept = library.read(original.id);
            QVERIFY(kept);
            QCOMPARE(kept->revision, original.revision);
            QCOMPARE(kept->text, original.text);
        }
    }

    void limitsAndNormalization()
    {
        NoteLibrary library;
        QVERIFY(library.open());
        const auto note = library.create("Keep", "text");
        QVERIFY(note);
        for (const auto &name : QStringList{"*", "two,parts", "two\nlines", QString(49, 'x')})
            QVERIFY(!library.changeLabel(false, {}, name));
        QVERIFY(library.folders().isEmpty());
        QVERIFY(library.changeLabel(false, {}, "  Cafe\u0301  "));
        QCOMPARE(library.folders(), QStringList{"Café"});
        QVERIFY(library.organize(note->id, {}, "CAFÉ", {"  #Hike  ", "HIKE"}));
        QCOMPARE(library.folders(), QStringList{"Café"});
        QCOMPARE(library.tags(), QStringList{"Hike"});
        const auto version = role(library, "labelVersion").toString();
        QStringList tags;
        for (int i = 0; i < 16; ++i)
            tags.append(QString("tag%1").arg(i));
        QVERIFY(!library.organize(note->id, version, {}, tags + QStringList{"extra"}));
        for (const auto &name : QStringList{"one,two", "line\tbreak", QString(49, 'x')})
            QVERIFY(!library.organize(note->id, version, {}, {"valid", name}));
        QCOMPARE(role(library, "labelVersion"), version);
        QCOMPARE(library.tags(), QStringList{"Hike"});
        QCOMPARE(role(library, "folderName"), "Café");
        QVERIFY(library.organize(note->id, version, "Café", tags));
        QCOMPARE(library.tags().size(), 16);
        QCOMPARE(role(library, "noteTags").toStringList().size(), 16);
    }

    void combinedFiltersAndCaptionSearch()
    {
        NoteLibrary library;
        QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(library.open());
        QVERIFY(library.changeLabel(false, {}, "Montréal"));
        auto match = library.create("Album", "day one");
        auto otherFolder = library.create("Postcard", "day two");
        auto otherTag = library.create("Map", "day three");
        QVERIFY(match && otherFolder && otherTag);
        QVERIFY(library.organize(match->id, {}, "Montréal", {"Travel"}));
        QVERIFY(library.organize(otherFolder->id, {}, {}, {"Travel"}));
        QVERIFY(library.organize(otherTag->id, {}, "Montréal", {"Routes"}));
        const auto first = picture(), second = picture();
        QVERIFY(library.addImages(otherFolder->id, otherFolder->revision, {picture()}));
        QVERIFY(library.addImages(otherTag->id, otherTag->revision, {picture()}));
        QVERIFY(library.setView({}, {}, false, "title"));
        library.setQuery("MONTRÉAL");
        QCOMPARE(titles(library), QStringList({"Album", "Map"}));
        library.setQuery("tRaVeL");
        QCOMPARE(titles(library), QStringList({"Album", "Postcard"}));
        library.setQuery({});
        QVERIFY(library.setView("Montréal", "Travel", true, "title"));
        QCOMPARE(library.folderFilter(), "Montréal");
        QCOMPARE(library.tagFilter(), "Travel");
        QVERIFY(library.picturesOnly());
        QCOMPARE(library.count(), 0);
        match = library.addImages(match->id, match->revision, {first, second});
        QVERIFY(match);
        QCOMPARE(titles(library), QStringList{"Album"});
        QCOMPARE(role(library, "pictureCount").toInt(), 2);
        library.setQuery("CAFÉ %_");
        QCOMPARE(library.count(), 0);
        match = library.setImageCaption(match->id, match->revision, second.id, "At Café %_");
        QVERIFY(match);
        QCOMPARE(titles(library), QStringList{"Album"});
        match->text = "Updated while searching";
        match = library.update(*match);
        QVERIFY(match);
        QCOMPARE(library.count(), 1);
        match = library.removeImage(match->id, match->revision, second.id);
        QVERIFY(match);
        QCOMPARE(library.count(), 0);
        library.setQuery({});
        QCOMPARE(role(library, "pictureCount").toInt(), 1);
        QVERIFY(library.removeImage(match->id, match->revision, first.id));
        QCOMPARE(library.count(), 0);
        QVERIFY(library.setView({}, {}, true, "title"));
        QCOMPARE(titles(library), QStringList({"Map", "Postcard"}));
    }

    void pinnedFirstInEverySort()
    {
        NoteLibrary library;
        QAbstractItemModelTester tester(&library, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(library.open());
        QCOMPARE(library.sortOrder(), "recent");
        auto pinned = library.create("Rome", {});
        QVERIFY(pinned);
        pinned->pinned = true;
        QVERIFY(library.update(*pinned));
        // The modified times have millisecond resolution.
        for (const auto *city : {"Zurich", "Athens", "Paris"}) {
            QTest::qWait(2);
            QVERIFY(library.create(city, {}));
        }
        QCOMPARE(titles(library), QStringList({"Rome", "Paris", "Athens", "Zurich"}));
        QVERIFY(library.setView({}, {}, false, "oldest"));
        QCOMPARE(titles(library), QStringList({"Rome", "Zurich", "Athens", "Paris"}));
        QVERIFY(library.setView({}, {}, false, "title"));
        QCOMPARE(titles(library), QStringList({"Rome", "Athens", "Paris", "Zurich"}));
        QVERIFY(library.setView({}, {}, false, "title-desc"));
        QCOMPARE(titles(library), QStringList({"Rome", "Zurich", "Paris", "Athens"}));
        QVERIFY(!library.setView({}, {}, true, "unknown"));
        QCOMPARE(library.sortOrder(), "title-desc");
        QVERIFY(!library.picturesOnly());
    }
};

QTEST_GUILESS_MAIN(NotepaddOrganizationTest)
#include "notepadd_organization_test.moc"
