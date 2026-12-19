#include "files/drive_local.h"
#include "files/dav_drive.h"

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstring>

using namespace HyprShelld::Drives;

namespace {
const QByteArray version("\"v1\"");

class Response final : public QNetworkReply {
public:
    Response(const QNetworkRequest &request, int status, QByteArray data, const QByteArray &etag,
             qint64 declaredSize, QObject *parent) : QNetworkReply(parent), bytes(std::move(data))
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        setHeader(QNetworkRequest::ContentLengthHeader, declaredSize >= 0 ? declaredSize : bytes.size());
        if (!etag.isEmpty())
            setRawHeader("ETag", etag);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this] {
            if (!isFinished()) {
                emit readyRead();
                finish();
            }
        });
    }
    void abort() override
    {
        setError(OperationCanceledError, "synthetic");
        finish();
    }
    qint64 bytesAvailable() const override { return bytes.size() - offset + QIODevice::bytesAvailable(); }

protected:
    qint64 readData(char *destination, qint64 limit) override
    {
        const auto n = qMin(limit, bytes.size() - offset);
        if (n <= 0) return -1;
        std::memcpy(destination, bytes.constData() + offset, n);
        offset += n;
        return n;
    }

private:
    void finish()
    {
        if (isFinished()) return;
        setFinished(true);
        emit finished();
    }
    QByteArray bytes;
    qint64 offset = 0;
};

class Network final : public QNetworkAccessManager {
public:
    int status = 207;
    qint64 declaredSize = -1;
    int calls = 0;
    QByteArray body, etag;
    QNetworkRequest headers;
    QByteArray verb, sent;
    std::function<void()> during;

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *outgoing) override
    {
        ++calls;
        headers = request;
        verb = op == GetOperation ? "GET" : op == PutOperation ? "PUT"
            : request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray();
        sent = outgoing ? outgoing->readAll() : QByteArray{};
        if (during) during();
        return new Response(request, status, body, etag, declaredSize, this);
    }
};

Access sample(const QString &url = "https://dav.example.test/root/")
{
    Access value;
    value.root = QUrl(url);
    value.login = "sample";
    value.secret = "synthetic";
    return value;
}

QByteArray entry(const QByteArray &href, bool folder = false, const QByteArray &status = "200")
{
    return "<d:response><d:href>" + href + "</d:href><d:propstat><d:prop><d:resourcetype>"
        + (folder ? QByteArray("<d:collection/>") : QByteArray{})
        + "</d:resourcetype><d:getetag>&quot;v1&quot;</d:getetag><d:getcontentlength>3</d:getcontentlength>"
          "<d:getlastmodified>Mon, 01 Dec 2025 12:00:00 GMT</d:getlastmodified></d:prop>"
          "<d:status>HTTP/1.1 " + status + " Result</d:status></d:propstat></d:response>";
}

QByteArray xml(const QByteArray &entries)
{
    return "<d:multistatus xmlns:d=\"DAV:\">" + entries + "</d:multistatus>";
}

bool granted() { return true; }

bool save(const QString &file, const QByteArray &value)
{
    QFile f(file);
    return f.open(QIODevice::WriteOnly) && f.write(value) == value.size();
}

QByteArray read(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}
}

class DavDriveTest final : public QObject {
    Q_OBJECT

private slots:
    void replacedSelection()
    {
        QTemporaryFile file;
        QVERIFY(file.open());
        QCOMPARE(file.write("first"), 5);
        QVERIFY(file.flush());
        const auto id = HyprShelld::Transfers::describe(file.fileName()).value("identity").toString();
        QVERIFY(!id.isEmpty());
        QCOMPARE(file.write("second"), 6);
        QVERIFY(file.flush() && file.seek(0));
        QTemporaryFile staged;
        QVERIFY(!HyprShelld::Drives::snapshot(file, staged, id));
    }

    void roundTrip_data()
    {
        QTest::addColumn<QString>("root");
        QTest::newRow("nextcloud") << QString("https://drive.example.test/remote.php/dav/files/sample/");
        QTest::newRow("fastmail") << QString("https://myfiles.fastmail.com/");
        QTest::newRow("mailbox") << QString("https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
        QTest::newRow("synology") << QString("https://nas.example.test:5006/Volume%201/Office/");
        QTest::newRow("webdav") << QString("https://example.test/collection/Team/");
    }

    void roundTrip()
    {
        QFETCH(QString, root);
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        Network n;
        const auto access = sample(root);
        const auto collection = access.root.path().toUtf8();
        n.body = xml(entry(collection, true) + entry(collection + "File%20one.txt")
            + entry(root.toUtf8() + "Archive/", true));
        auto run = [&](const QVariantMap &request) { return dav(n, access, request, granted); };
        const auto result = run({{"operation", "list"}, {"path", "/"}});
        QVERIFY2(result.value("ok").toBool(), qPrintable(result.value("error").toString()));
        const auto rows = result.value("items").toList();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toMap().value("name").toString(), "File one.txt");
        QCOMPARE(rows.first().toMap().value("path").toString(), "/File one.txt");
        QCOMPARE(rows.first().toMap().value("size").toLongLong(), 3);
        QCOMPARE(rows.first().toMap().value("modified").toString(), "2025-12-01T12:00:00Z");
        QCOMPARE(rows.first().toMap().value("revision").toString(), version);
        QVERIFY(rows.last().toMap().value("folder").toBool());
        QCOMPARE(n.verb, "PROPFIND");
        QCOMPARE(n.headers.url(), access.root);
        QCOMPARE(n.headers.rawHeader("Depth"), "1");
        QVERIFY(n.headers.rawHeader("Authorization").startsWith("Basic "));
        QCOMPARE(n.headers.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::ManualRedirectPolicy));

        const auto file = temp.filePath("download.txt");
        n.body = "abc";
        n.status = 200;
        n.etag = version;
        QVERIFY(run({{"operation", "download"}, {"path", "/File one.txt"}, {"local", file},
                     {"revision", version}}).value("ok").toBool());
        QCOMPARE(n.verb, "GET");
        QCOMPARE(n.headers.rawHeader("If-Match"), version);
        QCOMPARE(n.headers.url().toEncoded(), root.toUtf8() + "File%20one.txt");
        QCOMPARE(read(file), "abc");

        n.body.clear();
        n.status = 201;
        QVERIFY(run({{"operation", "upload"}, {"path", "/New.txt"}, {"local", file}}).value("ok").toBool());
        QCOMPARE(n.verb, "PUT");
        QCOMPARE(n.headers.rawHeader("If-None-Match"), "*");
        QCOMPARE(n.sent, "abc");
        n.status = 204;
        QVERIFY(run({{"operation", "upload"}, {"path", "/New.txt"}, {"local", file},
                     {"revision", version}}).value("ok").toBool());
        QCOMPARE(n.headers.rawHeader("If-Match"), version);
        QVERIFY(!n.headers.hasRawHeader("If-None-Match"));
        n.status = 201;
        QVERIFY(run({{"operation", "mkdir"}, {"path", "/Ideas"}}).value("ok").toBool());
        QCOMPARE(n.verb, "MKCOL");
        QCOMPARE(n.headers.url().toEncoded(), root.toUtf8() + "Ideas/");
        for (const auto &action : {"copy", "move", "rename"}) {
            QVERIFY(run({{"operation", action}, {"path", "/New.txt"}, {"target", "/Ideas/New.txt"},
                         {"revision", version}}).value("ok").toBool());
            QCOMPARE(n.verb, QByteArray(action) == "copy" ? "COPY" : "MOVE");
            QCOMPARE(n.headers.rawHeader("Destination"), root.toUtf8() + "Ideas/New.txt");
            QCOMPARE(n.headers.rawHeader("Overwrite"), "F");
            QCOMPARE(n.headers.rawHeader("If-Match"), version);
        }
        n.status = 204;
        QVERIFY(run({{"operation", "delete"}, {"path", "/New.txt"}, {"revision", version}}).value("ok").toBool());
        QCOMPARE(n.verb, "DELETE");
        QCOMPARE(n.headers.rawHeader("If-Match"), version);
    }

    void unsafeListingNeverPublishesPartialResults()
    {
        Network n;
        const auto self = entry("/root/", true);
        const auto good = entry("/root/one");
        const auto start = self + good;
        for (const auto &body : {xml(good), xml(start + good), xml(start + entry("/root/two", false, "403")),
            xml(start + entry("https://other.example.test/root/two")), xml(start + entry("/elsewhere/two")),
            xml(start + entry("/root/a%2fb")), xml(start + entry("/root/a/b")), xml(start + entry("/root/%2e%2e")),
            xml(start + entry("/root/a%252Fb")), xml(start + entry("/root/two?key")),
            xml(start + entry("//host/root/two")), xml(start + entry("/root/about#fragment")),
            QByteArray("<!DOCTYPE x>") + xml(start), xml(start).chopped(4)}) {
            n.body = body;
            const auto result = dav(n, sample(), {{"operation", "list"}, {"path", "/"}}, granted);
            QVERIFY(!result.value("ok").toBool());
            QVERIFY(!result.contains("items"));
        }
    }

    void incompleteResponse()
    {
        Network n;
        n.body = xml(entry("/root/", true) + entry("/root/one"));
        n.declaredSize = n.body.size() + 1;
        const auto listing = dav(n, sample(), {{"operation", "list"}, {"path", "/"}}, granted);
        QVERIFY(!listing.value("ok").toBool());
        QVERIFY(!listing.contains("items"));
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        n.status = 200;
        n.body = "partial";
        const auto file = temp.filePath("target");
        QVERIFY(!dav(n, sample(), {{"operation", "download"}, {"path", "/one"}, {"local", file}}, granted)
            .value("ok").toBool());
        QVERIFY(!QFile::exists(file));
    }

    void onlyAuthorizedRequests()
    {
        Network n;
        for (const auto &root : {"http://example.test/", "https://test@example.test/dav/",
                                "https://example.test/dav/?token", "https://example.test/%2f/"})
            QVERIFY(!dav(n, sample(root), {{"operation", "list"}, {"path", "/"}}, granted).value("ok").toBool());
        for (const auto &path : {"/", "../relative", "//wrong", "/a/./b", "/a/../../b", "/a%2Fb", "/a\\b"})
            QVERIFY(!dav(n, sample(), {{"operation", "delete"}, {"path", path}, {"revision", version}},
                         granted).value("ok").toBool());
        for (const auto &tag : {"", "*", "W/\"weak\"", "\"a\"\r\nX: injected"})
            QVERIFY(!dav(n, sample(), {{"operation", "delete"}, {"path", "/file"}, {"revision", tag}},
                         granted).value("ok").toBool());
        QVERIFY(!dav(n, sample(), {{"operation", "move"}, {"path", "/a"}, {"target", "/a/b"},
                                   {"revision", version}}, granted).value("ok").toBool());
        QVERIFY(!dav(n, sample(), {{"operation", "list"}, {"path", "/"}}, [] { return false; }).value("ok").toBool());
        QCOMPARE(n.calls, 0);
    }

    void downloadsNeverReplaceOrPublishAfterRevocation()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        Network n;
        n.status = 200;
        n.body = "new";
        const auto file = temp.filePath("target");
        const auto existing = temp.filePath("existing");
        const auto link = temp.filePath("link");
        QVERIFY(save(existing, "original"));
        QVERIFY(QFile::link(existing, link));
        bool available = true;
        auto download = [&](const QString &out) {
            return dav(n, sample(), {{"operation", "download"}, {"path", "/remote"}, {"local", out},
                                      {"revision", version}}, [&] { return available; }).value("ok").toBool();
        };
        QVERIFY(!download(existing));
        QVERIFY(!download(link));
        QVERIFY(!dav(n, sample(), {{"operation", "upload"}, {"path", "/file"}, {"local", link}}, granted)
            .value("ok").toBool());
        QCOMPARE(n.calls, 0);
        n.etag = "\"v2\"";
        QVERIFY(!download(file));
        QVERIFY(!QFile::exists(file));
        n.etag = version;
        n.during = [&] { available = false; };
        QVERIFY(!download(file));
        QVERIFY(!QFile::exists(file));
        available = true;
        n.during = [&] { QVERIFY(save(file, "collision")); };
        QVERIFY(!download(file));
        QCOMPARE(read(file), "collision");
        QCOMPARE(read(existing), "original");
        QCOMPARE(QDir(temp.path()).entryList(QDir::Hidden | QDir::Files).size(), 3);
    }

    void serverFailures()
    {
        Network n;
        for (const int status : {207, 301, 307, 401, 403, 409, 412, 423, 500, 507}) {
            n.status = status;
            const auto result = dav(n, sample(), {{"operation", "delete"}, {"path", "/file"},
                                                   {"revision", version}}, granted);
            QVERIFY(!result.value("ok").toBool());
            QVERIFY(!result.value("error").toString().isEmpty());
        }
        QCOMPARE(n.calls, 10);
    }
};

QTEST_GUILESS_MAIN(DavDriveTest)

#include "dav_drive_test.moc"
