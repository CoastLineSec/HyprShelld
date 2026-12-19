#include "accountsd/dropbox_provider.h"
#include "accountsd/oauth_crypto.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QUrlQuery>

#include <cstring>

using HyprShelld::DropboxProvider;
namespace Accounts = HyprShelld::Accounts;

namespace {
const QString clientId = QStringLiteral("synthetic-dropbox-key");
const QString identity = QStringLiteral("dbid:SyntheticAccountId0123456789012345");
const QString scope = QStringLiteral("account_info.read files.metadata.read files.content.read files.content.write");
QByteArray json(const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }

struct Response final {
  int status = 200;
  QByteArray body;
  QNetworkReply::NetworkError error = QNetworkReply::NoError;
  QUrl redirect;
  bool stalled = false;
  QByteArray contentType = "application/json";
  QByteArray retryAfter;
};

class FakeReply final : public QNetworkReply {
public:
  FakeReply(const QNetworkRequest &request, QNetworkAccessManager::Operation operation,
            Response response, QObject *parent) : QNetworkReply(parent), body_(std::move(response.body)) {
    setRequest(request); setUrl(request.url()); setOperation(operation);
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
    setHeader(QNetworkRequest::ContentTypeHeader, response.contentType);
    if (!response.redirect.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
    if (!response.retryAfter.isEmpty()) setRawHeader("Retry-After", response.retryAfter);
    if (response.error != NoError) setError(response.error, QStringLiteral("PRIVATE"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled) QTimer::singleShot(0, this, [this] {
      if (isFinished()) return;
      ready_ = true; emit readyRead();
      if (!isFinished()) { setFinished(true); emit finished(); }
    });
  }
  void abort() override { if (!isFinished()) { setError(OperationCanceledError, {}); setFinished(true); emit finished(); } }
  qint64 bytesAvailable() const override { return (ready_ ? body_.size() - offset_ : 0) + QIODevice::bytesAvailable(); }
protected:
  qint64 readData(char *destination, qint64 maximum) override {
    if (!ready_) return 0;
    const auto count = qMin(maximum, body_.size() - offset_);
    if (count <= 0) return -1;
    std::memcpy(destination, body_.constData() + offset_, size_t(count)); offset_ += count;
    return count;
  }
private:
  QByteArray body_;
  qint64 offset_ = 0;
  bool ready_ = false;
};

class FakeNetwork final : public QNetworkAccessManager {
public:
  struct Request final { Operation operation; QNetworkRequest request; QByteArray body; };
  QList<Request> requests;
  QQueue<Response> responses;
protected:
  QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request, QIODevice *outgoing) override {
    requests.append({operation, request, outgoing ? outgoing->readAll() : QByteArray{}});
    Response response;
    if (responses.isEmpty()) { response.status = 0; response.error = QNetworkReply::UnknownNetworkError; }
    else response = responses.dequeue();
    return new FakeReply(request, operation, std::move(response), this);
  }
};

quint16 availableLoopbackPort() {
  QTcpServer reservation;
  if (!reservation.listen(QHostAddress::LocalHost, 0)) return 0;
  return reservation.serverPort();
}
DropboxProvider::Options options() { return {clientId, 1000, 5000, availableLoopbackPort()}; }
QJsonObject token() {
  return {{QStringLiteral("access_token"), QStringLiteral("synthetic-access")},
          {QStringLiteral("refresh_token"), QStringLiteral("synthetic-refresh")},
          {QStringLiteral("token_type"), QStringLiteral("bearer")},
          {QStringLiteral("expires_in"), 14400}, {QStringLiteral("scope"), scope},
          {QStringLiteral("account_id"), identity}};
}
QJsonObject account() {
  return {{QStringLiteral("account_id"), identity},
          {QStringLiteral("root_info"), QJsonObject{{QStringLiteral(".tag"), QStringLiteral("user")},
                  {QStringLiteral("home_namespace_id"), QStringLiteral("1234")},
                  {QStringLiteral("root_namespace_id"), QStringLiteral("5678")}}},
          {QStringLiteral("name"), QJsonObject{{QStringLiteral("display_name"), QStringLiteral("Synthetic Dropbox")}}}};
}
Accounts::ResolvedAccount savedAccount() {
  Accounts::ResolvedAccount value;
  value.providerId = QStringLiteral("dropbox"); value.server = QStringLiteral("https://api.dropboxapi.com");
  value.identity = identity; value.clientId = clientId;
  value.grantedScopes = scope.split(u' ');
  return value;
}
Accounts::Credential credential() {
  Accounts::Credential value;
  value.providerId = QStringLiteral("dropbox"); value.issuer = QStringLiteral("https://api.dropboxapi.com");
  value.clientId = clientId; value.identity = identity;
  value.refreshToken = "synthetic-old-refresh";
  return value;
}
void callback(QTcpSocket &socket, const QUrl &authorization) {
  const QUrlQuery query(authorization);
  const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
  socket.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
  QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
  socket.write("GET " + redirect.path().toLatin1() + "?state=" +
      QUrl::toPercentEncoding(query.queryItemValue(QStringLiteral("state"))) +
      "&code=synthetic-code HTTP/1.1\r\nHost: 127.0.0.1:" +
      QByteArray::number(redirect.port()) + "\r\n\r\n");
}
} // namespace

class DropboxProviderTest final : public QObject {
  Q_OBJECT
private slots:
  void completeNativeFilesAuthorizationNeverEnumerates() {
    FakeNetwork network;
    const auto providerOptions = options();
    DropboxProvider provider(&network, providerOptions);
    QSignalSpy browser(&provider, &DropboxProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &DropboxProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &DropboxProvider::failed);
    provider.beginService(identity); QCOMPARE(browser.size(), 1); QVERIFY(network.requests.isEmpty());
    const auto url = browser.front().front().toUrl();
    QCOMPARE(url.adjusted(QUrl::RemoveQuery), QUrl(QStringLiteral("https://www.dropbox.com/oauth2/authorize")));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded), scope);
    QCOMPARE(query.queryItemValue(QStringLiteral("token_access_type")), QStringLiteral("offline"));
    QCOMPARE(query.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
    QCOMPARE(redirect.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(redirect.port(), int(providerOptions.redirectPort));
    QCOMPARE(redirect.path(), QStringLiteral("/hyprshelld/dropbox"));
    network.responses.enqueue({200, json(token())}); network.responses.enqueue({200, json(account())});
    network.responses.enqueue({200, json({{QStringLiteral("cursor"), QStringLiteral("opaque-cursor")}})});
    QTcpSocket socket; callback(socket, url);
    QTRY_COMPARE(authorized.size(), 1); QCOMPARE(failed.size(), 0); QVERIFY(!provider.busy());
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(result.providerId, QStringLiteral("dropbox")); QCOMPARE(result.identity, identity);
    QCOMPARE(result.serviceKind, QStringLiteral("files")); QCOMPARE(result.adapter, QStringLiteral("dropbox-files-api"));
    QCOMPARE(result.details.resourceId, QStringLiteral("5678"));
    QCOMPARE(result.details.authorizedOperations, (QStringList{QStringLiteral("read"), QStringLiteral("write")}));
    QCOMPARE(result.credential.refreshToken, QByteArray("synthetic-refresh"));
    QCOMPARE(result.credential.clientId, clientId); QCOMPARE(result.credential.identity, identity);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests[0].request.url(), QUrl(QStringLiteral("https://api.dropbox.com/oauth2/token")));
    const QUrlQuery form(QString::fromUtf8(network.requests[0].body));
    QCOMPARE(form.queryItemValue(QStringLiteral("grant_type")), QStringLiteral("authorization_code"));
    QCOMPARE(HyprShelld::OAuthCrypto::pkceChallenge(form.queryItemValue(QStringLiteral("code_verifier")).toLatin1()),
             query.queryItemValue(QStringLiteral("code_challenge")).toLatin1());
    QCOMPARE(network.requests[1].request.url(), QUrl(QStringLiteral("https://api.dropboxapi.com/2/users/get_current_account")));
    QCOMPARE(network.requests[2].request.url(), QUrl(QStringLiteral("https://api.dropboxapi.com/2/files/list_folder/get_latest_cursor")));
    QCOMPARE(network.requests[2].body, QByteArray("{\"path\":\"\",\"recursive\":false}"));
    for (const auto &request : network.requests)
      QCOMPARE(request.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
  }

  void refreshAndIdentityBinding() {
    FakeNetwork network; DropboxProvider provider(&network, options());
    QSignalSpy authorized(&provider, &DropboxProvider::serviceAuthorized);
    auto refreshed = token(); refreshed.remove(QStringLiteral("refresh_token")); refreshed.remove(QStringLiteral("account_id"));
    refreshed.remove(QStringLiteral("scope")); refreshed[QStringLiteral("expires_in")] = QStringLiteral("13220");
    network.responses.enqueue({200, json(refreshed)}); network.responses.enqueue({200, json(account())});
    network.responses.enqueue({200, json({{QStringLiteral("cursor"), QStringLiteral("fresh-cursor")}})});
    provider.checkService(savedAccount(), credential()); QTRY_COMPARE(authorized.size(), 1);
    const auto checked = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QVERIFY(!checked.mailAccessToken.isEmpty() && checked.mailAccessToken != checked.credential.refreshToken);
    QVERIFY(checked.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QCOMPARE(qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front()).credential.refreshToken,
             QByteArray("synthetic-old-refresh"));
    QCOMPARE(QUrlQuery(QString::fromUtf8(network.requests.front().body)).queryItemValue(QStringLiteral("grant_type")),
             QStringLiteral("refresh_token"));
  }

  void rejectsMismatchedIdentityAndPartialScopes() {
    for (const auto &kind : {QStringLiteral("token-id"), QStringLiteral("account-id"),
                             QStringLiteral("scope"), QStringLiteral("namespace")}) {
      FakeNetwork network; DropboxProvider provider(&network, options());
      QSignalSpy failed(&provider, &DropboxProvider::failed); QSignalSpy authorized(&provider, &DropboxProvider::serviceAuthorized);
      auto issued = token(); auto current = account();
      if (kind == QStringLiteral("token-id")) issued[QStringLiteral("account_id")] = QStringLiteral("dbid:OtherAccount");
      if (kind == QStringLiteral("scope")) issued[QStringLiteral("scope")] = QStringLiteral("account_info.read files.metadata.read");
      if (kind == QStringLiteral("account-id")) current[QStringLiteral("account_id")] = QStringLiteral("dbid:OtherAccount");
      if (kind == QStringLiteral("namespace")) current[QStringLiteral("root_info")] = QJsonObject{{QStringLiteral("root_namespace_id"), QStringLiteral("../../unsafe")}};
      network.responses.enqueue({200, json(issued)}); network.responses.enqueue({200, json(current)});
      provider.checkService(savedAccount(), credential()); QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0);
      QCOMPARE(failed.front().front().toString(), kind == QStringLiteral("scope")
          ? QStringLiteral("insufficient-scope") : kind == QStringLiteral("namespace")
          ? QStringLiteral("invalid-response") : QStringLiteral("identity-mismatch"));
    }
  }

  void reconnectRejectsForeignCredentialEnvelopeBeforeNetwork() {
    FakeNetwork network; DropboxProvider provider(&network, options());
    QSignalSpy failed(&provider, &DropboxProvider::failed);
    auto foreign = credential(); foreign.clientId = QStringLiteral("other-public-app-key");
    provider.checkService(savedAccount(), foreign);
    QCOMPARE(failed.size(), 1); QCOMPARE(failed.back().front().toString(), QStringLiteral("invalid-credentials"));
    foreign = credential(); foreign.identity = QStringLiteral("dbid:OtherAccount");
    provider.checkService(savedAccount(), foreign);
    QCOMPARE(failed.size(), 2); QCOMPARE(failed.back().front().toString(), QStringLiteral("invalid-credentials"));
    QVERIFY(network.requests.isEmpty());
  }

  void rateLimitFailsClosedWithoutAutomaticRetry() {
    FakeNetwork network; DropboxProvider provider(&network, options());
    QSignalSpy failed(&provider, &DropboxProvider::failed);
    QSignalSpy authorized(&provider, &DropboxProvider::serviceAuthorized);
    Response limited; limited.status = 429; limited.body = "PRIVATE";
    limited.contentType = "text/html"; limited.retryAfter = "120";
    network.responses.enqueue(limited);
    provider.checkService(savedAccount(), credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("server-unavailable"));
    QCOMPARE(authorized.size(), 0); QVERIFY(!provider.busy());
    QTest::qWait(50);
    QCOMPARE(network.requests.size(), 1);
  }

  void registrationTransportAndCancellation() {
    FakeNetwork network; DropboxProvider unavailable(&network, {QString{}});
    QSignalSpy registrationFailure(&unavailable, &DropboxProvider::failed);
    unavailable.beginService(); QCOMPARE(registrationFailure.size(), 1); QVERIFY(network.requests.isEmpty());
    DropboxProvider provider(&network, options()); QSignalSpy failed(&provider, &DropboxProvider::failed);
    QSignalSpy authorized(&provider, &DropboxProvider::serviceAuthorized);
    network.responses.enqueue({302, {}, QNetworkReply::NoError, QUrl(QStringLiteral("https://evil.example.test"))});
    provider.checkService(savedAccount(), credential()); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("unsafe-endpoint"));
    network.responses.enqueue({200, json(token()), QNetworkReply::NoError, {}, true});
    provider.checkService(savedAccount(), credential()); provider.cancel(); QTest::qWait(20);
    QCOMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0); QVERIFY(!provider.busy());
  }
};

QTEST_GUILESS_MAIN(DropboxProviderTest)
#include "dropbox_provider_test.moc"
