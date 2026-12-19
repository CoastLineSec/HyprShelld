#include "files/drive_sync.h"
#include "files/drive_schedule.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Drives;
using Map = QVariantMap;

namespace {
bool write(const QString &name, const QByteArray &data)
{
    QFile file(name);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
QByteArray read(const QString &name)
{
    QFile file(name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

struct Drive {
    Map identity{{"provider", "nextcloud"}, {"adapter", "webdav"}, {"accountId", "account"},
                 {"id", "connection"}, {"generation", QUuid::createUuid().toString()}, {"name", "Example"}};
    QMap<QString, QByteArray> files;
    QMap<QString, QString> tags;
    QSet<QString> folders;
    int counter = 0;
    int uploads = 0;
    int requests = 0;
    bool valid = true;
    bool loseReply = false;
    bool revoke = false;
    bool incomplete = false;
    bool failRead = false;
    bool failWrite = false;
    QString race;

    void set(const QString &path, const QByteArray &bytes)
    {
        files[path] = bytes;
        tags[path] = QString("\"v%1\"").arg(++counter);
    }
    Map run(const Map &request)
    {
        const auto path = request.value("path").toString(), operation = request.value("operation").toString();
        const auto local = request.value("local").toString(), revision = request.value("revision").toString();
        const Map failure{{"ok", false}, {"error", "Unavailable"}};
        const Map success{{"ok", true}};
        ++requests;
        if (operation == "list") {
            if (incomplete)
                return failure;
            QVariantList children;
            auto add = [&](const QString &key, bool folder) {
                if (QFileInfo(key).absolutePath() != path)
                    return;
                children.append(Map{{"path", key}, {"name", QFileInfo(key).fileName()}, {"folder", folder},
                                    {"revision", tags.value(key)}, {"size", files.value(key).size()}});
            };
            for (const auto &file : files.keys())
                add(file, false);
            for (const auto &dir : std::as_const(folders))
                add(dir, true);
            return {{"ok", true}, {"items", children}};
        }
        if (operation == "mkdir") {
            if (folders.contains(path))
                return failure;
            folders.insert(path);
            return success;
        }
        if (revision != tags.value(path))
            return failure;
        if (operation == "download") {
            if (failRead || QFile::exists(local) || !write(local, files.value(path)))
                return failure;
            if (revoke)
                valid = false;
            if (!race.isEmpty())
                write(race, "concurrent edit");
            return {{"ok", true}, {"revision", revision}};
        }
        if (operation == "upload") {
            ++uploads;
            if (failWrite || !QFile::exists(local))
                return failure;
            set(path, read(local));
            if (loseReply)
                return failure;
            return {{"ok", true}, {"revision", tags.value(path)}};
        }
        return failure;
    }
    Map call(const QString &op, const QString &path = "/Notes", const Map &options = {})
    {
        Map request = options;
        request["operation"] = op;
        request["path"] = path;
        return syncDrive(identity, request, [&](const auto &r) { return run(r); }, [&] { return valid; });
    }
    Map pin()
    {
        const auto items = call("offline").value("items").toList();
        return items.isEmpty() ? Map{} : items.first().toMap();
    }
};
}

class DriveSyncTest : public QObject {
    Q_OBJECT
    QTemporaryDir state;

private slots:
    void automaticConditions()
    {
        HyprShelld::SyncConditions state;
        QVERIFY(!eligible(state));
        state.online = state.meteringKnown = state.powerKnown = true;
        QVERIFY(eligible(state));
        for (bool *blocker : {&state.metered, &state.sleeping, &state.powerSaver, &state.lowBattery}) {
            *blocker = true;
            QVERIFY(!eligible(state));
            *blocker = false;
        }
    }

    void initTestCase()
    {
        QVERIFY(state.isValid());
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
    }

    void fileRoundTrip()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QCOMPARE(drive.call("estimate")["bytes"].toInt(), 8);
        const auto pinned = drive.call("pin");
        QVERIFY2(pinned["ok"].toBool(), qPrintable(pinned["error"].toString()));
        const auto local = drive.pin()["local"].toString();
        QCOMPARE(read(local), "original");
        QVERIFY(!drive.call("pin")["ok"].toBool());
        QVERIFY(write(local, "local update"));
        QVERIFY(!drive.call("free")["ok"].toBool());
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.files.value("/Notes"), "local update");
        drive.set("/Notes", "new remote");
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(read(local), "new remote");
        QVERIFY(drive.call("free")["ok"].toBool());
        QVERIFY(!QFile::exists(local));
        QVERIFY(drive.pin().isEmpty());
    }

    void folderSync()
    {
        Drive drive;
        QTemporaryDir home;
        drive.set("/Docs/alpha", "first");
        drive.folders.insert("/Docs/Sub");
        drive.set("/Docs/Sub/beta", "second");
        const auto result = drive.call("pin", "/Docs", {{"folder", true}, {"local", home.path()}});
        QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
        QCOMPARE(read(home.filePath("Docs/Sub/beta")), "second");
        QVERIFY(QDir(home.path()).mkdir("Docs/Extra"));
        QVERIFY(write(home.filePath("Docs/Extra/new.txt"), "new"));
        drive.set("/Docs/remote.txt", "remote");
        QVERIFY(drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.files.value("/Docs/Extra/new.txt"), "new");
        QCOMPARE(read(home.filePath("Docs/remote.txt")), "remote");
        QVERIFY(!drive.call("free", "/Docs")["ok"].toBool());
        QVERIFY(drive.call("pause", "/Docs")["ok"].toBool());
        const int previous = drive.requests;
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.requests, previous);
        QVERIFY(drive.call("resume", "/Docs")["ok"].toBool());
        QVERIFY(drive.call("stop", "/Docs")["ok"].toBool());
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(read(home.filePath("Docs/alpha")), "first");
    }

    void noCrossAccountNesting()
    {
        QTemporaryDir home;
        Drive first;
        QVERIFY(first.call("pin", "/Docs", {{"folder", true}, {"local", home.path()}})["ok"].toBool());
        Drive second;
        second.set("/private", "unrelated");
        QVERIFY(!second.call("pin", "/private", {{"local", home.filePath("Docs")}})["ok"].toBool());
        QVERIFY(!QFileInfo::exists(home.filePath("Docs/private")));
        QVERIFY(second.pin().isEmpty());
        second.tags["/private"] = "W/weak";
        QVERIFY(!second.call("pin", "/private")["ok"].toBool());
        QVERIFY(second.pin().isEmpty());
    }

    void lostReceipt()
    {
        Drive drive;
        drive.set("/Notes", "base");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "local"));
        drive.loseReply = true;
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.pin()["status"], "attention");
        QVERIFY(!drive.call("sync", "/Notes", {{"automatic", true}})["ok"].toBool());
        QCOMPARE(drive.uploads, 1);
        drive.loseReply = false;
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.uploads, 1);
        QCOMPARE(drive.pin()["status"], "offline");
    }

    void revertedAfterFailure()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "draft"));
        drive.failWrite = true;
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QVERIFY(write(local, "original"));
        drive.failWrite = false;
        QVERIFY(drive.call("sync")["ok"].toBool());
        QVERIFY(drive.call("sync", "/Notes", {{"automatic", true}})["ok"].toBool());
        QCOMPARE(drive.uploads, 1);
        QVERIFY(drive.call("free")["ok"].toBool());
    }

    void conflicts()
    {
        Drive drive;
        drive.set("/Notes", "base");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "local"));
        drive.set("/Notes", "server");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.pin()["status"], "conflict");
        QCOMPARE(read(local), "local");
        QCOMPARE(drive.files.value("/Notes"), "server");
        QVERIFY(drive.call("keepBoth")["ok"].toBool());
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "local");
        QCOMPARE(read(local), "server");
        QCOMPARE(drive.uploads, 0);
    }

    void interruptedAndReplaced()
    {
        Drive drive;
        drive.set("/Notes", "original");
        drive.failRead = true;
        QVERIFY(!drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(!QFile::exists(local));
        drive.failRead = false;
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(read(local), "original");
        drive.set("/Notes", "remote");
        drive.revoke = true;
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QCOMPARE(read(local), "original");
        QVERIFY(write(local, "unsent edit"));
        drive.identity["generation"] = "replacement";
        drive.valid = true;
        QVERIFY(drive.pin().isEmpty());
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QVERIFY(drive.call("recoveries")["items"].toList().size() > 0);
        QCOMPARE(read(local), "unsent edit");
        QCOMPARE(drive.uploads, 0);
    }

    void localEditsAndMassDeletion()
    {
        Drive drive;
        drive.set("/Docs/a", "a");
        drive.set("/Docs/b", "b");
        drive.set("/Docs/c", "c");
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        drive.incomplete = true;
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        drive.incomplete = false;
        drive.files.clear();
        QVERIFY(write(local + "/new", "new"));
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.pin()["status"], "conflict");
        QCOMPARE(read(local + "/a"), "a");
        QCOMPARE(read(local + "/b"), "b");
        QCOMPARE(read(local + "/c"), "c");
        QCOMPARE(drive.uploads, 0);
    }

    void raced()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin")["ok"].toBool());
        drive.race = drive.pin()["local"].toString();
        drive.set("/Notes", "server");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QCOMPARE(read(drive.race), "concurrent edit");
    }

    void linkAndLimit()
    {
        Drive drive;
        drive.set("/Notes", QByteArray(2 * 1024 * 1024, 'x'));
        QVERIFY(!drive.call("pin", "/Notes", {{"limitMiB", 1}})["ok"].toBool());
        QVERIFY(drive.pin().isEmpty());
        drive.set("/Notes", "small");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        const auto target = state.filePath("untouched");
        QVERIFY(write(target, "sensitive"));
        QVERIFY(QFile::remove(local));
        QVERIFY(QFile::link(target, local));
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QVERIFY(!drive.call("free")["ok"].toBool());
        QCOMPARE(read(target), "sensitive");
        QCOMPARE(drive.uploads, 0);
        QVERIFY(!drive.call("pin", "/../relative")["ok"].toBool());
        QVERIFY(!drive.call("unknown")["ok"].toBool());
    }
};
QTEST_GUILESS_MAIN(DriveSyncTest)
#include "drive_sync_test.moc"
