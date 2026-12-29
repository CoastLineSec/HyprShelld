#include "file_preferences.h"
#include "document_scope_fixture.h"
#include "file_session.h"
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

class FilePreferencesTest : public QObject {
    Q_OBJECT
    QTemporaryDir temporary;
private slots:
    void initTestCase()
    {
        QVERIFY(temporary.isValid());
        qputenv("XDG_CONFIG_HOME", temporary.path().toUtf8());
        qputenv("XDG_STATE_HOME", temporary.filePath("state").toUtf8());
    }

    void launchIndependentSettings()
    {
        const auto runner = temporary.filePath("scope");
        QVERIFY(writeScopeRunner(runner));
        FilePreferences files(nullptr, {runner});
        files.openSettings();
        QVERIFY(files.error().isEmpty());
        QFile marker(runner + ".settings");
        QTRY_VERIFY(marker.size() > 0);
        QVERIFY(marker.open(QIODevice::ReadOnly));
        QCOMPARE(marker.readAll(), "--route settings.components.files --anchor files");
        QVERIFY(QFile::remove(runner));
        files.openSettings();
        QVERIFY(!files.error().isEmpty());
    }

    void persistence()
    {
        FilePreferences settings, files;
        QVERIFY(settings.error().isEmpty());
        QCOMPARE(settings.values()["startup"], "home");
        QCOMPARE(settings.values()["secretEnabled"], false);
        QCOMPARE(settings.values()["secretSidebar"], false);
        QCOMPARE(settings.values()["secretIdle"], 10);
        QVERIFY(settings.apply({{"secretEnabled", true}, {"secretSidebar", true}, {"secretIdle", 120}}));
        QTRY_COMPARE(files.values(), settings.values());
        QVERIFY(!settings.apply({{"secretIdle", 121}}));
        QVERIFY(!settings.apply({{"secretIdle", 0}}));
        QVERIFY(!settings.apply({{"secretEnabled", "true"}}));
        settings.reset();
        QCOMPARE(settings.values()["secretEnabled"], false);
        QCOMPARE(settings.values()["split"], false);
        QCOMPARE(settings.values()["remember"], false);
        QVERIFY(settings.apply({{"view", "grid"}, {"remember", true}, {"split", true}, {"videoLimit", 512}}));
        QTRY_COMPARE(files.values(), settings.values());
        QVERIFY(files.saveFolder(temporary.path(), {{"view", "gallery"}, {"zoom", 150}, {"permissions", true}}));
        QVERIFY(settings.apply({{"owner", true}}));
        QCOMPARE(settings.folderCount(), 1);
        QCOMPARE(files.forFolder(temporary.path())["zoom"], 150);
        FilePreferences reopened;
        QCOMPARE(reopened.forFolder(temporary.path())["view"], "gallery");
        QCOMPARE(reopened.forFolder(temporary.path())["owner"], true);
        QCOMPARE(reopened.forFolder("/")["view"], "grid");
        QVERIFY(reopened.apply({{"remember", false}}));
        QCOMPARE(reopened.forFolder(temporary.path())["view"], "grid");
        QVERIFY(reopened.apply({{"remember", true}}));
        reopened.resetFolder(temporary.path());
        QCOMPARE(reopened.folderCount(), 0);
        QVERIFY(reopened.saveFolder(temporary.path(), {{"sort", "modified"}}));
        reopened.clearFolders();
        QTRY_COMPARE(files.folderCount(), 0);
        reopened.reset();
        QCOMPARE(reopened.values()["view"], "list");
        QCOMPARE(reopened.values()["videoLimit"], 65536);
        const QFileInfo file(temporary.filePath("hyprshelld/files/preferences.json"));
        QVERIFY(file.isFile());
        QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
    }

    void validation()
    {
        FilePreferences settings;
        const auto original = settings.values();
        for (const auto &change : QList<QVariantMap>{{{"split", "true"}}, {{"view", "custom"}}, {{"zoom", 76}},
             {{"imageLimit", 97}}, {{"videoLimit", 65537}}, {{"videoLimit", 1.5}}, {{"searchDate", "custom"}},
             {{"startup", "folder"}}, {{"startup", "folder"}, {"startupFolder", "smb://nas/private"}}, {{"unknown", false}}}) {
            QVERIFY(!settings.apply(change));
            QVERIFY(!settings.error().isEmpty());
            QCOMPARE(settings.values(), original);
        }
        QVERIFY(settings.apply({{"remember", true}}));
        QVERIFY(!settings.saveFolder(temporary.path(), {{"split", true}}));
        QVERIFY(!settings.saveFolder("/run/user/test", {{"zoom", 75}}));
        QVERIFY(!settings.chooseFolder(QUrl("smb://nas/public")));
        QVERIFY(settings.chooseFolder(QUrl::fromLocalFile(temporary.path())));
        QCOMPARE(settings.values()["startupFolder"], temporary.path());
        QVERIFY(settings.apply({{"startup", "restore"}}));
        QVERIFY(settings.values()["startupFolder"].toString().isEmpty());
        const auto state = temporary.filePath("state/hyprshelld/files/tabs.json");
        QVERIFY(QDir().mkpath(QFileInfo(state).absolutePath()));
        QFile tabs(state);
        QVERIFY(tabs.open(QIODevice::WriteOnly));
        tabs.close();
        QVERIFY(tabs.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        settings.reset();
        QVERIFY(!tabs.exists());
    }

    void damagedFile()
    {
        QFile file(temporary.filePath("hyprshelld/files/preferences.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{broken");
        file.close();
        FilePreferences settings;
        QVERIFY(!settings.error().isEmpty());
        QVERIFY(!settings.apply({{"split", true}}));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "{broken");
    }
};
QTEST_GUILESS_MAIN(FilePreferencesTest)
#include "file_preferences_test.moc"
