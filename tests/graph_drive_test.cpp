#include "drive_network_fixture.h"
#include "files/transfer_engine.h"
#include "files/graph_drive.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld::Drives;
using DriveFixture::Network;

namespace {
Access grant()
{
    Access a;
    a.root = QUrl("https://graph.microsoft.com/");
    a.resourceId = "b!drive";
    a.secret = "fixture";
    return a;
}

QVariantMap run(Network &net, QVariantMap request)
{
    return graph(net, grant(), request, [] { return true; });
}

const QByteArray item = "{\"id\":\"i1\",\"name\":\"Photo.jpg\",\"size\":4,\"file\":{},\"eTag\":\"\\\"v1\\\"\",\"parentReference\":{\"driveId\":\"b!drive\",\"id\":\"p1\"}}";
const QByteArray upload = "{\"uploadUrl\":\"https://example.up.1drv.com/transfer\"}";
const QVariantMap existing{{"id", "i1"}, {"path", "/Photo.jpg"}, {"revision", "\"v1\""}};
}

class GraphDriveTest final : public QObject {
    Q_OBJECT

private slots:
    void listing()
    {
        Network n;
        n.queue(200, "{\"value\":[" + item +
            "],\"@odata.nextLink\":\"https://graph.microsoft.com/v1.0/drives/b!drive/root/children?$skiptoken=1\"}");
        n.queue(200, "{\"value\":[{\"id\":\"i3\",\"remoteItem\":{}},{\"name\":\"Folder\",\"folder\":{},\"id\":\"i2\"}]}");
        const auto result = run(n, {{"operation", "list"}, {"path", "/"}});
        QVERIFY(result.value("ok").toBool());
        const auto rows = result.value("items").toList();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toMap().value("revision").toString(), "\"v1\"");
        QCOMPARE(rows.last().toMap().value("path").toString(), "/Folder");
        QVERIFY(rows.last().toMap().value("folder").toBool());
        QCOMPARE(n.calls.last().headers.rawHeader("Authorization"), "Bearer fixture");
    }

    void listingRejectsAmbiguity()
    {
        const QVariantMap list{{"operation", "list"}, {"path", "/"}};
        for (const auto &body : {QByteArray("{\"value\":[],\"@odata.nextLink\":\"https://other.test/\"}"),
                QByteArray("{\"value\":[],\"@odata.nextLink\":\"https://graph.microsoft.com/v1.0/me\"}"),
                QByteArray("{\"value\":[{\"id\":\"x\",\"name\":\"../a\"}]}"),
                QByteArray("{\"value\":[{\"id\":\"x\",\"name\":\"other\",\"parentReference\":{\"driveId\":\"another\"}}]}"),
                QByteArray("{\"value\":[{\"id\":\"x\",\"name\":\"one\"},{\"id\":\"y\",\"name\":\"one\"}]}")}) {
            Network n;
            n.queue(200, body);
            QVERIFY(!run(n, list).value("ok").toBool());
            QCOMPARE(n.calls.size(), 1);
        }
    }

    void delta()
    {
        Network n;
        n.queue(200, "{\"value\":[{\"id\":\"i1\",\"deleted\":{}}],\"@odata.deltaLink\":\"https://graph.microsoft.com/v1.0/drives/b!drive/root/delta?token=next\"}");
        QVariantMap request{{"operation", "delta"}, {"path", "/"}};
        const auto result = run(n, request);
        QVERIFY(result.value("ok").toBool());
        QVERIFY(result.value("items").toList().first().toMap().value("deleted").toBool());
        request.insert("cursor", result.value("cursor"));
        n.queue(410);
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.last().headers.url().query(), "token=next");
    }

    void download()
    {
        QTemporaryDir dir;
        Network n;
        auto request = existing;
        request.insert("operation", "download");
        const auto path = dir.filePath("Saved");
        request.insert("local", path);
        n.queue(302, {}, {{"Location", "https://media.microsoftpersonalcontent.com/download"}});
        n.queue(200, "file");
        n.queue(200, item);
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 3);
        QVERIFY(n.calls.at(1).headers.rawHeader("Authorization").isEmpty());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), "file");
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 3);
        request.insert("local", dir.filePath("Blocked"));
        n.queue(302, {}, {{"Location", "https://other.test/"}});
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 4);
        QVERIFY(!QFile::exists(dir.filePath("Blocked")));
        n.queue(200, "file");
        n.queue(200, QByteArray(item).replace("v1", "v2"));
        QVERIFY(!run(n, request).value("ok").toBool());
        QVERIFY(!QFile::exists(dir.filePath("Blocked")));
        n.queue(200, "fil");
        n.queue(200, item);
        QVERIFY(!run(n, request).value("ok").toBool());
        QVERIFY(!QFile::exists(dir.filePath("Blocked")));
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

    void resumableUpload()
    {
        QTemporaryDir dir;
        Network n;
        QFile local(dir.filePath("selected"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QVERIFY(local.resize(3276804));
        local.close();
        const QVariantMap request{{"operation", "upload"}, {"path", "/Photo.jpg"},
                                  {"parentId", "p1"}, {"local", local.fileName()}};
        n.queue(200, upload);
        n.queue(503);
        n.queue(200, "{\"nextExpectedRanges\":[\"3276800-\"]}");
        n.queue(201, QByteArray(item).replace("\"size\":4", "\"size\":3276804"));
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 4);
        QCOMPARE(n.calls.at(0).headers.rawHeader("If-None-Match"), "*");
        QVERIFY(n.calls.first().body.contains("\"fail\""));
        QCOMPARE(n.calls.at(2).verb, "GET");
        QCOMPARE(n.calls.last().body.size(), 4);
        QCOMPARE(n.calls.last().headers.rawHeader("Content-Range"), "bytes 3276800-3276803/3276804");
        for (int i = 1; i < n.calls.size(); ++i)
            QVERIFY(n.calls.at(i).headers.rawHeader("Authorization").isEmpty());

        n.queue(200, "{\"uploadUrl\":\"https://external.test\"}");
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 5);
    }

    void conditionalChanges()
    {
        Network n;
        auto request = existing;
        request.insert("operation", "rename");
        request.insert("target", "/After");
        n.queue(200, "{\"name\":\"After\",\"id\":\"i1\",\"eTag\":\"\\\"v2\\\"\"}");
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.last().verb, "PATCH");
        QCOMPARE(n.calls.last().headers.rawHeader("If-Match"), "\"v1\"");
        request.insert("operation", "move");
        request.insert("target", "/Destination/After");
        request.insert("targetParentId", "after");
        n.queue(412);
        QVERIFY(!run(n, request).value("ok").toBool());
        QVERIFY(n.calls.last().body.contains("parentReference"));
        request.insert("operation", "copy");
        n.queue(200, item);
        n.queue(202, {}, {{"Location", "https://workspace.sharepoint.com/monitor"}});
        n.queue(200, "{\"status\":\"completed\",\"resourceId\":\"new-copy\"}");
        QVERIFY(run(n, request).value("ok").toBool());
        QVERIFY(n.calls.last().headers.rawHeader("Authorization").isEmpty());
        request.insert("operation", "delete");
        n.queue(204);
        QVERIFY(run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.last().verb, "DELETE");
        QCOMPARE(n.calls.last().headers.rawHeader("If-Match"), "\"v1\"");
        request.insert("revision", "*");
        QVERIFY(!run(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 6);
    }

    void grantChanged()
    {
        Network n;
        auto access = grant();
        const QVariantMap request{{"operation", "mkdir"}, {"path", "/New"}, {"parentId", "p1"}};
        const QByteArray created = "{\"name\":\"New\",\"id\":\"i2\",\"folder\":{}}";
        n.queue(201, created);
        QVERIFY(run(n, request).value("ok").toBool());
        QVERIFY(n.calls.first().body.contains("\"fail\""));
        bool current = true;
        n.during = [&] { current = false; };
        n.queue(201, created);
        QVERIFY(!graph(n, access, request, [&] { return current; }).value("ok").toBool());
        access.root = QUrl("https://example.test/");
        QVERIFY(!graph(n, access, request, [] { return true; }).value("ok").toBool());
        QCOMPARE(n.calls.size(), 2);
    }
};

QTEST_GUILESS_MAIN(GraphDriveTest)
#include "graph_drive_test.moc"
