#include "files/drive_sync.h"
#include "files/drive_schedule.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <algorithm>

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
            if (!race.isEmpty())
                write(race, "concurrent edit");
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
    Map decision(const QString &choice, const QString &root = "/Notes", int index = 0)
    {
        const auto row = call("review", root).value("conflicts").toList().value(index).toMap();
        return {{"entry", row.value("path")}, {"token", row.value("token")}, {"choice", choice}};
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

    void damagedBaseline()
    {
        Drive drive;
        drive.set("/Docs/old", "saved");
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        const auto journal = QFileInfo(local).dir().absoluteFilePath("../../pins.json");
        const auto original = read(journal);
        QVERIFY(!original.isEmpty());
        const auto restore = qScopeGuard([&] { write(journal, original); });
        auto record = QJsonDocument::fromJson(original).toVariant().toMap();
        auto pins = record["pins"].toMap();
        auto pin = pins["/Docs"].toMap();
        auto files = pin["files"].toMap();
        QVERIFY(files.remove("/Docs/old"));
        drive.files.clear();
        drive.tags.clear();
        const int requests = drive.requests;
        for (const QVariant &damaged : QVariantList{QVariantList{}, files}) {
            pin["files"] = damaged;
            pins["/Docs"] = pin;
            record["pins"] = pins;
            const auto bytes = QJsonDocument::fromVariant(record).toJson(QJsonDocument::Compact);
            QVERIFY(write(journal, bytes));
            QVERIFY(!drive.call("sync", "/Docs", {{"automatic", true}})["ok"].toBool());
            QCOMPARE(drive.requests, requests);
            QCOMPARE(drive.uploads, 0);
            QCOMPARE(read(journal), bytes);
            QCOMPARE(read(local + "/old"), "saved");
        }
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

    void combinedFolderLimit()
    {
        Drive drive;
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const QDir local(drive.pin()["local"].toString());
        // Both sides fit separately. The merged tree has one root and 128 children.
        for (int i = 0; i < 64; ++i) {
            QVERIFY(local.mkdir(QString("local%1").arg(i)));
            drive.folders.insert(QString("/Docs/remote%1").arg(i));
        }
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.folders.size(), 64);
        QCOMPARE(local.entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 64);
        QVERIFY(local.rmdir("local0"));
        QVERIFY(drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.folders.size(), 127);
        QCOMPARE(local.entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 127);
        QVERIFY(drive.call("sync", "/Docs")["ok"].toBool());
    }

    void editedDuringUpload()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "submitted"));
        drive.race = local;
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.pin()["status"], "attention");
        QCOMPARE(drive.files.value("/Notes"), "submitted");
        QCOMPARE(read(local), "concurrent edit");
        QVERIFY(!drive.call("free")["ok"].toBool());
        drive.race.clear();
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.files.value("/Notes"), "concurrent edit");
        QCOMPARE(drive.uploads, 2);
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

    void releaseStoppedSelection()
    {
        Drive drive;
        QTemporaryDir home;
        drive.set("/Docs/brief", "original");
        const Map options{{"folder", true}, {"local", home.path()}};
        QVERIFY(drive.call("pin", "/Docs", options)["ok"].toBool());
        QVERIFY(write(home.filePath("Docs/brief"), "local edit"));
        const int before = drive.requests;
        QVERIFY(!drive.call("forget", "/Docs")["ok"].toBool());
        QVERIFY(drive.call("stop", "/Docs")["ok"].toBool());
        QVERIFY(drive.call("forget", "/Docs")["ok"].toBool());
        QVERIFY(drive.pin().isEmpty());
        QCOMPARE(drive.requests, before);
        QCOMPARE(read(home.filePath("Docs/brief")), "local edit");
        QVERIFY(!drive.call("pin", "/Docs", options)["ok"].toBool());
        QVERIFY(QDir(home.path()).rename("Docs", "Preserved"));
        QVERIFY(drive.call("pin", "/Docs", options)["ok"].toBool());
        QCOMPARE(read(home.filePath("Docs/brief")), "original");
        QCOMPARE(read(home.filePath("Preserved/brief")), "local edit");
    }

    void recoverForgottenManagedCopy()
    {
        Drive drive;
        drive.set("/Notes", "original");
        drive.failRead = true;
        QVERIFY(!drive.call("pin")["ok"].toBool());
        QVERIFY(drive.call("stop")["ok"].toBool());
        QVERIFY(drive.call("forget")["ok"].toBool());
        drive.failRead = false;
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "unsent edit"));
        QVERIFY(drive.call("stop")["ok"].toBool());
        QVERIFY(drive.call("forget")["ok"].toBool());
        QVERIFY(drive.pin().isEmpty());
        QCOMPARE(read(local), "unsent edit");
        QCOMPARE(drive.files.value("/Notes"), "original");
        const auto rows = drive.call("recoveries")["items"].toList();
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [&](const QVariant &row) {
            return row.toMap().value("local") == QFileInfo(local).absolutePath();
        }));
        QVERIFY(!drive.call("pin")["ok"].toBool());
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

    void resolveOneAtATime()
    {
        Drive drive;
        for (auto name : {"/Docs/a", "/Docs/b", "/Docs/c", "/Docs/new"})
            drive.set(name, "original");
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        for (const QString name : {"a", "b", "c"}) {
            QVERIFY(write(local + "/" + name, "work-" + name.toUtf8()));
            drive.set("/Docs/" + name, "remote-" + name.toUtf8());
        }
        QVERIFY(write(local + "/new", "unrelated"));
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        const auto list = drive.call("review", "/Docs");
        QVERIFY(list["ok"].toBool());
        const auto rows = list["conflicts"].toList();
        QCOMPARE(rows.size(), 3);
        const auto row = rows.first().toMap();
        QCOMPARE(row["path"], "/Docs/a");
        QCOMPARE(row["kind"], "edited");
        QCOMPARE(row["localSize"], 6);
        QCOMPARE(row["serverSize"], 8);
        QVERIFY(!row["localModified"].toString().isEmpty());
        QVERIFY(!row["token"].toString().isEmpty());
        QCOMPARE(drive.uploads, 0);

        const auto choose = drive.decision("local", "/Docs", 1);
        QVERIFY(drive.call("resolve", "/Docs", choose)["ok"].toBool());
        QCOMPARE(drive.files.value("/Docs/b"), "work-b");
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "remote-b");
        QCOMPARE(drive.files.value("/Docs/a"), "remote-a");
        QCOMPARE(read(local + "/a"), "work-a");
        QCOMPARE(drive.pin()["status"], "conflict");
        QVERIFY(!drive.call("resolve", "/Docs", choose)["ok"].toBool());
        QCOMPARE(drive.uploads, 1);

        QVERIFY(drive.call("resolve", "/Docs", drive.decision("server", "/Docs"))["ok"].toBool());
        QCOMPARE(read(local + "/a"), "remote-a");
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "work-a");
        QCOMPARE(drive.call("review", "/Docs")["conflicts"].toList().size(), 1);
        QVERIFY(drive.call("resolve", "/Docs", drive.decision("both", "/Docs"))["ok"].toBool());
        QCOMPARE(read(local + "/c"), "remote-c");
        const QDir earlier(drive.pin()["savedFolder"].toString());
        QSet<QByteArray> versions;
        for (const auto &entry : earlier.entryList(QDir::Files))
            versions.insert(read(earlier.filePath(entry)));
        QCOMPARE(versions, QSet<QByteArray>({"remote-b", "work-a", "work-c", "remote-c"}));
        QCOMPARE(drive.uploads, 1);
        QCOMPARE(drive.files.value("/Docs/new"), "original");
        QCOMPARE(drive.pin()["status"], "attention");
        QVERIFY(drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.uploads, 2);
        QCOMPARE(drive.files.value("/Docs/new"), "unrelated");
        QCOMPARE(drive.pin()["status"], "offline");
    }

    void staleConflict()
    {
        Drive drive;
        drive.set("/Notes", "base");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "mine"));
        drive.set("/Notes", "theirs");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        auto data = drive.decision("server");
        for (auto field : {"token", "choice", "entry"}) {
            auto invalid = data;
            invalid[field] = "../invalid";
            QVERIFY(!drive.call("resolve", "/Notes", invalid)["ok"].toBool());
        }
        auto automatic = data;
        automatic["automatic"] = true;
        QVERIFY(!drive.call("resolve", "/Notes", automatic)["ok"].toBool());
        QVERIFY(write(local, "edit"));
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QCOMPARE(read(local), "edit");
        data = drive.decision("local");
        drive.set("/Notes", "newest");
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QCOMPARE(drive.uploads, 0);
        data = drive.decision("local");
        drive.race = local;
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QCOMPARE(read(local), "concurrent edit");
        QCOMPARE(drive.files.value("/Notes"), "newest");
        QCOMPARE(drive.uploads, 0);
        QVERIFY(!drive.pin().contains("savedCopy"));
        drive.race.clear();
        data = drive.decision("server");
        drive.revoke = true;
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QCOMPARE(read(local), "concurrent edit");
    }

    void resolutionReceipt()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "edited"));
        drive.set("/Notes", "newer");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        const auto data = drive.decision("local");
        drive.loseReply = true;
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QCOMPARE(drive.uploads, 1);
        QCOMPARE(drive.pin()["status"], "attention");
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "newer");
        QVERIFY(!drive.call("resolve", "/Notes", data)["ok"].toBool());
        QVERIFY(!drive.call("sync", "/Notes", {{"automatic", true}})["ok"].toBool());
        drive.loseReply = false;
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.uploads, 1);
        QCOMPARE(drive.pin()["status"], "offline");
    }

    void saveDuringResolution()
    {
        Drive drive;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin")["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "mine"));
        drive.set("/Notes", "remote");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        auto data = drive.decision("local");
        data["operation"] = "resolve";
        data["path"] = "/Notes";
        auto run = [&](const Map &request) {
            if (request.value("operation") == "upload")
                drive.race = local;
            return drive.run(request);
        };
        QVERIFY(!syncDrive(drive.identity, data, run, [&] { return drive.valid; })["ok"].toBool());
        QCOMPARE(drive.pin()["status"], "attention");
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "remote");
        QCOMPARE(drive.files.value("/Notes"), "mine");
        QCOMPARE(read(local), "concurrent edit");
        drive.race.clear();
        QVERIFY(drive.call("sync")["ok"].toBool());
        QCOMPARE(drive.files.value("/Notes"), "concurrent edit");
        QCOMPARE(drive.uploads, 2);
    }

    void reviewMissing()
    {
        Drive drive;
        for (auto name : {"/Docs/a", "/Docs/b", "/Docs/c"})
            drive.set(name, "data");
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        drive.files.remove("/Docs/b");
        drive.files.remove("/Docs/c");
        QVERIFY(QFile::remove(local + "/a"));
        QVERIFY(QFile::remove(local + "/c"));
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        const auto rows = drive.call("review", "/Docs")["conflicts"].toList();
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0).toMap()["kind"], "missingLocal");
        QCOMPARE(rows.at(1).toMap()["kind"], "missingServer");
        QCOMPARE(rows.at(2).toMap()["kind"], "missingBoth");
        for (const auto &row : rows)
            QVERIFY(!row.toMap().contains("token"));
        QVERIFY(!drive.call("resolve", "/Docs", drive.decision("local", "/Docs"))["ok"].toBool());
        QCOMPARE(read(local + "/b"), "data");
        QCOMPARE(drive.files.size(), 1);
        QCOMPARE(drive.uploads, 0);
    }

    void allConflictsSurviveCleanup()
    {
        Drive drive;
        drive.set("/Docs/a", "first");
        drive.set("/Docs/b", "second");
        QVERIFY(drive.call("pin", "/Docs", {{"folder", true}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local + "/a", "first edit"));
        QVERIFY(write(local + "/b", "second edit"));
        drive.set("/Docs/a", "first update");
        drive.set("/Docs/b", "second update");
        QVERIFY(!drive.call("sync", "/Docs")["ok"].toBool());
        QVERIFY(drive.call("keepBoth", "/Docs")["ok"].toBool());
        QCOMPARE(read(local + "/a"), "first update");
        QCOMPARE(read(local + "/b"), "second update");
        const auto saved = drive.pin()["savedFolder"].toString();
        QVERIFY(!saved.isEmpty());
        QVERIFY(!saved.startsWith(local + "/"));
        QVERIFY(drive.call("sync", "/Docs")["ok"].toBool());
        QCOMPARE(drive.uploads, 0);
        QVERIFY(drive.call("free", "/Docs")["ok"].toBool());
        QVERIFY(!QFileInfo::exists(local));
        const auto rows = drive.call("recoveries")["items"].toList();
        QVERIFY(std::any_of(rows.cbegin(), rows.cend(), [&](const QVariant &row) {
            return row.toMap().value("local") == QFileInfo(saved).absolutePath();
        }));
        QSet<QByteArray> copies;
        const QDir earlier(saved);
        for (const auto &file : earlier.entryList(QDir::Files))
            copies.insert(read(earlier.filePath(file)));
        QCOMPARE(copies, QSet<QByteArray>({"first edit", "second edit"}));
    }

    void movedEarlierCopies()
    {
        Drive drive;
        QTemporaryDir home;
        drive.set("/Notes", "original");
        QVERIFY(drive.call("pin", "/Notes", {{"local", home.path()}})["ok"].toBool());
        const auto local = drive.pin()["local"].toString();
        QVERIFY(write(local, "first edit"));
        drive.set("/Notes", "first update");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QVERIFY(drive.call("keepBoth")["ok"].toBool());
        const auto previous = drive.pin()["savedFolder"].toString();
        const auto moved = home.filePath("Original edits");
        const auto first = QFileInfo(drive.pin()["savedCopy"].toString()).fileName();
        QVERIFY(QDir().rename(previous, moved));
        QVERIFY(write(local, "second edit"));
        drive.set("/Notes", "second update");
        QVERIFY(!drive.call("sync")["ok"].toBool());
        QVERIFY(drive.call("keepBoth")["ok"].toBool());
        QCOMPARE(read(local), "second update");
        QCOMPARE(read(moved + "/" + first), "first edit");
        QCOMPARE(read(drive.pin()["savedCopy"].toString()), "second edit");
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
