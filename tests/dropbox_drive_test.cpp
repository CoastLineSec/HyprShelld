#include "drive_network_fixture.h"
#include "files/transfer_engine.h"
#include "files/dropbox_drive.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld::Drives;
using DriveFixture::Network;

namespace {

const QByteArray item = R"({".tag":"file","id":"id:one","name":"Photo.jpg","path_display":"/Photo.jpg","size":4,"rev":"0123456789"})";
const QByteArray folder = R"({".tag":"folder","id":"id:folder","name":"New","path_display":"/New"})";
const QVariantMap existing{{"id", "id:one"}, {"path", "/Photo.jpg"}, {"revision", "0123456789"}};

Access grant()
{
    Access a;
    a.root = QUrl("https://api.dropboxapi.com/");
    a.resourceId = "12345678";
    a.secret = "fixture";
    return a;
}

QVariantMap run(Network &net, const QVariantMap &request)
{
    return dropbox(net, grant(), request, [] { return true; });
}

QJsonObject parse(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

QByteArray details(QByteArray data)
{
    return "{\"metadata\":" + data + '}';
}

QByteArray page(QByteArray data, bool more)
{
    return "{\"entries\":[" + data + "],\"cursor\":\"" + (more ? "abc" : "def")
        + "\",\"has_more\":" + (more ? "true" : "false") + "}";
}

} // namespace

class DropboxDriveTest final : public QObject {
    Q_OBJECT

private slots:
    void listAndContinue()
    {
        Network n;
        n.queue(200, page(folder, true));
        n.queue(200, page(QByteArray(item).replace("{", "{\"is_downloadable\":false,"), false));
        const auto result = run(n, {{"operation", "list"}, {"path", "/"}});
        QVERIFY(result.value("ok").toBool());
        const auto rows = result.value("items").toList();
        QCOMPARE(rows.size(), 2);
        QVERIFY(!rows.last().toMap().value("downloadable").toBool());
        QVERIFY(rows.first().toMap().value("folder").toBool());
        QCOMPARE(rows.last().toMap().value("revision").toString(), "0123456789");
        QCOMPARE(n.calls.last().headers.url().path(), "/2/files/list_folder/continue");
        QCOMPARE(parse(n.calls.last().body).value("cursor").toString(), "abc");
        const auto binding = parse(n.calls.last().headers.rawHeader("Dropbox-API-Path-Root"));
        QCOMPARE(binding.value(".tag").toString(), "root");
        QCOMPARE(binding.value("root").toString(), "12345678");
        QVERIFY(!result.contains("cursor"));
    }

    void incompleteListings()
    {
        const QVariantMap request{{"operation", "list"}, {"path", "/"}};
        Network n;
        n.queue(200, page(item, true));
        n.queue(422);
        const auto result = run(n, request);
        QVERIFY(!result.value("ok").toBool());
        QVERIFY(!result.contains("items"));
        n.queue(200, page(item + ',' + item, false));
        QVERIFY(!run(n, request).value("ok").toBool());
        n.queue(200, page(QByteArray(item).replace("/Photo", "/outside/Photo"), false));
        QVERIFY(!run(n, request).value("ok").toBool());
        n.queue(200, page(QByteArray(item).replace("/Photo", "/../Photo"), false));
        QVERIFY(!run(n, request).value("ok").toBool());
    }

    void delta()
    {
        Network n;
        n.queue(200, page(R"({".tag":"deleted","path_display":"/Deleted"})", false));
        const auto result = run(n, {{"operation", "delta"}, {"path", "/"}, {"cursor", "initial"}});
        QVERIFY(result.value("ok").toBool());
        QCOMPARE(result.value("cursor").toString(), "def");
        QVERIFY(result.value("items").toList().first().toMap().value("deleted").toBool());
        QCOMPARE(parse(n.calls.first().body).value("cursor").toString(), "initial");
    }

    void revisionDownload()
    {
        QTemporaryDir dir;
        auto request = existing;
        const auto target = dir.filePath("Saved");
        request.insert("operation", "download");
        request.insert("local", target);
        Network n;
        n.queue(200, "file", {{"Dropbox-API-Result", item}});
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(parse(n.calls.first().headers.rawHeader("Dropbox-API-Arg")).value("path").toString(),
                 "rev:0123456789");
        QFile saved(target);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), "file");
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 1);
        request.insert("local", dir.filePath("Failed"));
        n.queue(200, "file", {{"Dropbox-API-Result", QByteArray(item).replace("01234", "99999")}});
        QVERIFY(!run(n, request).value("ok").toBool());
        QVERIFY(!QFile::exists(dir.filePath("Failed")));
    }

    void changedUpload()
    {
        QTemporaryDir dir;
        Network n;
        QFile local(dir.filePath("selected"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write("selected"), 8);
        local.close();
        const auto selected = HyprShelld::Transfers::describe(local.fileName()).value("identity").toString();
        QVERIFY(!selected.isEmpty());
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write("different"), 9);
        local.close();
        const QVariantMap request{{"operation", "upload"}, {"path", "/Photo.jpg"},
                                  {"local", local.fileName()}, {"localIdentity", selected}};
        QVERIFY(!run(n, request).value("ok").toBool());
        QVERIFY(n.calls.isEmpty());
    }

    void upload()
    {
        QTemporaryDir dir;
        QFile local(dir.filePath("selected"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write("data"), 4);
        local.close();
        QVariantMap request{{"operation", "upload"}, {"path", "/写真.jpg"}, {"local", local.fileName()}};
        Network n;
        n.queue(200, QByteArray(item).replace("Photo", "写真"));
        QVERIFY(run(n, request).value("ok").toBool());
        const auto argument = n.calls.first().headers.rawHeader("Dropbox-API-Arg");
        QVERIFY(argument.contains("\\u5199"));
        QCOMPARE(parse(argument).value("mode").toString(), "add");
        QVERIFY(parse(argument).value("strict_conflict").toBool());
        request.insert("revision", "0123456789");
        n.queue(409);
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(parse(n.calls.last().headers.rawHeader("Dropbox-API-Arg")).value("mode")
                 .toObject().value("update").toString(), "0123456789");
        QCOMPARE(n.calls.size(), 2);
    }

    void recoverChunk()
    {
        QTemporaryDir dir;
        QFile local(dir.filePath("selected"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QVERIFY(local.resize(8388610));
        local.close();
        const QVariantMap request{{"operation", "upload"}, {"path", "/Photo.jpg"}, {"local", local.fileName()}};
        Network n;
        n.queue(200, R"({"session_id":"example"})");
        n.queue(503);
        n.queue(409, R"({"error":{".tag":"incorrect_offset","correct_offset":8388608}})");
        n.queue(200);
        n.queue(200, QByteArray(item).replace("\"size\":4", "\"size\":8388610"));
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 5);
        QCOMPARE(n.calls.at(1).body, n.calls.at(2).body);
        QCOMPARE(n.calls.at(3).body.size(), 2);
        QCOMPARE(n.calls.last().headers.url().path(), "/2/files/upload_session/finish");
        const auto end = parse(n.calls.last().headers.rawHeader("Dropbox-API-Arg"));
        QCOMPARE(end.value("cursor").toObject().value("offset").toInteger(), 8388610);
    }

    void metadataActions()
    {
        Network n;
        n.queue(200, details(folder));
        QVERIFY(run(n, {{"operation", "mkdir"}, {"path", "/New"}}).value("ok").toBool());
        auto request = existing;
        request.insert("operation", "move");
        request.insert("target", "/Moved.jpg");
        n.queue(200, item);
        n.queue(200, details(QByteArray(item).replace("Photo", "Moved")));
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(parse(n.calls.last().body).value("from_path").toString(), "id:one");
        QVERIFY(!parse(n.calls.last().body).value("autorename").toBool(true));
        request.insert("operation", "copy");
        n.queue(200, item);
        n.queue(200, details(QByteArray(item).replace("Photo", "Moved").replace("id:one", "id:two")));
        QVERIFY(run(n, request).value("ok").toBool());
        request.insert("operation", "rename");
        n.queue(200, QByteArray(item).replace("01234", "99999"));
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 6);
        request.insert("operation", "delete");
        n.queue(200, details(item));
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(parse(n.calls.last().body).value("parent_rev").toString(), "0123456789");
        QVERIFY(!run(n, {{"operation", "delete"}, {"folder", true}, {"revision", "id:folder"},
                         {"path", "/New"}}).value("ok").toBool());
        QCOMPARE(n.calls.size(), 7);
    }

    void cancellation()
    {
        Network n;
        bool authorized = true;
        n.during = [&] { authorized = false; };
        n.queue(200, page(item, false));
        const QVariantMap request{{"operation", "list"}, {"path", "/"}};
        QVERIFY(!dropbox(n, grant(), request, [&] { return authorized; }).value("ok").toBool());
        auto bad = grant();
        bad.resourceId = "other";
        QVERIFY(!dropbox(n, bad, request, [] { return true; }).value("ok").toBool());
        QCOMPARE(n.calls.size(), 1);
    }
};

QTEST_GUILESS_MAIN(DropboxDriveTest)
#include "dropbox_drive_test.moc"
