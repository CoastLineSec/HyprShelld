#include "files/file_library.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class LibraryTest : public QObject {
    Q_OBJECT
private slots:
    void bookmarksAndSearch()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        qputenv("HOME", tmp.path().toUtf8());
        FileLibrary library;
        library.setEnabled(true);
        const auto file = tmp.filePath("Holiday.JPG");
        QVERIFY(QFile(file).open(QIODevice::WriteOnly));
        QVERIFY(QFile(tmp.filePath(".Holiday.txt")).open(QIODevice::WriteOnly));
        QVERIFY(QFile::link(file, tmp.filePath("Holiday link")));
        QVERIFY(!library.remember());
        library.opened(file);
        library.find("recent", {}, {});
        QVERIFY(library.results().isEmpty());
        library.history(true, false);
        library.opened(file);
        library.find("recent", {}, {});
        QCOMPARE(library.results().size(), 1);
        library.history(false, true);
        QVERIFY(library.save("tag", file, "Ideas"));
        QVERIFY(library.save("favorite", file));
        QVERIFY(library.save("favorite", file));
        QVERIFY(library.save("saved", tmp.path(), "holiday"));
        library.find("search", tmp.path(), "holiday");
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.results().size(), 1);
        QCOMPARE(library.results().first().toMap()["path"], file);
        library.find("search", tmp.path(), "h");
        library.cancel();
        FileLibrary reopened;
        reopened.setEnabled(true);
        reopened.find("recent", {}, {});
        QVERIFY(reopened.results().isEmpty());
        for (auto kind : {"tag", "favorite", "saved"}) {
            reopened.find(kind, {}, {});
            QCOMPARE(reopened.results().size(), 1);
            reopened.remove(reopened.results().first().toMap());
            QVERIFY(reopened.results().isEmpty());
        }
        QVERIFY(QFile::exists(file));
    }
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "file_library_test.moc"
