#include "accountsd/webdav_provider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTest>
#include <QTimer>

#include <cstring>

using namespace HyprShelld;

namespace {

const QString server = QStringLiteral("https://dav.example.test/files/");
const QString user = QStringLiteral("person@example.test");
const QString password = QStringLiteral("synthetic-files-password");

struct Reply final {
  Reply(int statusValue = 207, QByteArray bodyValue = {},
        QUrl redirectValue = {},
        QNetworkReply::NetworkError errorValue = QNetworkReply::NoError,
        bool stalledValue = false,
        QList<QPair<QByteArray, QByteArray>> headersValue = {})
      : status(statusValue), body(std::move(bodyValue)),
        redirect(std::move(redirectValue)), error(errorValue),
        stalled(stalledValue), headers(std::move(headersValue)) {}

  int status = 207;
  QByteArray body;
  QUrl redirect;
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
  bool stalled = false;
  QList<QPair<QByteArray, QByteArray>> headers;
};

class FakeReply final : public QNetworkReply {
public:
  FakeReply(const QNetworkRequest &request,
            QNetworkAccessManager::Operation operation, Reply response,
            QObject *parent)
      : QNetworkReply(parent), body_(std::move(response.body)) {
    setRequest(request);
    setUrl(request.url());
    setOperation(operation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
    if (!response.redirect.isEmpty())
      setAttribute(QNetworkRequest::RedirectionTargetAttribute,
                   response.redirect);
    for (const auto &header : response.headers)
      setRawHeader(header.first, header.second);
    if (response.error != NoError)
      setError(response.error, QStringLiteral("private synthetic diagnostic"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled)
      QTimer::singleShot(0, this, [this] {
        if (isFinished())
          return;
        available_ = true;
        emit readyRead();
        if (!isFinished()) {
          setFinished(true);
          emit finished();
        }
      });
  }

  void abort() override {
    if (isFinished())
      return;
    setError(OperationCanceledError, QStringLiteral("cancelled"));
    setFinished(true);
    emit finished();
  }

  qint64 bytesAvailable() const override {
    return (available_ ? body_.size() - offset_ : 0) +
           QIODevice::bytesAvailable();
  }

protected:
  qint64 readData(char *destination, qint64 maximum) override {
    if (!available_)
      return 0;
    const qint64 count = qMin(maximum, body_.size() - offset_);
    if (count <= 0)
      return -1;
    std::memcpy(destination, body_.constData() + offset_, size_t(count));
    offset_ += count;
    return count;
  }

private:
  QByteArray body_;
  qint64 offset_ = 0;
  bool available_ = false;
};

class FakeNetwork final : public QNetworkAccessManager {
public:
  struct Request final {
    Operation operation;
    QNetworkRequest request;
    QByteArray body;
  };

  QQueue<Reply> replies;
  QList<Request> requests;
  QPointer<FakeReply> lastReply;

protected:
  QNetworkReply *createRequest(Operation operation,
                               const QNetworkRequest &request,
                               QIODevice *outgoing) override {
    requests.push_back(
        {operation, request, outgoing ? outgoing->readAll() : QByteArray{}});
    Reply response;
    if (replies.isEmpty()) {
      response.status = 0;
      response.error = QNetworkReply::UnknownNetworkError;
    } else {
      response = replies.dequeue();
    }
    lastReply =
        new FakeReply(request, operation, std::move(response), this);
    return lastReply;
  }
};

QByteArray multistatus(const QByteArray &contents) {
  return "<d:multistatus xmlns:d=\"DAV:\">" + contents +
         "</d:multistatus>";
}

QByteArray propstat(const QByteArray &properties, int status = 200) {
  return "<d:propstat><d:prop>" + properties +
         "</d:prop><d:status>HTTP/1.1 " + QByteArray::number(status) +
         " Status</d:status></d:propstat>";
}

QByteArray response(const QByteArray &href, const QByteArray &properties,
                    int status = 200) {
  return "<d:response><d:href>" + href + "</d:href>" +
         propstat(properties, status) + "</d:response>";
}

QByteArray properties(const QByteArray &name = "Files",
                      const QByteArray &available = "900",
                      const QByteArray &used = "100") {
  QByteArray result = "<d:resourcetype><d:collection/></d:resourcetype>";
  if (!name.isNull())
    result += "<d:displayname>" + name + "</d:displayname>";
  if (!available.isNull())
    result += "<d:quota-available-bytes>" + available +
              "</d:quota-available-bytes>";
  if (!used.isNull())
    result +=
        "<d:quota-used-bytes>" + used + "</d:quota-used-bytes>";
  return result;
}

QByteArray rootResponse(const QByteArray &href = "/files/",
                        const QByteArray &values = properties()) {
  return multistatus(response(href, values));
}

void enqueueOptions(FakeNetwork &network) {
  network.replies.enqueue(
      {200,
       "ignored, bounded options body",
       {},
       QNetworkReply::NoError,
       false,
       {{"DAV", "1, 2, extended-mkcol"},
        {"Allow", "OPTIONS, GET, HEAD, PROPFIND, PUT, PATCH"}}});
}

void enqueueSuccess(FakeNetwork &network,
                    const QByteArray &body = rootResponse()) {
  enqueueOptions(network);
  network.replies.enqueue({207, body});
}

WebDavProvider::Options fastOptions() { return {1000, 5000}; }

} // namespace

class WebDavProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void canonicalRoot_data() {
    QTest::addColumn<QString>("preset");
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("login");
    QTest::addColumn<QString>("expected");
    QTest::newRow("fastmail")
        << QStringLiteral("fastmail") << QString{} << user
        << QStringLiteral("https://myfiles.fastmail.com/");
    QTest::newRow("fastmail-explicit")
        << QStringLiteral("fastmail")
        << QStringLiteral("HTTPS://MYFILES.FASTMAIL.COM:443") << user
        << QStringLiteral("https://myfiles.fastmail.com/");
    QTest::newRow("mailbox")
        << QStringLiteral("mailbox") << QString{} << user
        << QStringLiteral(
               "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
    QTest::newRow("generic")
        << QStringLiteral("webdav")
        << QStringLiteral("https://dav.example.test/files") << user << server;
    QTest::newRow("synology-port")
        << QStringLiteral("synology")
        << QStringLiteral("https://nas.example.test:5006/shared") << user
        << QStringLiteral("https://nas.example.test:5006/shared/");
    QTest::newRow("nextcloud")
        << QStringLiteral("nextcloud")
        << QStringLiteral("https://cloud.example.test/nextcloud/") << user
        << QStringLiteral("https://cloud.example.test/nextcloud/remote.php/dav/files/person@example.test/");
    QTest::newRow("unknown")
        << QStringLiteral("custom") << server << user << QString{};
    QTest::newRow("wrong-fixed")
        << QStringLiteral("fastmail") << server << user << QString{};
    QTest::newRow("nextcloud-bad-login")
        << QStringLiteral("nextcloud")
        << QStringLiteral("https://cloud.example.test")
        << QStringLiteral("bad/name") << QString{};
    const QStringList invalid{
        QStringLiteral("http://dav.example.test/files"),
        QStringLiteral("https://user:secret@dav.example.test/files"),
        server + QStringLiteral("?secret=1"),
        server + QStringLiteral("#fragment"),
        QStringLiteral("https://dav.example.test/a/../files"),
        QStringLiteral("https://dav.example.test/a/%2e%2e/files"),
        QStringLiteral("https://dav.example.test/a%2fb"),
        QStringLiteral("https://dav.example.test/a%5cb"),
        QStringLiteral("https://dav.example.test/a%252fb"),
        QStringLiteral("https://dav.example.test/%0a"),
        QStringLiteral("https://dav.example.test/a//b"),
        QStringLiteral("https://dav.example.test:0"), QString{}};
    for (qsizetype i = 0; i < invalid.size(); ++i)
      QTest::newRow(qPrintable(QStringLiteral("unsafe-%1").arg(i)))
          << QStringLiteral("webdav") << invalid[i] << user << QString{};
  }

  void canonicalRoot() {
    QFETCH(QString, preset);
    QFETCH(QString, input);
    QFETCH(QString, login);
    QFETCH(QString, expected);
    QCOMPARE(WebDavProvider::canonicalRoot(preset, input, login), expected);
    if (!expected.isEmpty())
      QVERIFY(validWebDavRoot(preset, expected));
  }

  void endpointIsOriginAndPathBounded() {
    QVERIFY(webDavEndpointAllowed("webdav", server, QUrl(server)));
    QVERIFY(webDavEndpointAllowed(
        "webdav", server, QUrl(server + QStringLiteral("canonical/"))));
    QVERIFY(!webDavEndpointAllowed(
        "webdav", server, QUrl("https://dav.example.test/files-sibling/")));
    QVERIFY(!webDavEndpointAllowed(
        "webdav", server, QUrl("https://other.example.test/files/")));
    QVERIFY(!webDavEndpointAllowed(
        "webdav", server, QUrl("https://dav.example.test:8443/files/")));
    QVERIFY(!webDavEndpointAllowed(
        "webdav", server, QUrl("https://dav.example.test/files/?token=x")));
  }

  void completeMetadataOnlyProbe() {
    FakeNetwork network;
    enqueueSuccess(network);
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QVERIFY(provider.busy());
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!provider.busy());

    const auto result = qvariant_cast<WebDavDiscovery>(done.front().front());
    QCOMPARE(result.rootUrl, server);
    QCOMPARE(result.displayName, QStringLiteral("Files"));
    QCOMPARE(result.davCompliance,
             QStringList({QStringLiteral("1"), QStringLiteral("2"),
                          QStringLiteral("extended-mkcol")}));
    QCOMPARE(result.advertisedMethods,
             QStringList({QStringLiteral("GET"), QStringLiteral("HEAD"),
                          QStringLiteral("OPTIONS"),
                          QStringLiteral("PROPFIND"), QStringLiteral("PUT")}));
    QCOMPARE(result.quotaAvailableBytes.value(), quint64(900));
    QCOMPARE(result.quotaUsedBytes.value(), quint64(100));
    QVERIFY(validWebDavDiscovery("webdav", result));

    QCOMPARE(network.requests.size(), 2);
    QCOMPARE(network.requests[0].request.attribute(
                 QNetworkRequest::CustomVerbAttribute).toByteArray(),
             QByteArray("OPTIONS"));
    QVERIFY(network.requests[0].body.isEmpty());
    QVERIFY(!network.requests[0].request.hasRawHeader("Depth"));
    QCOMPARE(network.requests[1].request.attribute(
                 QNetworkRequest::CustomVerbAttribute).toByteArray(),
             QByteArray("PROPFIND"));
    QCOMPARE(network.requests[1].request.rawHeader("Depth"), QByteArray("0"));
    QVERIFY(network.requests[1].body.contains("resourcetype"));
    QVERIFY(network.requests[1].body.contains("quota-available-bytes"));
    QVERIFY(!network.requests[1].body.contains("allprop"));
    for (const auto &request : network.requests) {
      QCOMPARE(request.operation, QNetworkAccessManager::CustomOperation);
      QCOMPARE(request.request.rawHeader("Authorization"),
               QByteArray("Basic ") +
                   (user.toUtf8() + ':' + password.toUtf8()).toBase64());
      QCOMPARE(request.request.attribute(
                   QNetworkRequest::RedirectPolicyAttribute).toInt(),
               int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.request.attribute(
                   QNetworkRequest::CookieLoadControlAttribute).toInt(),
               int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(
                   QNetworkRequest::CookieSaveControlAttribute).toInt(),
               int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(
                   QNetworkRequest::AuthenticationReuseAttribute).toInt(),
               int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(
                   QNetworkRequest::CacheSaveControlAttribute).toBool(),
               false);
      QCOMPARE(request.request.sslConfiguration().peerVerifyMode(),
               QSslSocket::VerifyPeer);
      QVERIFY(!request.body.contains(password.toUtf8()));
    }
  }

  void optionalPropertiesMayBeAbsent() {
    FakeNetwork network;
    enqueueOptions(network);
    const auto absent =
        propstat("<d:displayname/><d:quota-available-bytes/>"
                 "<d:quota-used-bytes/>",
                 404);
    network.replies.enqueue(
        {207,
         multistatus("<d:response><d:href>/files/</d:href>" +
                     propstat("<d:resourcetype><d:collection/>"
                              "</d:resourcetype>") +
                     absent + "</d:response>")});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    const auto result = qvariant_cast<WebDavDiscovery>(done.front().front());
    QVERIFY(result.displayName.isEmpty());
    QVERIFY(!result.quotaAvailableBytes);
    QVERIFY(!result.quotaUsedBytes);
  }

  void optionsNotAllowedStillProbesProperties() {
    FakeNetwork network;
    network.replies.enqueue(
        {405, {}, {}, QNetworkReply::ContentOperationNotPermittedError});
    network.replies.enqueue({207, rootResponse()});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    const auto result = qvariant_cast<WebDavDiscovery>(done.front().front());
    QVERIFY(result.davCompliance.isEmpty());
    QVERIFY(result.advertisedMethods.isEmpty());
    QCOMPARE(network.requests.size(), 2);
  }

  void malformedProperties_data() {
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("code");
    QTest::newRow("wrong-root")
        << QByteArray("<multistatus/>") << QStringLiteral("invalid-response");
    QTest::newRow("broken")
        << QByteArray("<d:multistatus xmlns:d=\"DAV:\">")
        << QStringLiteral("invalid-response");
    QTest::newRow("dtd")
        << QByteArray("<!DOCTYPE d:multistatus [<!ENTITY x 'secret'>]>") +
               rootResponse()
        << QStringLiteral("invalid-response");
    QTest::newRow("trailing-document")
        << rootResponse() + QByteArray("<other/>")
        << QStringLiteral("invalid-response");
    QTest::newRow("no-response")
        << multistatus({}) << QStringLiteral("invalid-response");
    QTest::newRow("multiple-response")
        << multistatus(response("/files/", properties()) +
                       response("/files/", properties()))
        << QStringLiteral("invalid-response");
    QTest::newRow("wrong-href")
        << rootResponse("/files/child/") << QStringLiteral("invalid-response");
    QTest::newRow("foreign-href")
        << rootResponse("https://evil.example.test/files/")
        << QStringLiteral("unsafe-endpoint");
    QTest::newRow("not-collection")
        << rootResponse("/files/", "<d:resourcetype/>")
        << QStringLiteral("discovery-unavailable");
    QTest::newRow("type-absent")
        << rootResponse("/files/", "<d:displayname>Files</d:displayname>")
        << QStringLiteral("discovery-unavailable");
    QTest::newRow("type-404")
        << multistatus(response(
               "/files/", "<d:resourcetype><d:collection/></d:resourcetype>",
               404))
        << QStringLiteral("discovery-unavailable");
    QTest::newRow("duplicate-type")
        << rootResponse("/files/",
                        "<d:resourcetype><d:collection/></d:resourcetype>"
                        "<d:resourcetype><d:collection/></d:resourcetype>")
        << QStringLiteral("invalid-response");
    QTest::newRow("bad-quota")
        << rootResponse("/files/", properties("Files", "nine", "100"))
        << QStringLiteral("invalid-response");
    QTest::newRow("quota-overflow")
        << rootResponse("/files/",
                        properties("Files", "18446744073709551616", "100"))
        << QStringLiteral("invalid-response");
    QTest::newRow("unsafe-name")
        << rootResponse(
               "/files/",
               properties("Files &#x202E; private", QByteArray(), QByteArray()))
        << QStringLiteral("invalid-response");
    QTest::newRow("depth-limit")
        << QByteArray("<a>").repeated(33) + QByteArray("</a>").repeated(33)
        << QStringLiteral("invalid-response");
    QTest::newRow("token-limit")
        << multistatus(QByteArray("<unknown/>").repeated(5000))
        << QStringLiteral("invalid-response");
    QTest::newRow("body-limit")
        << QByteArray(256 * 1024 + 1, 'x')
        << QStringLiteral("invalid-response");
  }

  void malformedProperties() {
    QFETCH(QByteArray, body);
    QFETCH(QString, code);
    FakeNetwork network;
    enqueueOptions(network);
    network.replies.enqueue({207, body});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), code);
    QCOMPARE(done.size(), 0);
    QVERIFY(!provider.busy());
    QCOMPARE(network.requests.size(), 2);
  }

  void malformedOptionsHeaders_data() {
    QTest::addColumn<QByteArray>("name");
    QTest::addColumn<QByteArray>("value");
    QTest::newRow("empty-dav-token") << QByteArray("DAV") << QByteArray("1,,2");
    QTest::newRow("dav-space") << QByteArray("DAV") << QByteArray("1, bad value");
    QTest::newRow("bad-method") << QByteArray("Allow") << QByteArray("GET, BAD METHOD");
    QTest::newRow("header-bound")
        << QByteArray("DAV") << QByteArray(8 * 1024 + 1, 'a');
  }

  void malformedOptionsHeaders() {
    QFETCH(QByteArray, name);
    QFETCH(QByteArray, value);
    FakeNetwork network;
    network.replies.enqueue(
        {200, {}, {}, QNetworkReply::NoError, false, {{name, value}}});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(),
             QStringLiteral("invalid-response"));
    QCOMPARE(network.requests.size(), 1);
  }

  void sameOriginPathBoundedRedirectPreservesMethod() {
    FakeNetwork network;
    network.replies.enqueue({307, {}, QUrl("/files/canonical/")});
    enqueueOptions(network);
    network.replies.enqueue(
        {207, rootResponse("/files/canonical/")});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests[0].request.attribute(
                 QNetworkRequest::CustomVerbAttribute).toByteArray(),
             QByteArray("OPTIONS"));
    QCOMPARE(network.requests[1].request.attribute(
                 QNetworkRequest::CustomVerbAttribute).toByteArray(),
             QByteArray("OPTIONS"));
    QCOMPARE(network.requests[2].request.attribute(
                 QNetworkRequest::CustomVerbAttribute).toByteArray(),
             QByteArray("PROPFIND"));
    QCOMPARE(network.requests[2].request.url(),
             QUrl("https://dav.example.test/files/canonical/"));
    QCOMPARE(qvariant_cast<WebDavDiscovery>(done.front().front()).rootUrl,
             server);
  }

  void unsafeRedirects_data() {
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("url");
    QTest::newRow("cross-origin")
        << 301 << QStringLiteral("https://evil.example.test/files/");
    QTest::newRow("port-change")
        << 302 << QStringLiteral("https://dav.example.test:8443/files/");
    QTest::newRow("downgrade")
        << 307 << QStringLiteral("http://dav.example.test/files/");
    QTest::newRow("see-other") << 303 << QStringLiteral("/files/canonical/");
    QTest::newRow("sibling") << 308 << QStringLiteral("/files-sibling/");
    QTest::newRow("traversal") << 308 << QStringLiteral("/files/a/../b/");
    QTest::newRow("query") << 301 << QStringLiteral("/files/?secret=1");
    QTest::newRow("loop") << 301 << QStringLiteral("/files/");
    QTest::newRow("userinfo")
        << 301
        << QStringLiteral("https://person:secret@dav.example.test/files/");
  }

  void unsafeRedirects() {
    QFETCH(int, status);
    QFETCH(QString, url);
    FakeNetwork network;
    network.replies.enqueue({status, {}, QUrl(url)});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(),
             QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 1);
  }

  void redirectBound() {
    FakeNetwork network;
    for (int i = 0; i < 6; ++i)
      network.replies.enqueue(
          {301, {}, QUrl(QStringLiteral("/files/r%1/").arg(i))});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(),
             QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 6);
  }

  void failures_data() {
    QTest::addColumn<bool>("propertiesStage");
    QTest::addColumn<int>("status");
    QTest::addColumn<int>("error");
    QTest::addColumn<QString>("code");
    QTest::newRow("credentials-options")
        << false << 401 << int(QNetworkReply::AuthenticationRequiredError)
        << QStringLiteral("credentials-rejected");
    QTest::newRow("permission-properties")
        << true << 403 << int(QNetworkReply::ContentAccessDenied)
        << QStringLiteral("access-denied");
    QTest::newRow("not-found")
        << true << 404 << int(QNetworkReply::ContentNotFoundError)
        << QStringLiteral("discovery-unavailable");
    QTest::newRow("rate-limit")
        << false << 429 << int(QNetworkReply::NoError)
        << QStringLiteral("server-unavailable");
    QTest::newRow("server")
        << true << 503 << int(QNetworkReply::ServiceUnavailableError)
        << QStringLiteral("server-unavailable");
    QTest::newRow("tls")
        << false << 0 << int(QNetworkReply::SslHandshakeFailedError)
        << QStringLiteral("tls");
    QTest::newRow("offline")
        << false << 0 << int(QNetworkReply::HostNotFoundError)
        << QStringLiteral("network");
    QTest::newRow("timeout")
        << true << 0 << int(QNetworkReply::TimeoutError)
        << QStringLiteral("timed-out");
    QTest::newRow("non-multistatus")
        << true << 200 << int(QNetworkReply::NoError)
        << QStringLiteral("invalid-response");
  }

  void failures() {
    QFETCH(bool, propertiesStage);
    QFETCH(int, status);
    QFETCH(int, error);
    QFETCH(QString, code);
    FakeNetwork network;
    if (propertiesStage)
      enqueueOptions(network);
    network.replies.enqueue(
        {status, {}, {}, QNetworkReply::NetworkError(error)});
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), code);
    QVERIFY(!provider.busy());
  }

  void invalidCredentialsNeverSend() {
    FakeNetwork network;
    WebDavProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, "user:bad", password);
    provider.start("webdav", server, user, QString{});
    provider.start("webdav", server, user, QStringLiteral("secret\n"));
    QCOMPARE(failed.size(), 3);
    QCOMPARE(network.requests.size(), 0);
  }

  void cancellationReplacementAndTimeout() {
    FakeNetwork network;
    network.replies.enqueue(
        {200, {}, {}, QNetworkReply::NoError, true});
    WebDavProvider provider(&network, {30, 100});
    QSignalSpy done(&provider, &WebDavProvider::discovered);
    QSignalSpy failed(&provider, &WebDavProvider::failed);
    provider.start("webdav", server, user, password);
    provider.cancel();
    QVERIFY(!provider.busy());
    QTest::qWait(40);
    QCOMPARE(failed.size(), 0);

    enqueueSuccess(network);
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(done.size(), 1);

    network.replies.enqueue(
        {200, {}, {}, QNetworkReply::NoError, true});
    provider.start("webdav", server, user, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(),
             QStringLiteral("timed-out"));
    QVERIFY(!provider.busy());
  }

  void metadataValidation() {
    WebDavDiscovery result;
    result.rootUrl = server;
    result.displayName = QStringLiteral("Files");
    result.davCompliance = {QStringLiteral("1"), QStringLiteral("2")};
    result.advertisedMethods = {QStringLiteral("GET"),
                                QStringLiteral("PROPFIND")};
    result.quotaAvailableBytes = 900;
    QVERIFY(validWebDavDiscovery("webdav", result));

    auto invalid = result;
    invalid.rootUrl = QStringLiteral("https://other.example.test/");
    QVERIFY(validWebDavDiscovery("webdav", invalid));
    invalid = result;
    invalid.rootUrl.chop(1);
    QVERIFY(!validWebDavDiscovery("webdav", invalid));
    invalid = result;
    invalid.davCompliance = {QStringLiteral("2"), QStringLiteral("1")};
    QVERIFY(!validWebDavDiscovery("webdav", invalid));
    invalid = result;
    invalid.advertisedMethods = {QStringLiteral("PATCH")};
    QVERIFY(!validWebDavDiscovery("webdav", invalid));
    invalid = result;
    invalid.displayName = QString(257, QLatin1Char('a'));
    QVERIFY(!validWebDavDiscovery("webdav", invalid));
  }
};

QTEST_GUILESS_MAIN(WebDavProviderTest)
#include "webdav_provider_test.moc"
