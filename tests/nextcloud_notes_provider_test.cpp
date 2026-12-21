#include "accountsd/nextcloud_notes_provider.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTest>

#include <cstring>

using HyprShelld::Accounts::NextcloudNotesProvider;

namespace {

const QString server = "https://cloud.example.test:8443/team/cloud/";
const QString login = "pat@example.test";
const QString password = "synthetic-password";
const QByteArray capabilities =
    R"({"ocs":{"meta":{"status":"ok","statuscode":200},"data":{"capabilities":{"notes":{"api_version":["0.2","1.2"]}}}}})";
const QByteArray original =
    R"({"id":76,"etag":"first","title":"Old","content":"Old text","favorite":false,"readonly":false,"error":false,"category":"Work/Docs","internalPath":"private"})";
const QByteArray saved =
    R"json({"id":76,"etag":"second","title":"New (2)","content":"Hello\nworld","favorite":true,"readonly":false,"error":false})json";
const QByteArray list = R"({"op":"list"})";
const QByteArray get = R"({"op":"get","id":"76"})";
const QByteArray create =
    R"({"op":"create","title":"New","content":"Hello\nworld","favorite":true})";
const QByteArray update =
    R"({"op":"update","id":"76","etag":"first","title":"New","content":"Hello\nworld","favorite":true})";
const QByteArray removeNote = R"({"op":"delete","id":"76","etag":"first"})";

struct Response {
  QByteArray body;
  int status = 200;
  QMap<QByteArray, QByteArray> headers{};
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
};

class Reply final : public QNetworkReply {
public:
  Reply(const QNetworkRequest &request, const Response &response, QObject *parent)
      : QNetworkReply(parent), body_(response.body) {
    setRequest(request);
    setUrl(request.url());
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
    if (!response.headers.contains("Content-Type"))
      setRawHeader("Content-Type", "application/json; charset=utf-8");
    if (!response.headers.contains("Content-Length"))
      setHeader(QNetworkRequest::ContentLengthHeader, body_.size());
    if (!request.url().path().contains("/ocs/") &&
        !response.headers.contains("X-Notes-API-Versions"))
      setRawHeader("X-Notes-API-Versions", "0.2, 1.4");
    for (const auto &[name, value] : response.headers.asKeyValueRange())
      setRawHeader(name, value);
    if (response.error != NoError)
      setError(response.error, "private diagnostic");
    open(ReadOnly | Unbuffered);
    if (response.status != 0)
      QTimer::singleShot(0, this, [this] {
        if (isFinished())
          return;
        emit readyRead();
        if (!isFinished()) {
          setFinished(true);
          emit finished();
        }
      });
  }
  void abort() override {
    setError(OperationCanceledError, "cancelled");
    setFinished(true);
    emit finished();
  }
  qint64 bytesAvailable() const override {
    return body_.size() - offset_ + QIODevice::bytesAvailable();
  }

protected:
  qint64 readData(char *destination, qint64 limit) override {
    const auto count = qMin(limit, body_.size() - offset_);
    if (count <= 0)
      return -1;
    std::memcpy(destination, body_.constData() + offset_, size_t(count));
    offset_ += count;
    return count;
  }

private:
  QByteArray body_;
  qint64 offset_ = 0;
};

class Network final : public QNetworkAccessManager {
public:
  struct Request {
    Operation op;
    QNetworkRequest headers;
    QByteArray body;
    bool replayable;
  };
  QList<Request> requests;
  QList<Response> responses{{capabilities}};

protected:
  QNetworkReply *createRequest(Operation op, const QNetworkRequest &request,
                               QIODevice *outgoing) override {
    const auto body = outgoing ? outgoing->readAll() : QByteArray{};
    const bool replayable = outgoing && (!outgoing->isSequential() || outgoing->reset());
    requests.append({op, request, body, replayable});
    return new Reply(request, responses.empty() ? Response{{}, 500} : responses.takeFirst(), this);
  }
};

QJsonObject run(Network &network, const QByteArray &request, int timeoutMs = 1000) {
  NextcloudNotesProvider provider(&network, timeoutMs);
  QSignalSpy spy(&provider, &NextcloudNotesProvider::finished);
  provider.start(server, login, password, request);
  if (spy.empty())
    spy.wait(3000);
  if (spy.size() != 1)
    return {};
  return QJsonDocument::fromJson(spy.front().front().toByteArray()).object();
}

QJsonObject error(const QString &code) { return {{"error", code}}; }

} // namespace

class NextcloudNotesProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void listIsPrivateAndScoped() {
    Network network;
    network.responses.first().body.replace("1.2", "1.13");
    network.responses.append(
        {R"([{"id":9007199254740993,"etag":"abc","title":"hidden","internalPath":"private"}])"});
    const auto result = run(network, list);
    QCOMPARE(
        result,
        QJsonDocument::fromJson(R"({"notes":[{"id":"9007199254740993","etag":"abc"}]})").object());
    QCOMPARE(network.requests.size(), 2);
    QCOMPARE(network.requests.first().headers.url(),
             QUrl(server + "ocs/v2.php/cloud/capabilities?format=json"));
    QCOMPARE(network.requests.first().headers.rawHeader("OCS-APIRequest"), "true");
    QCOMPARE(network.requests.last().headers.url(),
             QUrl(server + "index.php/apps/notes/api/v1/notes?exclude=content"));
    for (const auto &call : std::as_const(network.requests)) {
      QCOMPARE(call.op, Network::GetOperation);
      QCOMPARE(call.headers.rawHeader("Authorization"),
               "Basic " + (login.toUtf8() + ':' + password.toUtf8()).toBase64());
      QCOMPARE(call.headers.rawHeader("Cache-Control"), "no-store");
      QCOMPARE(call.headers.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
               int(QNetworkRequest::ManualRedirectPolicy));
      for (auto attr : {QNetworkRequest::CookieLoadControlAttribute,
                        QNetworkRequest::CookieSaveControlAttribute,
                        QNetworkRequest::AuthenticationReuseAttribute})
        QCOMPARE(call.headers.attribute(attr).toInt(), int(QNetworkRequest::Manual));
      QVERIFY(!call.headers.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool());
      QCOMPARE(call.headers.attribute(QNetworkRequest::CacheLoadControlAttribute).toInt(),
               int(QNetworkRequest::AlwaysNetwork));
      QVERIFY(call.body.isEmpty());
    }
  }

  void rejectUnsafeInputWithoutNetwork() {
    Network network;
    auto reject = [&](const QString &url, const QString &user, const QString &secret,
                      const QByteArray &command) {
      NextcloudNotesProvider provider(&network, 1000);
      QSignalSpy spy(&provider, &NextcloudNotesProvider::finished);
      provider.start(url, user, secret, command);
      QCOMPARE(spy.size(), 1);
      QCOMPARE(spy.first().first().toByteArray(), R"({"error":"invalid"})");
    };
    for (const auto *url : {"http://cloud.example.test", "https://user@cloud.example.test/",
                            "https://cloud.example.test/a/../b", "https://cloud.example.test/%2f",
                            "https://cloud.example.test/?a=b"})
      reject(url, login, password, list);
    reject(server, "user:other", password, get);
    reject(server, login, "secret\nvalue", get);
    for (const auto &request :
         {QByteArray("{}"), QByteArray(R"({"op":"delete","op":"list"})"),
          QByteArray(get).replace("76", "../1"), QByteArray(get).replace("76", "076"),
          QByteArray(get).replace("76", "0"), QByteArray(update).replace("first", "*"),
          QByteArray(update).replace("first", "x\\r\\nAuthorization: other"),
          QByteArray(removeNote).replace("first", "a,b"), QByteArray(create).replace("true", "1"),
          QByteArray(create).replace("Hello", "\\ufeff"),
          QByteArray(create).replace("Hello", QByteArray(2 * 1024 * 1024, 'x')),
          QByteArray(create).replace("New", QByteArray(121, 'x')),
          QByteArray(create).replace("true", "true,\"category\":\"bad\"")})
      reject(server, login, password, request);
    QVERIFY(network.requests.isEmpty());
  }

  void requireCapabilitiesForEveryOperation() {
    for (const auto &request : {list, get, create, update, removeNote}) {
      for (const auto *version : {"1.1", "2.0", "1.2beta", "1.20.1", ""}) {
        Network network;
        network.responses.first().body.replace("1.2", version);
        QCOMPARE(run(network, request), error("unsupported"));
        QCOMPARE(network.requests.size(), 1);
      }
    }
    for (const auto &response :
         {Response{capabilities, 302, {{"Location", "https://elsewhere.test"}}},
          Response{capabilities, 200, {}, QNetworkReply::SslHandshakeFailedError},
          Response{capabilities, 503}, Response{QByteArray(512 * 1024 + 1, ' ')}}) {
      Network network;
      network.responses[0] = response;
      QVERIFY(run(network, create).contains("error"));
      QCOMPARE(network.requests.size(), 1);
    }
    Network denied;
    denied.responses[0].body.replace("200", "997");
    QCOMPARE(run(denied, create), error("denied"));
  }

  void rejectIncompleteInventory() {
    const auto tooMany = "[" + QByteArray(R"({"id":1,"etag":"a"},)").repeated(10000) + "{}]";
    for (const auto &response :
         {Response{tooMany}, Response{"[{}]"}, Response{"["},
          Response{R"([{"id":1,"etag":"a"},{"id":1,"etag":"b"}])"},
          Response{R"([{"id":1,"etag":"a","error":true}])"}, Response{"[]", 206},
          Response{"[]", 200, {{"Content-Range", "bytes 0-1/4"}}},
          Response{"[]", 200, {{"Content-Length", "200"}}},
          Response{"[]", 200, {{"Content-Type", "text/html"}}},
          Response{"[]", 200, {{"X-Notes-Chunk-Cursor", "more"}}},
          Response{"[]", 200, {{"X-Notes-Chunk-Pending", "3"}}},
          Response{"[]", 200, {{"X-Notes-API-Versions", "0.2, 1.0"}}}}) {
      Network network;
      network.responses.append(response);
      QVERIFY2(run(network, list).contains("error"),
               qPrintable(QDebug::toString(response.headers) + response.body.left(120)));
    }
    Network network;
    network.responses.append({"[]"});
    QCOMPARE(run(network, list).value("notes"), QJsonValue(QJsonArray{}));
  }

  void readOnlyAndMissing() {
    Network network;
    network.responses.append(
        {QByteArray(original).replace("\"readonly\":false", "\"readonly\":true")});
    const auto note = run(network, get).value("note").toObject();
    QCOMPARE(note.size(), 6);
    QCOMPARE(note.value("id").toString(), "76");
    QCOMPARE(note.value("readonly").toBool(), true);
    QVERIFY(!note.contains("internalPath"));
    QVERIFY(!note.contains("category"));
    const QByteArray missing = R"({"errorType":"Exception"})";
    for (const auto &response :
         {Response{"<html>private error</html>", 404},
          Response{missing, 404, {{"X-Notes-API-Versions", ""}}},
          Response{missing, 404, {{"Content-Type", "text/html"}}},
          Response{missing, 404, {}, QNetworkReply::RemoteHostClosedError}}) {
      Network unavailable;
      unavailable.responses.append(response);
      const auto result = run(unavailable, get);
      QVERIFY(result.contains("error") && result != error("missing"));
    }
    Network absent;
    absent.responses.append({missing, 404, {}, QNetworkReply::ContentNotFoundError});
    QCOMPARE(run(absent, get), error("missing"));
  }

  void refuseUnsafeMutation() {
    for (const auto &command : {update, removeNote}) {
      const QList<QPair<Response, QString>> cases{
          {{QByteArray(original).replace("first", "other")}, "conflict"},
          {{QByteArray(original).replace("\"readonly\":false", "\"readonly\":true")}, "readonly"},
          {{QByteArray(original).replace("\"error\":false", "\"error\":true")}, "unavailable"},
          {{QByteArray(original).replace("readonly", "unknown")}, "invalid"},
          {{QByteArray(original).replace("76", "77")}, "invalid"},
          {{original, 200, {{"X-Notes-API-Versions", "1.1"}}}, "unsupported"},
          {{original, 401}, "denied"}};
      for (const auto &[response, code] : cases) {
        Network network;
        network.responses.append(response);
        QCOMPARE(run(network, command), error(code));
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(network.requests.last().op, Network::GetOperation);
      }
    }
  }

  void createAndUpdate() {
    for (const auto &command : {create, update}) {
      Network network;
      if (command == update)
        network.responses.append({original});
      network.responses.append({saved});
      const auto note = run(network, command).value("note").toObject();
      QCOMPARE(note.value("title").toString(), "New (2)");
      QCOMPARE(note.value("etag").toString(), "second");
      QCOMPARE(note.value("content").toString(), "Hello\nworld");
      const auto &write = network.requests.last();
      QCOMPARE(write.op, command == update ? Network::PutOperation : Network::PostOperation);
      QCOMPARE(write.headers.rawHeader("Content-Type"), "application/json");
      QCOMPARE(write.headers.header(QNetworkRequest::ContentLengthHeader).toLongLong(),
               write.body.size());
      QVERIFY(write.headers.attribute(QNetworkRequest::DoNotBufferUploadDataAttribute).toBool());
      QVERIFY(!write.replayable);
      QCOMPARE(write.headers.rawHeader("If-Match"), command == update ? "\"first\"" : "");
      auto expected = QJsonDocument::fromJson(create).object();
      expected.remove("op");
      QCOMPARE(QJsonDocument::fromJson(write.body).object(), expected);
    }
    Network changed;
    changed.responses.append({original});
    changed.responses.append({original, 412});
    QCOMPARE(run(changed, update), error("conflict"));
    QCOMPARE(changed.requests.size(), 3);
  }

  void deleteAfterVersionCheck() {
    Network network;
    network.responses.append({original});
    network.responses.append({"[]"});
    QCOMPARE(run(network, removeNote).value("deleted").toBool(), true);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests[1].op, Network::GetOperation);
    QCOMPARE(network.requests[2].op, Network::DeleteOperation);
    QCOMPARE(network.requests[1].headers.url(),
             QUrl(server + "index.php/apps/notes/api/v1/notes/76"));
    QCOMPARE(network.requests[2].headers.url(), network.requests[1].headers.url());
    QCOMPARE(network.requests[2].headers.rawHeader("If-Match"), "\"first\"");
  }

  void uncertainCreateNeverRepeated() {
    for (const auto &response :
         {Response{"invalid"}, Response{"private diagnostic", 502}, Response{"denied", 401},
          Response{"forbidden", 403}, Response{QByteArray(5 * 1024 * 1024 + 1, 'x')},
          Response{saved, 200, {}, QNetworkReply::RemoteHostClosedError},
          Response{saved, 307, {{"Location", server.toUtf8()}}},
          Response{QByteArray(saved).replace("Hello", "Changed")}}) {
      Network network;
      network.responses.append(response);
      QCOMPARE(run(network, create), error("uncertain"));
      QCOMPARE(network.requests.size(), 2);
    }
    Network stalled;
    stalled.responses.append({{}, 0});
    QCOMPARE(run(stalled, create, 100), error("uncertain"));
    QCOMPARE(stalled.requests.size(), 2);
  }

  void revokeBetweenReadAndWrite() {
    Network network;
    network.responses.append({original});
    NextcloudNotesProvider provider(&network, 1000);
    provider.setAuthorized([&network] { return network.requests.size() < 2; });
    QSignalSpy spy(&provider, &NextcloudNotesProvider::finished);
    provider.start(server, login, password, removeNote);
    QVERIFY(spy.wait());
    QCOMPARE(spy.first().first().toByteArray(), R"({"error":"denied"})");
    QVERIFY(!provider.mutationSubmitted());
    QCOMPARE(network.requests.size(), 2);
  }

  void cancelAndIgnoreLateReplies() {
    Network network;
    network.responses.append({{}, 0});
    NextcloudNotesProvider provider(&network, 1000);
    QSignalSpy spy(&provider, &NextcloudNotesProvider::finished);
    provider.start(server, login, password, create);
    QTRY_COMPARE(network.requests.size(), 2);
    provider.cancel();
    provider.cancel();
    provider.start(server, login, password, create);
    QCoreApplication::processEvents();
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.first().first().toByteArray(), R"({"error":"uncertain"})");
    QVERIFY(provider.mutationSubmitted());
    QCOMPARE(network.requests.size(), 2);
  }
};

QTEST_GUILESS_MAIN(NextcloudNotesProviderTest)
#include "nextcloud_notes_provider_test.moc"
