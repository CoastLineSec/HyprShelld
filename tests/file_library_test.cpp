#include "files/file_library.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class LibraryTest : public QObject {
    Q_OBJECT

    static bool createFile(const QString &path, QDate modified)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly)
            && file.setFileTime(QDateTime(modified, QTime(12, 0)), QFileDevice::FileModificationTime);
    }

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

    void brokenHistoryIsPreserved()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        const auto folder = tmp.filePath("state/hyprshelld/files");
        QVERIFY(QDir().mkpath(folder));
        QFile file(folder + "/library.json");
        const QByteArray bytes = R"({"version":1,"remember":"disabled","recent":"damaged","favorite":{}})";
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        FileLibrary library;
        library.setEnabled(true);
        QVERIFY(!library.remember());
        library.find("favorite", {}, {});
        QVERIFY(!library.message().isEmpty());
        QVERIFY(!library.save("favorite", tmp.path()));
        library.history(true, true);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }

    void externalHistoryChange()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        qputenv("HOME", tmp.path().toUtf8());
        FileLibrary first;
        first.setEnabled(true);
        first.history(true, false);
        QVERIFY(first.remember());
        FileLibrary other;
        other.setEnabled(true);
        other.history(false, true);
        QVERIFY(other.save("favorite", tmp.path()));
        first.opened(tmp.filePath("private.txt"));
        FileLibrary check;
        check.setEnabled(true);
        QVERIFY(!check.remember());
        check.find("recent", {}, {});
        QVERIFY(check.results().isEmpty());
        check.find("favorite", {}, {});
        QCOMPARE(check.results().size(), 1);
        QVERIFY(!first.message().isEmpty());
        QVERIFY(!first.remember());
        QVERIFY(first.save("favorite", tmp.filePath("Documents")));
    }

    void independentPanes()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        FileLibrary library;
        library.setEnabled(true);
        QObject owner;
        auto *first = qobject_cast<FileLibrary *>(library.createPane(&owner));
        auto *second = qobject_cast<FileLibrary *>(library.createPane(&owner));
        QVERIFY(first && second);
        QVERIFY(createFile(tmp.filePath("notes.txt"), QDate::currentDate()));
        QVERIFY(createFile(tmp.filePath("photo.jpg"), QDate::currentDate()));
        for (int i = 0; i < 80; ++i) {
            first->find("search", tmp.path(), i % 2 ? "notes" : "photo");
            second->find("search", tmp.path(), i % 2 ? "photo" : "notes");
        }
        QTRY_VERIFY(!first->busy() && !second->busy());
        QCOMPARE(first->results().size(), 1);
        QCOMPARE(first->results().first().toMap()["name"], "notes.txt");
        QCOMPARE(second->results().first().toMap()["name"], "photo.jpg");
        second->cancel();
        second->find("favorite", {}, {});
        QVERIFY(first->save("favorite", tmp.path()));
        QCOMPARE(second->results().size(), 1);
        second->remove(second->results().first().toMap());
        QVERIFY(second->results().isEmpty());
        QCOMPARE(first->results().size(), 1);
        first->history(true, false);
        QVERIFY(second->remember());
        QVERIFY(library.remember());
        library.setEnabled(false);
        QVERIFY(first->results().isEmpty());
        QVERIFY(!second->remember());
    }

    void recursiveTypes()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        FileLibrary library;
        library.setEnabled(true);
        QVERIFY(QDir(tmp.path()).mkpath("Travel/.hidden"));
        const QMap<QString, QString> samples{{"folder", "Travel"}, {"image", "Travel/Sunset.JPG"},
                                            {"video", "Travel/Morning.mp4"}, {"audio", "Travel/Storm.mp3"},
                                            {"document", "Travel/Trip.pdf"}, {"archive", "Travel/Trip.zip"}};
        const auto today = QDate::currentDate();
        for (auto it = samples.cbegin(); it != samples.cend(); ++it)
            if (it.key() != "folder")
                QVERIFY(createFile(tmp.filePath(it.value()), today));
        QVERIFY(createFile(tmp.filePath("Travel/.hidden/Extra.JPG"), today));
        QVERIFY(createFile(tmp.filePath("Travel/.Extra.JPG"), today));
        QVERIFY(QFile::link(tmp.filePath("Travel/Sunset.JPG"), tmp.filePath("Extra.JPG")));
        QVERIFY(QFile::link(tmp.filePath("Travel"), tmp.filePath("Linked")));
        for (auto it = samples.cbegin(); it != samples.cend(); ++it) {
            library.find("search", tmp.path(), {}, {{"type", it.key()}});
            QTRY_VERIFY(!library.busy());
            QCOMPARE(library.results().size(), 1);
            QCOMPARE(library.results().first().toMap()["path"], tmp.filePath(it.value()));
        }
        library.find("search", tmp.path(), "trip", {{"type", "image"}});
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.results().isEmpty());
        library.find("search", tmp.path(), {}, {{"type", "any"}, {"date", "any"}});
        QVERIFY(!library.busy());
        QVERIFY(library.results().isEmpty());
    }

    void dateFilters()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        FileLibrary library;
        library.setEnabled(true);
        const auto today = QDate::currentDate();
        for (int age : {-1, 0, 6, 7, 29, 30, 364, 365})
            QVERIFY(createFile(tmp.filePath(QString::number(age) + ".txt"), today.addDays(-age)));
        const QMap<QString, int> counts{{"today", 1}, {"week", 2}, {"month", 4}, {"year", 6}};
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            library.find("search", tmp.path(), {}, {{"date", it.key()}});
            QTRY_VERIFY(!library.busy());
            QCOMPARE(library.results().size(), it.value());
        }
        const auto from = today.addDays(-7).toString(Qt::ISODate);
        const auto through = today.addDays(-6).toString(Qt::ISODate);
        library.find("search", tmp.path(), {}, {{"date", "custom"}, {"from", from}, {"through", through}});
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.results().size(), 2);
        library.find("search", tmp.path(), {}, {{"date", "custom"}, {"from", through}});
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.results().size(), 3);
        library.find("search", tmp.path(), "7", {{"date", "custom"}, {"through", from}, {"type", "document"}});
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.results().size(), 1);
        QCOMPARE(library.results().first().toMap()["name"], "7.txt");
    }

    void invalidFilters()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        FileLibrary library;
        library.setEnabled(true);
        const QList<QVariantMap> invalid{
            {{"type", "other"}}, {{"type", true}}, {{"date", "unknown"}}, {{"date", "custom"}},
            {{"date", "custom"}, {"from", "2025-02-29"}}, {{"through", "2026-12-02"}},
            {{"date", "custom"}, {"from", "2026-12-03"}, {"through", "2026-12-02"}},
            {{"date", "custom"}, {"through", "2026-02-28junk"}}, {{"content", "example"}}
        };
        for (const auto &filter : invalid) {
            library.find("search", tmp.path(), "trip", filter);
            QVERIFY(!library.busy());
            QVERIFY(!library.message().isEmpty());
            QVERIFY(!library.save("saved", tmp.path(), "trip", filter));
        }
        QVERIFY(!library.save("saved", tmp.path(), {}, {{"type", "any"}}));
        QVERIFY(!library.save("favorite", tmp.path(), {}, {{"type", "image"}}));
        library.find("saved", {}, {});
        QVERIFY(library.results().isEmpty());
    }

    void savedFilters()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_STATE_HOME", tmp.filePath("state").toUtf8());
        const QString root = tmp.filePath("state/hyprshelld/files");
        QVERIFY(QDir().mkpath(root));
        const QVariantMap old{{"kind", "saved"}, {"path", tmp.path()}, {"label", "trip"}, {"name", "Photos"}};
        auto invalid = old;
        invalid["filters"] = QVariantMap{{"date", "unknown"}};
        const QVariantMap initial{{"version", 1}, {"saved", QVariantList{old, invalid}}};
        QFile state(root + "/library.json");
        QVERIFY(state.open(QIODevice::WriteOnly));
        QVERIFY(state.write(QJsonDocument::fromVariant(initial).toJson()) > 0);
        state.close();

        FileLibrary library;
        library.setEnabled(true);
        library.find("saved", {}, {});
        QCOMPARE(library.results(), QVariantList{old});
        QVERIFY(!library.message().isEmpty());
        const QVariantMap relative{{"type", "image"}, {"date", "week"}};
        const QVariantMap absolute{{"type", "document"}, {"date", "custom"}, {"from", "2024-02-29"}};
        QVERIFY(library.save("saved", tmp.path(), "trip", relative));
        QVERIFY(library.save("saved", tmp.path(), "trip", relative));
        QVERIFY(library.save("saved", tmp.path(), {}, absolute));
        FileLibrary reopened;
        reopened.setEnabled(true);
        reopened.find("saved", {}, {});
        QCOMPARE(reopened.results().size(), 3);
        QCOMPARE(reopened.results().at(0).toMap()["filters"].toMap(), absolute);
        QCOMPARE(reopened.results().at(1).toMap()["filters"].toMap(), relative);
        QCOMPARE(reopened.results().at(2).toMap(), old);
        reopened.remove(reopened.results().at(1).toMap());
        reopened.find("saved", {}, "trip");
        QCOMPARE(reopened.results(), QVariantList{old});
    }
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "file_library_test.moc"
