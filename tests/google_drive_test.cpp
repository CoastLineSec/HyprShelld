#include "drive_network_fixture.h"
#include "files/google_drive.h"
#include "files/transfer_engine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace HyprShelld::Drives;
using DriveFixture::Network;

namespace {
const QString folderType = "application/vnd.google-apps.folder";
const QByteArray session = "https://www.googleapis.com/upload/drive/v3/files?uploadType=resumable&upload_id=fixture";
const QVariantMap list{{"operation", "list"}, {"path", "/"}};
const QVariantMap source{{"id", "Item"}, {"path", "/Doc"}, {"revision", "9"}, {"parentId", "Root"}};

Access grant()
{
    Access a;
    a.root = QUrl("https://www.googleapis.com/");
    a.resourceId = "Permission";
    a.secret = "fixture";
    return a;
}

QVariantMap invoke(Network &network, const QVariantMap &request)
{
    return googleDrive(network, grant(), request, [] { return true; });
}

QJsonObject file(const QString &id = "Item", const QString &name = "Doc", const QString &parent = "Root",
                 const QString &type = "text/plain")
{
    QJsonObject result{{"id", id}, {"name", name}, {"version", "9"}, {"trashed", false}, {"mimeType", type}};
    if (!parent.isEmpty())
        result.insert("parents", QJsonArray{parent});
    return result;
}

QByteArray json(const QJsonObject &value) { return QJsonDocument(value).toJson(QJsonDocument::Compact); }

void root(Network &n)
{
    n.queue(200, json(file("Root", "My Drive", {}, folderType)));
}

void listing(Network &n, const QJsonArray &entries = {}, const QString &next = {})
{
    QJsonObject object{{"files", entries}, {"incompleteSearch", false}};
    if (!next.isEmpty()) object.insert("nextPageToken", next);
    n.queue(200, json(object));
}

void prepare(Network &n, const QJsonObject &entry = file())
{
    root(n);
    n.queue(200, json(entry), {{"ETag", "\"match\""}});
}
}

class GoogleDriveTest final : public QObject {
    Q_OBJECT

private slots:
    void stableIdsAndChanges()
    {
        Network n;
        root(n);
        n.queue(200, R"({"startPageToken":"first"})");
        listing(n, {file(), file("Second")}, "page");
        listing(n, {file("Third", "Book", "Root", "application/vnd.google-apps.spreadsheet")});
        const auto batch = invoke(n, list);
        QVERIFY2(batch.value("ok").toBool(), qPrintable(batch.value("error").toString()));
        const auto items = batch.value("items").toList();
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0].toMap().value("path"), items[1].toMap().value("path"));
        QVERIFY(items[0].toMap().value("id") != items[1].toMap().value("id"));
        QVERIFY(items[0].toMap().value("duplicateName").toBool());
        QVERIFY(items[1].toMap().value("duplicateName").toBool());
        QVERIFY(!items[2].toMap().value("duplicateName").toBool());
        QVERIFY(items[2].toMap().value("downloadable").toBool());
        QCOMPARE(items[2].toMap().value("exportExtension").toString(), "pdf");
        QCOMPARE(batch.value("rootId").toString(), "Root");
        QCOMPARE(batch.value("cursor").toString(), "first");
        QCOMPARE(QUrlQuery(n.calls.last().headers.url()).queryItemValue("pageToken"), "page");
        root(n);
        n.queue(200, R"({"changes":[{"fileId":"Item","removed":true}],"nextPageToken":"second"})");
        n.queue(200, R"({"changes":[],"newStartPageToken":"third"})");
        listing(n, {file("Second")});
        auto request = list;
        request.insert("cursor", "first");
        const auto refreshed = invoke(n, request);
        QCOMPARE(refreshed.value("cursor").toString(), "third");
        QCOMPARE(refreshed.value("items").toList().size(), 1);
        for (const auto &call : n.calls) {
            QCOMPARE(call.headers.url().host(), "www.googleapis.com");
            QCOMPARE(call.headers.rawHeader("Authorization"), "Bearer fixture");
        }
    }

    void incompleteOrOutsideDrive()
    {
        for (const auto &entry : {file("bad/id"), file("Root"), file("Item", ".."),
                                  file("Item", "file", "Other"), file("Item", "a/b")}) {
            Network n;
            root(n);
            n.queue(200, R"({"startPageToken":"initial"})");
            listing(n, {entry});
            const auto batch = invoke(n, list);
            QVERIFY(!batch.value("ok").toBool());
            QVERIFY(!batch.contains("items"));
            QVERIFY(!batch.contains("cursor"));
        }
        Network n;
        root(n);
        n.queue(200, R"({"startPageToken":"initial"})");
        n.queue(200, R"({"files":[],"incompleteSearch":true})");
        QVERIFY(!invoke(n, list).value("ok").toBool());
        root(n);
        listing(n, {file("first", "Folder", "Root", folderType), file("second", "Folder", "Root", folderType)});
        QVERIFY(!invoke(n, {{"operation", "list"}, {"path", "/Folder"}}).value("ok").toBool());
        root(n);
        n.queue(200, json(file("Folder", "Folder", "Elsewhere", folderType)));
        QVERIFY(!invoke(n, {{"operation", "list"}, {"path", "/Folder"}, {"id", "Folder"}}).value("ok").toBool());
    }

    void downloadsAndPdfExport()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        for (bool pdf : {true, false}) {
            Network n;
            auto item = file();
            if (pdf) item.insert("mimeType", "application/vnd.google-apps.document");
            const auto destination = temp.filePath(pdf ? "Doc.pdf" : "Doc");
            auto request = source;
            request.insert("local", destination);
            request.insert("operation", "download");
            prepare(n, item);
            n.queue(200, pdf ? "%PDF-test" : "test", {{"Content-Type", pdf ? "application/pdf" : "text/plain"}});
            n.queue(200, json(item));
            const auto result = invoke(n, request);
            QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
            QVERIFY(QFile::exists(destination));
            QCOMPARE(n.calls.at(2).headers.url().path().endsWith("/export"), pdf);
            prepare(n, item);
            QVERIFY(!invoke(n, request).value("ok").toBool());
        }
        Network changed;
        prepare(changed);
        auto item = file();
        item.insert("version", "10");
        changed.queue(200, "test");
        changed.queue(200, json(item));
        auto request = source;
        request.insert("local", temp.filePath("other"));
        request.insert("operation", "download");
        QVERIFY(!invoke(changed, request).value("ok").toBool());
        QVERIFY(!QFile::exists(temp.filePath("other")));
    }

    void createAndEdit()
    {
        Network n;
        root(n);
        listing(n);
        n.queue(200, R"({"ids":["New"]})");
        n.queue(200, json(file("New", "Folder", "Root", folderType)));
        QVERIFY(invoke(n, {{"operation", "mkdir"}, {"path", "/Folder"}}).value("ok").toBool());
        QCOMPARE(n.calls.last().verb, "POST");
        for (const auto action : {"rename", "move", "copy", "delete"}) {
            const bool move = QByteArray(action) == "move", copy = QByteArray(action) == "copy";
            auto request = source;
            request.insert("operation", action);
            prepare(n);
            auto item = file(copy ? "Copy" : "Item", "New", move ? "Folder" : "Root");
            if (QByteArray(action) == "delete") {
                item = file();
                item.insert("trashed", true);
            } else {
                request.insert("target", move ? "/Target/New" : "/New");
                if (move) {
                    request.insert("targetParentId", "Folder");
                    n.queue(200, json(file("Folder", "Target", "Root", folderType)));
                }
                listing(n);
            }
            n.queue(200, json(item));
            const auto result = invoke(n, request);
            QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
            const auto &call = n.calls.last();
            QCOMPARE(call.verb, copy ? "POST" : "PATCH");
            if (!copy) QCOMPARE(call.headers.rawHeader("If-Match"), "\"match\"");
            if (move) QCOMPARE(QUrlQuery(call.headers.url()).queryItemValue("addParents"), "Folder");
            if (QByteArray(action) == "delete") QCOMPARE(call.body, "{\"trashed\":true}");
        }
    }

    void changedItemsAndMissingRevisions()
    {
        Network n;
        auto request = source;
        request.insert("operation", "delete");
        root(n);
        n.queue(200, json(file()));
        QVERIFY(!invoke(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 2);
        prepare(n);
        request.insert("revision", "8");
        QVERIFY(!invoke(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 4);
        request.remove("id");
        QVERIFY(!invoke(n, request).value("ok").toBool());
        QCOMPARE(n.calls.size(), 4);
        auto wrong = grant();
        wrong.root = QUrl("https://wrong.example.test/");
        QVERIFY(!googleDrive(n, wrong, list, [] { return true; }).value("ok").toBool());
        QCOMPARE(n.calls.size(), 4);
    }

    void changedUpload()
    {
        QTemporaryDir dir;
        QFile local(dir.filePath("selected"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write("chosen"), 6);
        local.close();
        const auto revision = HyprShelld::Transfers::describe(local.fileName()).value("identity").toString();
        QVERIFY(!revision.isEmpty());
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write("replacement"), 11);
        local.close();
        Network n;
        root(n);
        listing(n);
        n.queue(200, R"({"ids":["New"]})");
        QVERIFY(!invoke(n, {{"operation", "upload"}, {"path", "/Doc"},
                            {"local", local.fileName()}, {"localIdentity", revision}}).value("ok").toBool());
        QCOMPARE(n.calls.size(), 3);
    }

    void uploadAndResume()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile f(temp.filePath("Upload"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        const int chunk = 8 * 1024 * 1024;
        QVERIFY(f.resize(chunk + 4));
        f.close();
        auto newFile = file("Assigned", "Upload");
        newFile.insert("size", QString::number(chunk + 4));
        const QVariantMap request{{"operation", "upload"}, {"path", "/Upload"}, {"local", f.fileName()}};
        for (bool valid : {false, true}) {
            Network n;
            root(n);
            listing(n);
            n.queue(200, R"({"ids":["Assigned"]})");
            n.queue(200, {}, {{"Location", valid ? session : QByteArray("https://other.example.test/upload?upload_id=opaque")}});
            if (!valid) {
                QVERIFY(!invoke(n, request).value("ok").toBool());
                QCOMPARE(n.calls.size(), 4);
                continue;
            }
            n.queue(503);
            n.queue(308, {}, {{"Range", "bytes=0-8388607"}});
            n.queue(200, json(newFile));
            const auto result = invoke(n, request);
            QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
            QCOMPARE(n.calls.size(), 7);
            QCOMPARE(n.calls[4].body.size(), chunk);
            QCOMPARE(n.calls[5].headers.rawHeader("Content-Range"), "bytes */8388612");
            QCOMPARE(n.calls[6].headers.rawHeader("Content-Range"), "bytes 8388608-8388611/8388612");
            QCOMPARE(n.calls.last().body.size(), 4);
        }
    }
};

QTEST_GUILESS_MAIN(GoogleDriveTest)
#include "google_drive_test.moc"
