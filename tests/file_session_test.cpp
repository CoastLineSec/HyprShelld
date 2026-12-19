#include "files/file_session.h"
#include "files/file_preferences.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class FileSessionTest : public QObject {
    Q_OBJECT
    FileSession session;
    const QDir home = QDir::home();
    const QString state = qEnvironmentVariable("XDG_STATE_HOME") + "/hyprshelld/files/tabs.json";
    const QVariantMap restore{{"startup", "restore"}};
    const QString first = home.filePath("Documents");
    const QString second = home.filePath("Pictures");
    const QString hidden = home.filePath(".private");
    const QString link = home.filePath("Shortcut");

    static QVariantMap tab(const QString &location, const QString &other = {}, bool secondary = false)
    {
        return {{"location", location}, {"other", other}, {"secondary", secondary}};
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.mkpath(first));
        QVERIFY(home.mkpath(second));
        QVERIFY(home.mkpath(hidden));
        QVERIFY(QFile::link(first, link));
    }

    void cleanup()
    {
        QVERIFY(FileSession::clear());
        QVERIFY(!QFile::exists(state));
    }

    void startupIsOptIn()
    {
        QVERIFY(session.startup({}).isEmpty());
        QVERIFY(!session.save({{"startup", "home"}}, {tab(first)}, 0));
        QVERIFY(!QFile::exists(state));
        QVERIFY(session.save(restore, {tab(first)}, 0));
        QVERIFY(session.startup({{"startup", "home"}}).isEmpty());
        const auto saved = session.startup({{"startup", "folder"}, {"startupFolder", second}});
        QCOMPARE(saved.value("tabs").toList(), QVariantList{tab(second)});
        QVERIFY(session.startup({{"startup", "folder"}, {"startupFolder", hidden}}).isEmpty());
        QCOMPARE(session.startup(restore).value("tabs").toList(), QVariantList{tab(first)});
    }

    void settingsOptOutWinsDuringClose()
    {
        FilePreferences settings;
        QVERIFY(settings.apply({{"startup", "restore"}}));
        FilePreferences window;
        QVERIFY(window.saveSession({tab(first)}, 0));
        QVERIFY(QFile::exists(state));

        // The event loop has not delivered the watcher change to the window.
        QVERIFY(settings.apply({{"startup", "home"}}));
        QVERIFY(!QFile::exists(state));
        QCOMPARE(window.values().value("startup").toString(), "restore");
        QVERIFY(window.saveSession({tab(second)}, 0));
        QVERIFY(!QFile::exists(state));
    }

    void localFoldersOnly()
    {
        QVERIFY(FileSession::localFolder(home.path()));
        QVERIFY(FileSession::localFolder(first));
        const QStringList invalid{"", "Documents", "smb://nas/share", "/run/user/1000/gvfs/share", "/proc",
                                  first + "/../Pictures", first + '/', first + QChar::Null, link, hidden,
                                  home.filePath("missing"), QString(5000, 'a')};
        for (const auto &path : invalid)
            QVERIFY2(!FileSession::localFolder(path), qPrintable(path));
        QCOMPARE(session.available(tab(link, second, true)), tab(second));
        QCOMPARE(session.available(tab(first, hidden, true)), tab(first));
        QVERIFY(session.available(tab(link, hidden)).isEmpty());
    }

    void roundTripAndPrivacy()
    {
        auto entry = tab(first, second, true);
        entry["selection"] = "Sensitive document";
        QVERIFY(session.save(restore, {tab(hidden), tab(second), entry, tab(link, first), tab("smb://nas")}, 2));
        QFile file(state);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto data = file.readAll();
        QVERIFY(!data.contains("Sensitive document"));
        QVERIFY(!data.contains("smb://"));
        QVERIFY(!data.contains(".private"));
        QVERIFY(!data.contains("Shortcut"));
        QVERIFY(!(file.permissions() & (QFile::ReadOther | QFile::ReadGroup | QFile::WriteOther | QFile::WriteGroup)));
        const auto saved = FileSession().startup(restore);
        QCOMPARE(saved.value("current").toInt(), 1);
        QCOMPARE(saved.value("tabs").toList(), QVariantList({tab(second), tab(first, second, true), tab(first)}));
        QVERIFY(session.save(restore, {tab(hidden), tab(link)}, 0));
        QVERIFY(!QFile::exists(state));
    }

    void recheckFoldersAfterRestart()
    {
        const auto path = home.filePath("Temporary");
        QVERIFY(home.mkpath(path));
        QVERIFY(session.save(restore, {tab(path), tab(first, path, true)}, 1));
        QVERIFY(home.rmdir(path));
        QVERIFY(QFile::link(second, path));
        const auto saved = session.startup(restore);
        QCOMPARE(saved.value("tabs").toList(), QVariantList{tab(first)});
        QCOMPARE(saved.value("current").toInt(), 0);
    }

    void limitsAndInvalidData()
    {
        QVariantList entries(48, tab(first));
        QVERIFY(session.save(restore, entries, 47));
        QCOMPARE(session.startup(restore).value("tabs").toList(), entries);
        QVERIFY(!session.save(restore, entries, -1));
        QVERIFY(!session.save(restore, entries, 48));
        entries.append(tab(second));
        QVERIFY(!session.save(restore, entries, 48));
        QCOMPARE(session.startup(restore).value("current").toInt(), 47);

        const QVariantMap oversized{{"version", 1}, {"tabs", entries}, {"current", 0}};
        const QVariantMap valid{{"version", 1}, {"tabs", QVariantList{tab(first)}}, {"current", 0}};
        for (const auto &data : {QByteArray("{bad"), QJsonDocument::fromVariant(oversized).toJson(),
                                 QByteArray(524288, ' ') + QJsonDocument::fromVariant(valid).toJson()}) {
            QFile file(state);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(data), data.size());
            file.close();
            QVERIFY(session.startup(restore).isEmpty());
        }
    }

    void unsafeStateFile()
    {
        QVERIFY(session.save(restore, {tab(first)}, 0));
        QVERIFY(QFile::setPermissions(state, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup));
        QVERIFY(session.startup(restore).isEmpty());
        QVERIFY(!session.save(restore, {tab(second)}, 0));
        const auto target = home.filePath("Elsewhere");
        QVERIFY(QFile::rename(state, target));
        QVERIFY(QFile::link(target, state));
        QVERIFY(!session.save(restore, {tab(second)}, 0));
        QVERIFY(!FileSession::clear());
        QVERIFY(QFile::remove(state));
        QVERIFY(QFile::exists(target));
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    qputenv("HOME", temp.filePath("home").toUtf8());
    qputenv("XDG_STATE_HOME", temp.filePath("state").toUtf8());
    qputenv("XDG_CONFIG_HOME", temp.filePath("config").toUtf8());
    QCoreApplication app(argc, argv);
    FileSessionTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "file_session_test.moc"
