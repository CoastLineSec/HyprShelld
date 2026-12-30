#include "accountsd/nextcloud_provider.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimer>

#include <cstring>
#include <utility>

using HyprShelld::NextcloudProvider;

namespace {

const QString server = QStringLiteral("https://cloud.example.test/cloud");
const QString loginName = QStringLiteral("sample@example.test");
const QString password = QStringLiteral("test-app-password");
const QString identity = QStringLiteral("stable-account-id");

struct Response final {
  Response(int status = 200, QByteArray body = {},
           QNetworkReply::NetworkError error = QNetworkReply::NoError,
           QUrl redirect = {}, bool stalled = false)
      : status(status), body(std::move(body)), error(error),
        redirect(std::move(redirect)), stalled(stalled) {}

  int status = 200;
  QByteArray body;
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
  QUrl redirect;
  bool stalled = false;
  QByteArray retryAfter;
};

class FakeReply final : public QNetworkReply {
public:
  FakeReply(const QNetworkRequest &request, QNetworkAccessManager::Operation operation,
            Response response, QObject *parent)
      : QNetworkReply(parent), body_(std::move(response.body)) {
    setRequest(request);
    setUrl(request.url());
    setOperation(operation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
    if (!response.retryAfter.isEmpty())
      setRawHeader("Retry-After", response.retryAfter);
    if (!response.redirect.isEmpty())
      setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
    if (response.error != NoError)
      setError(response.error, QStringLiteral("private synthetic response"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled) {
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
  }

  void abort() override {
    if (isFinished())
      return;
    aborted = true;
    setError(OperationCanceledError, QStringLiteral("cancelled"));
    setFinished(true);
    emit finished();
  }

  qint64 bytesAvailable() const override {
    return (available_ ? body_.size() - offset_ : 0) + QIODevice::bytesAvailable();
  }

  bool aborted = false;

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

  // Warm the actual Qt connection pool with a loopback-only request.
  // Provider requests always use the synthetic replies below.
  QNetworkReply *warmConnection(quint16 port) {
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/").arg(port));
    return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(url), nullptr);
  }

  QQueue<Response> responses;
  QList<Request> requests;
  QPointer<FakeReply> lastReply;
  bool overlapping = false;
  QElapsedTimer clock;
  QList<qint64> requestTimes;

protected:
  QNetworkReply *createRequest(Operation operation,
                               const QNetworkRequest &request,
                               QIODevice *outgoingData) override {
    if (lastReply && !lastReply->isFinished())
      overlapping = true;
    if (!clock.isValid())
      clock.start();
    requestTimes << clock.elapsed();
    requests.push_back({operation, request,
                        outgoingData ? outgoingData->readAll() : QByteArray{}});
    Response response;
    if (responses.isEmpty()) {
      response.status = 0;
      response.error = QNetworkReply::UnknownNetworkError;
    } else {
      response = responses.dequeue();
    }
    lastReply = new FakeReply(request, operation, std::move(response), this);
    return lastReply;
  }
};

QByteArray json(const QJsonObject &object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray beginBody(const QString &login = server + QStringLiteral("/login/v2/flow/test"),
                     const QString &poll = server + QStringLiteral("/login/v2/poll"),
                     const QString &token = QStringLiteral("poll-token+&?")) {
  return json({{QStringLiteral("login"), login},
               {QStringLiteral("poll"),
                QJsonObject{{QStringLiteral("endpoint"), poll},
                            {QStringLiteral("token"), token}}}});
}

QByteArray pollBody(const QString &instance = server,
                    const QString &user = loginName,
                    const QString &secret = password) {
  return json({{QStringLiteral("server"), instance},
               {QStringLiteral("loginName"), user},
               {QStringLiteral("appPassword"), secret}});
}

QByteArray identityBody(const QString &id = identity, int code = 100,
                        const QString &name = QStringLiteral("Sample Person")) {
  return json({{QStringLiteral("ocs"),
                QJsonObject{{QStringLiteral("meta"),
                             QJsonObject{{QStringLiteral("status"), QStringLiteral("ok")},
                                         {QStringLiteral("statuscode"), code}}},
                            {QStringLiteral("data"),
                             QJsonObject{{QStringLiteral("id"), id},
                                         {QStringLiteral("display-name"), name},
                                         {QStringLiteral("quota"), QJsonObject{{QStringLiteral("free"), 123}}},
                                         {QStringLiteral("email"), QStringLiteral("ignored@example.test")}}}}}});
}

NextcloudProvider::Options fastOptions() { return {1000, 5000, 1}; }

} // namespace

class AccountsProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void canonicalServer_data() {
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("root") << QStringLiteral("https://cloud.example.test/")
                          << QStringLiteral("https://cloud.example.test");
    QTest::newRow("case-default-port") << QStringLiteral("HTTPS://CLOUD.EXAMPLE.TEST:443/cloud/") << server;
    QTest::newRow("subpath-port") << QStringLiteral("https://cloud.example.test:8443/group/cloud/")
                                  << QStringLiteral("https://cloud.example.test:8443/group/cloud");
    QTest::newRow("unicode-subpath") << QStringLiteral("https://cloud.example.test/équipe/")
                                     << QStringLiteral("https://cloud.example.test/%C3%A9quipe");
    QTest::newRow("trim") << QStringLiteral("  https://cloud.example.test/cloud  ") << server;
    const QStringList invalid{
        QStringLiteral("http://cloud.example.test"),
        QStringLiteral("cloud.example.test"), QStringLiteral("//cloud.example.test"),
        QStringLiteral("https://user:secret@cloud.example.test"),
        QStringLiteral("https://cloud.example.test/?secret=value"),
        QStringLiteral("https://cloud.example.test/#fragment"),
        QStringLiteral("https://cloud.example.test/cloud/../other"),
        QStringLiteral("https://cloud.example.test/cloud/%2e%2e/other"),
        QStringLiteral("https://cloud.example.test/cloud%2fother"),
        QStringLiteral("https://cloud.example.test/cloud%5cother"),
        QStringLiteral("https://cloud.example.test/cloud%252fother"),
        QStringLiteral("https://cloud.example.test/cloud//other"),
        QStringLiteral("https://cloud.example.test/%0aother"),
        QStringLiteral("https://cloud.example.test:0"),
        QStringLiteral("https://cloud.example.test/") + QString(2048, QLatin1Char('a')),
        QStringLiteral("https://cloud.example.test/") + QString(400, QChar(0x00e9)),
        QString(5000, QLatin1Char('a'))};
    for (qsizetype index = 0; index < invalid.size(); ++index)
      QTest::newRow(qPrintable(QStringLiteral("invalid-%1").arg(index))) << invalid[index] << QString{};
  }

  void canonicalServer() {
    QFETCH(QString, input);
    QFETCH(QString, expected);
    QCOMPARE(NextcloudProvider::canonicalServer(input), expected);
  }

  void completeFlowUsesOnlyAccountIdentity() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    network.responses.enqueue({404, {}, QNetworkReply::ContentNotFoundError});
    network.responses.enqueue({200, pollBody()});
    network.responses.enqueue({200, identityBody()});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy browser(&provider, &NextcloudProvider::authorizationRequired);
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server + QLatin1Char('/'));
    QVERIFY(provider.busy());
    QTRY_COMPARE(authenticated.size(), 1);
    QCOMPARE(browser.size(), 1);
    QCOMPARE(checked.size(), 0);
    QCOMPARE(failed.size(), 0);
    QVERIFY(!provider.busy());
    QCOMPARE(authenticated[0], QVariantList({server, loginName, password, identity, QStringLiteral("Sample Person")}));
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(network.requests[0].operation, QNetworkAccessManager::PostOperation);
    QCOMPARE(network.requests[0].request.url(), QUrl(server + QStringLiteral("/index.php/login/v2")));
    QVERIFY(network.requests[0].body.isEmpty());
    QCOMPARE(network.requests[1].body, QByteArray("token=poll-token%2B%26%3F"));
    QCOMPARE(network.requests[2].body, network.requests[1].body);
    QCOMPARE(network.requests[3].operation, QNetworkAccessManager::GetOperation);
    QCOMPARE(network.requests[3].request.url(), QUrl(server + QStringLiteral("/ocs/v1.php/cloud/user?format=json")));
    QCOMPARE(network.requests[3].request.rawHeader("Authorization"),
             QByteArray("Basic ") + (loginName.toUtf8() + ':' + password.toUtf8()).toBase64());
    QCOMPARE(network.requests[3].request.rawHeader("OCS-APIRequest"), QByteArray("true"));
    for (qsizetype index = 0; index < network.requests.size(); ++index) {
      const auto &request = network.requests[index].request;
      QCOMPARE(request.attribute(QNetworkRequest::Http2AllowedAttribute), QVariant(false));
      QCOMPARE(request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.attribute(QNetworkRequest::CacheLoadControlAttribute).toInt(), int(QNetworkRequest::AlwaysNetwork));
      QVERIFY(!request.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool());
      QCOMPARE(request.rawHeader("Accept-Encoding"), QByteArray("identity"));
      if (index < 3)
        QVERIFY(!request.hasRawHeader("Authorization"));
    }
  }

  void checkDoesNotOpenBrowserOrReturnCredentials() {
    FakeNetwork network;
    network.responses.enqueue({200, identityBody(identity, 200, {})});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy browser(&provider, &NextcloudProvider::authorizationRequired);
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    provider.check(server, loginName, password);
    QTRY_COMPARE(checked.size(), 1);
    QCOMPARE(checked[0], QVariantList({identity, identity}));
    QCOMPARE(authenticated.size(), 0);
    QCOMPARE(browser.size(), 0);
    QCOMPARE(network.requests.size(), 1);
    QCOMPARE(network.requests.first().request.attribute(QNetworkRequest::Http2AllowedAttribute), QVariant(false));
  }

  void freshAttemptDropsIdleConnections_data() {
    QTest::addColumn<bool>("checking");
    QTest::newRow("sign-in") << false;
    QTest::newRow("check") << true;
  }

  void freshAttemptDropsIdleConnections() {
    QFETCH(bool, checking);
    QTcpServer local;
    local.setProxy(QNetworkProxy::NoProxy);
    QVERIFY(local.listen(QHostAddress::LocalHost));
    FakeNetwork network;
    network.setProxy(QNetworkProxy::NoProxy);
    NextcloudProvider provider(&network, fastOptions());
    network.responses.enqueue({200, {}, QNetworkReply::NoError, {}, true});
    provider.begin(server);
    auto *reply = network.warmConnection(local.serverPort());
    QTRY_VERIFY(local.hasPendingConnections());
    auto *peer = local.nextPendingConnection();
    QTRY_VERIFY(peer->canReadLine());
    peer->readAll();
    peer->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: keep-alive\r\n\r\n");
    QTRY_VERIFY(reply->isFinished());
    QVERIFY(reply->error() == QNetworkReply::NoError);
    provider.cancel();
    QCOMPARE(peer->state(), QAbstractSocket::ConnectedState);
    network.responses.enqueue({200, {}, QNetworkReply::NoError, {}, true});
    if (checking)
      provider.check(server, loginName, password);
    else
      provider.begin(server);
    QTRY_COMPARE_WITH_TIMEOUT(peer->state(), QAbstractSocket::UnconnectedState, 1000);
  }

  void missingNameDoesNotCopyAnOversizedIdentityIntoDisplayName() {
    FakeNetwork network;
    const QString longIdentity(1024, QLatin1Char('a'));
    network.responses.enqueue({200, identityBody(longIdentity, 100, {})});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.check(server, loginName, password);
    QTRY_COMPARE(checked.size(), 1);
    QCOMPARE(checked[0], QVariantList({longIdentity, QString{}}));
    QCOMPARE(failed.size(), 0);
  }

  void unsafeReturnedEndpoints_data() {
    QTest::addColumn<QString>("endpoint");
    const QStringList urls{
        QStringLiteral("http://cloud.example.test/cloud/login/v2/poll"),
        QStringLiteral("https://other.example.test/cloud/login/v2/poll"),
        QStringLiteral("https://cloud.example.test:8443/cloud/login/v2/poll"),
        QStringLiteral("https://cloud.example.test/cloud-evil/login/v2/poll"),
        QStringLiteral("https://cloud.example.test/other/login/v2/poll"),
        QStringLiteral("https://cloud.example.test/cloud/../other"),
        QStringLiteral("https://cloud.example.test/cloud/%2fother"),
        QStringLiteral("https://cloud.example.test/cloud/%252fother"),
        QStringLiteral("https://user@cloud.example.test/cloud/login/v2/poll"),
        QStringLiteral("https://cloud.example.test/cloud/login/v2/poll#fragment"),
        QStringLiteral("/cloud/login/v2/poll")};
    for (qsizetype index = 0; index < urls.size(); ++index)
      QTest::newRow(qPrintable(QString::number(index))) << urls[index];
  }

  void unsafeReturnedEndpoints() {
    QFETCH(QString, endpoint);
    for (const bool maliciousLogin : {false, true}) {
      FakeNetwork network;
      network.responses.enqueue({200, maliciousLogin ? beginBody(endpoint)
                                                      : beginBody(server + QStringLiteral("/login/v2/flow/test"), endpoint)});
      NextcloudProvider provider(&network, fastOptions());
      QSignalSpy browser(&provider, &NextcloudProvider::authorizationRequired);
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      provider.begin(server);
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(failed[0][0].toString(), QStringLiteral("unsafe-endpoint"));
      QCOMPARE(browser.size(), 0);
      QCOMPARE(network.requests.size(), 1);
    }
  }

  void differentReturnedServerNeverReceivesCredential() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    network.responses.enqueue({200, pollBody(QStringLiteral("https://cloud.example.test/other"))});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed[0][0].toString(), QStringLiteral("unsafe-endpoint"));
    QCOMPARE(authenticated.size(), 0);
    QCOMPARE(network.requests.size(), 2);
    QVERIFY(!network.requests[1].request.hasRawHeader("Authorization"));
  }

  void malformedFlowResponses_data() {
    QTest::addColumn<QByteArray>("begin");
    QTest::addColumn<QByteArray>("poll");
    QTest::addColumn<int>("requests");
    QTest::newRow("empty-token") << beginBody(server + QStringLiteral("/login/v2/flow/test"),
                                              server + QStringLiteral("/login/v2/poll"), {})
                                 << QByteArray{} << 1;
    QTest::newRow("control-token") << beginBody(server + QStringLiteral("/login/v2/flow/test"),
                                                server + QStringLiteral("/login/v2/poll"), QStringLiteral("private\ntoken"))
                                   << QByteArray{} << 1;
    QTest::newRow("missing-password") << beginBody() << pollBody(server, loginName, {}) << 2;
    QTest::newRow("invalid-basic-user") << beginBody() << pollBody(server, QStringLiteral("invalid:user")) << 2;
    QTest::newRow("control-password") << beginBody() << pollBody(server, loginName, QStringLiteral("private\nsecret")) << 2;
  }

  void malformedFlowResponses() {
    QFETCH(QByteArray, begin);
    QFETCH(QByteArray, poll);
    QFETCH(int, requests);
    FakeNetwork network;
    network.responses.enqueue({200, begin});
    network.responses.enqueue({200, poll});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed[0][0].toString(), QStringLiteral("invalid-response"));
    QCOMPARE(authenticated.size(), 0);
    QCOMPARE(network.requests.size(), requests);
  }

  void retriesOnlyTheInterruptedSignInStep_data() {
    QTest::addColumn<bool>("afterPoll");
    QTest::newRow("poll") << false;
    QTest::newRow("identity") << true;
  }

  void retriesOnlyTheInterruptedSignInStep() {
    QFETCH(bool, afterPoll);
    for (const auto &failure : QList<Response>{
             {503, {}, QNetworkReply::ServiceUnavailableError}, {429}, {500},
             {0, {}, QNetworkReply::HostNotFoundError},
             {0, {}, QNetworkReply::NetworkSessionFailedError},
             {0, {}, QNetworkReply::TemporaryNetworkFailureError},
             {0, {}, QNetworkReply::ConnectionRefusedError},
             {200, {}, QNetworkReply::RemoteHostClosedError},
             {0, {}, QNetworkReply::TimeoutError},
             {0, {}, QNetworkReply::OperationCanceledError},
             {0, {}, QNetworkReply::NoError, {}, true}}) {
      FakeNetwork network;
      network.responses.enqueue({200, beginBody()});
      if (afterPoll)
        network.responses.enqueue({200, pollBody()});
      network.responses.enqueue(failure);
      if (!afterPoll)
        network.responses.enqueue({200, pollBody()});
      network.responses.enqueue({200, identityBody()});
      NextcloudProvider provider(&network, {200, 3000, 1});
      QSignalSpy success(&provider, &NextcloudProvider::authenticated);
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      QSignalSpy browser(&provider, &NextcloudProvider::authorizationRequired);
      provider.begin(server);
      QTRY_VERIFY(!provider.busy());
      QCOMPARE(failed.size(), 0);
      QCOMPARE(browser.size(), 1);
      QCOMPARE(success.size(), 1);
      QCOMPARE(network.requests.size(), 4);
      QVERIFY(!network.overlapping);
      for (const auto &request : std::as_const(network.requests))
        QCOMPARE(request.request.attribute(QNetworkRequest::Http2AllowedAttribute), QVariant(false));
      const int first = afterPoll ? 2 : 1;
      const auto &a = network.requests[first];
      const auto &b = network.requests[first + 1];
      QVERIFY(a.operation == b.operation && a.request.url() == b.request.url());
      QCOMPARE(b.operation, afterPoll ? QNetworkAccessManager::GetOperation
                                      : QNetworkAccessManager::PostOperation);
      QVERIFY(a.body == b.body);
      QVERIFY(a.request.rawHeader("Authorization") == b.request.rawHeader("Authorization"));
      QCOMPARE(b.request.hasRawHeader("Authorization"), afterPoll);
      QCOMPARE(b.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
               int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(b.request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(),
               int(QNetworkRequest::Manual));
      QCOMPARE(b.request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(),
               int(QNetworkRequest::Manual));
    }
  }

  void signInRetryBackoffResetsAfterNormalPoll() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    for (int i = 0; i < 4; ++i)
      network.responses.enqueue({503});
    network.responses.enqueue({404, {}, QNetworkReply::ContentNotFoundError});
    network.responses.enqueue({429});
    network.responses.enqueue({200, pollBody()});
    network.responses.enqueue({200, identityBody()});
    NextcloudProvider provider(&network, {1000, 5000, 20});
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    provider.begin(server);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(authenticated.size(), 1);
    QCOMPARE(network.requestTimes.size(), 9);
    for (int i = 1; i <= 4; ++i)
      QVERIFY(network.requestTimes[i + 1] - network.requestTimes[i] >= (20 << (i - 1)) - 1);
    // An unreset retry interval here would be 320 ms or longer.
    for (int i : {5, 6}) {
      const auto delay = network.requestTimes[i + 1] - network.requestTimes[i];
      QVERIFY(delay >= 19 && delay < 300);
    }
  }

  void signInWaitsForRetryAfter() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    Response busy(503);
    busy.retryAfter = "1";
    network.responses.enqueue(busy);
    network.responses.enqueue({200, pollBody()});
    network.responses.enqueue({200, identityBody()});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy success(&provider, &NextcloudProvider::authenticated);
    provider.begin(server);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(success.size(), 1);
    QCOMPARE(network.requestTimes.size(), 4);
    QVERIFY(network.requestTimes[2] - network.requestTimes[1] >= 999);
  }

  void signInRespectsServerWaitAndOverallDeadline() {
    for (bool date : {false, true}) {
      FakeNetwork network;
      network.responses.enqueue({200, beginBody()});
      network.responses.enqueue({200, pollBody()});
      Response busy(429);
      busy.retryAfter = date ? QLocale::c().toString(QDateTime::currentDateTimeUtc().addSecs(300),
          QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'")).toLatin1() : QByteArray("99999999999999999999");
      network.responses.enqueue(busy);
      network.responses.enqueue({200, identityBody()});
      NextcloudProvider provider(&network, {1000, 250, 1});
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      provider.begin(server);
      QTRY_VERIFY(!provider.busy());
      QCOMPARE(network.requests.size(), 3);
      QCOMPARE(failed.size(), 1);
      QCOMPARE(failed.first().first().toString(), QStringLiteral("timed-out"));
    }
  }

  void repeatedFailuresRespectOriginalSignInDeadline() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    for (int i = 0; i < 3; ++i)
      network.responses.enqueue({503});
    // A fresh deadline on each retry would reach this non-retryable reply.
    network.responses.enqueue({400});
    QCOMPARE(NextcloudProvider::Options{}.signInTimeoutMs, 20 * 60 * 1000);
    NextcloudProvider provider(&network, {1000, 600, 100});
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(failed.size(), 1);
    QCOMPARE(failed.first().first().toString(), QStringLiteral("timed-out"));
    QVERIFY(network.requests.size() >= 3 && network.requests.size() <= 4);
  }

  void cancelDuringRetryReleasesTheOperation() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    network.responses.enqueue({200, pollBody()});
    network.responses.enqueue({503});
    NextcloudProvider provider(&network, {1000, 5000, 200});
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server);
    QTRY_VERIFY(network.requests.size() == 3 && (!network.lastReply || network.lastReply->isFinished()));
    QVERIFY(provider.busy());
    provider.cancel();
    QVERIFY(!provider.busy());
    network.responses.enqueue({200, identityBody()});
    provider.check(server, loginName, password);
    QTRY_COMPARE(checked.size(), 1);
    QTest::qWait(250);
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(authenticated.size(), 0);
  }

  void nonRetryableSignInResponsesStopImmediately() {
    for (const auto &failure : QList<Response>{
             {401}, {403}, {400}, {302}, {200, "invalid"},
             {503, QByteArray(128 * 1024 + 1, 'a')},
             {0, {}, QNetworkReply::SslHandshakeFailedError}}) {
      FakeNetwork network;
      network.responses.enqueue({200, beginBody()});
      network.responses.enqueue(failure);
      network.responses.enqueue({200, pollBody()});
      network.responses.enqueue({200, identityBody()});
      NextcloudProvider provider(&network, fastOptions());
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      provider.begin(server);
      QTRY_VERIFY(!provider.busy());
      QCOMPARE(network.requests.size(), 2);
      QCOMPARE(failed.size(), 1);
    }
    FakeNetwork network;
    network.responses.enqueue({503});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(server);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(network.requests.size(), 1);
    QCOMPARE(failed.size(), 1);
    QCOMPARE(failed.first().first().toString(), QStringLiteral("server-unavailable"));
  }

  void failedCheck_data() {
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<int>("networkError");
    QTest::addColumn<QString>("expected");
    QTest::newRow("http-auth") << 401 << QByteArray("secret body") << int(QNetworkReply::AuthenticationRequiredError) << QStringLiteral("credentials-rejected");
    QTest::newRow("ocs-auth") << 200 << identityBody(identity, 997) << 0 << QStringLiteral("credentials-rejected");
    QTest::newRow("server") << 503 << QByteArray("secret body") << int(QNetworkReply::ServiceUnavailableError) << QStringLiteral("server-unavailable");
    QTest::newRow("rate-limit") << 429 << QByteArray("secret body") << 0 << QStringLiteral("server-unavailable");
    QTest::newRow("network") << 0 << QByteArray{} << int(QNetworkReply::HostNotFoundError) << QStringLiteral("network");
    QTest::newRow("tls") << 0 << QByteArray{} << int(QNetworkReply::SslHandshakeFailedError) << QStringLiteral("tls");
    QTest::newRow("timeout") << 0 << QByteArray{} << int(QNetworkReply::TimeoutError) << QStringLiteral("timed-out");
    QTest::newRow("html") << 200 << QByteArray("<html>not JSON</html>") << 0 << QStringLiteral("invalid-response");
    QTest::newRow("missing-id") << 200 << identityBody({}) << 0 << QStringLiteral("invalid-response");
    QTest::newRow("long-id") << 200 << identityBody(QString(1025, QLatin1Char('a'))) << 0 << QStringLiteral("invalid-response");
    QTest::newRow("long-name") << 200 << identityBody(identity, 100, QString(257, QLatin1Char('a'))) << 0 << QStringLiteral("invalid-response");
    QTest::newRow("control-id") << 200 << identityBody(QStringLiteral("id\nprivate")) << 0 << QStringLiteral("invalid-response");
    QTest::newRow("control-name") << 200 << identityBody(identity, 100, QStringLiteral("name\nprivate")) << 0 << QStringLiteral("invalid-response");
    QTest::newRow("huge-body") << 200 << QByteArray(128 * 1024 + 1, 'a') << 0 << QStringLiteral("invalid-response");
    QTest::newRow("wrong-code-type") << 200 << QByteArray(R"({"ocs":{"meta":{"status":"ok","statuscode":"100"},"data":{"id":"id"}}})") << 0 << QStringLiteral("invalid-response");
    QTest::newRow("wrong-id-type") << 200 << QByteArray(R"({"ocs":{"meta":{"status":"ok","statuscode":100},"data":{"id":42}}})") << 0 << QStringLiteral("invalid-response");
  }

  void failedCheck() {
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(int, networkError);
    QFETCH(QString, expected);
    FakeNetwork network;
    network.responses.enqueue({status, body, QNetworkReply::NetworkError(networkError)});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.check(server, loginName, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed[0][0].toString(), expected);
    QCOMPARE(checked.size(), 0);
    QVERIFY(!provider.busy());
  }

  void redirectsAreNotFollowed() {
    FakeNetwork network;
    network.responses.enqueue({302, {}, QNetworkReply::NoError,
                               QUrl(QStringLiteral("https://other.example.test/steal"))});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.check(server, loginName, password);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed[0][0].toString(), QStringLiteral("unsafe-endpoint"));
    QCOMPARE(network.requests.size(), 1);
  }

  void invalidInputsMakeNoRequest() {
    FakeNetwork network;
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.begin(QStringLiteral("http://cloud.example.test"));
    QCOMPARE(failed.size(), 1);
    provider.check(server, QStringLiteral("user:password"), password);
    provider.check(server, loginName, QStringLiteral("password\nprivate"));
    QCOMPARE(failed.size(), 3);
    QVERIFY(network.requests.isEmpty());
    QVERIFY(!provider.busy());
  }

  void cancellationStopsInFlightAndPolling() {
    FakeNetwork network;
    network.responses.enqueue({200, beginBody()});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy authenticated(&provider, &NextcloudProvider::authenticated);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    connect(&provider, &NextcloudProvider::authorizationRequired,
            &provider, &NextcloudProvider::cancel);
    provider.begin(server);
    QTRY_VERIFY(!provider.busy());
    QCOMPARE(network.requests.size(), 1);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(authenticated.size(), 0);

    network.responses.enqueue({200, identityBody(), QNetworkReply::NoError, {}, true});
    provider.check(server, loginName, password);
    const auto reply = network.lastReply;
    provider.cancel();
    QVERIFY(reply->aborted);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(authenticated.size(), 0);
  }

  void replacementIgnoresOldReply() {
    FakeNetwork network;
    network.responses.enqueue({200, identityBody(QStringLiteral("old")), QNetworkReply::NoError, {}, true});
    network.responses.enqueue({200, identityBody(QStringLiteral("new"))});
    NextcloudProvider provider(&network, fastOptions());
    QSignalSpy checked(&provider, &NextcloudProvider::checked);
    QSignalSpy failed(&provider, &NextcloudProvider::failed);
    provider.check(server, loginName, password);
    const auto old = network.lastReply;
    provider.check(server, loginName, password);
    QVERIFY(old->aborted);
    QTRY_COMPARE(checked.size(), 1);
    QCOMPARE(checked[0][0].toString(), QStringLiteral("new"));
    QCOMPARE(failed.size(), 0);
  }

  void requestAndSignInDeadlines() {
    {
      FakeNetwork network;
      network.responses.enqueue({200, {}, QNetworkReply::NoError, {}, true});
      NextcloudProvider provider(&network, {1, 5000, 1});
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      provider.check(server, loginName, password);
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(failed[0][0].toString(), QStringLiteral("timed-out"));
      QVERIFY(!provider.busy());
    }
    {
      FakeNetwork network;
      network.responses.enqueue({200, beginBody()});
      network.responses.enqueue({404, {}, QNetworkReply::ContentNotFoundError});
      NextcloudProvider provider(&network, {1000, 50, 500});
      QSignalSpy failed(&provider, &NextcloudProvider::failed);
      provider.begin(server);
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(failed[0][0].toString(), QStringLiteral("timed-out"));
      QCOMPARE(network.requests.size(), 2);
      QVERIFY(!provider.busy());
    }
  }
};

QTEST_GUILESS_MAIN(AccountsProviderTest)
#include "accounts_provider_test.moc"
