#include "accountsd/google_provider.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQueue>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTest>
#include <QUrlQuery>

#include <openssl/core_names.h>
#include <openssl/evp.h>

#include <cstring>
#include <memory>

using HyprShelld::GoogleProvider;
namespace Accounts = HyprShelld::Accounts;
namespace Crypto = HyprShelld::GoogleCrypto;

Q_DECLARE_METATYPE(Accounts::Credential)

namespace {
const QString clientId = QStringLiteral("synthetic-client.apps.googleusercontent.com");
const QString subject = QStringLiteral("synthetic-subject");
const QString email = QStringLiteral("synthetic@example.test");
QByteArray json(const QJsonObject &value) { return QJsonDocument(value).toJson(QJsonDocument::Compact); }
QByteArray b64(const QByteArray &value) { return value.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

class SigningKey final {
public:
  SigningKey() : key_(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", 2048), EVP_PKEY_free) {}
  bool valid() const { return bool(key_); }
  QJsonObject jwk(const QString &kid) const {
    const auto parameter = [this](const char *name) {
      BIGNUM *number = nullptr;
      if (EVP_PKEY_get_bn_param(key_.get(), name, &number) != 1)
        return QString{};
      QByteArray bytes(BN_num_bytes(number), Qt::Uninitialized);
      BN_bn2bin(number, reinterpret_cast<unsigned char *>(bytes.data()));
      BN_free(number);
      return QString::fromLatin1(b64(bytes));
    };
    return {{QStringLiteral("kty"), QStringLiteral("RSA")}, {QStringLiteral("alg"), QStringLiteral("RS256")},
            {QStringLiteral("use"), QStringLiteral("sig")}, {QStringLiteral("kid"), kid},
            {QStringLiteral("n"), parameter(OSSL_PKEY_PARAM_RSA_N)},
            {QStringLiteral("e"), parameter(OSSL_PKEY_PARAM_RSA_E)}};
  }
  QByteArray jwks(const QString &kid = QStringLiteral("key-one")) const {
    return json({{QStringLiteral("keys"), QJsonArray{jwk(kid)}}});
  }
  QByteArray sign(QJsonObject claims, const QString &kid = QStringLiteral("key-one")) const {
    const auto input = b64(json({{QStringLiteral("alg"), QStringLiteral("RS256")},
                                 {QStringLiteral("kid"), kid}})) + '.' + b64(json(claims));
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!context || EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key_.get()) != 1)
      return {};
    size_t count = 0;
    if (EVP_DigestSign(context.get(), nullptr, &count,
                       reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size())) != 1)
      return {};
    QByteArray signature(qsizetype(count), Qt::Uninitialized);
    if (EVP_DigestSign(context.get(), reinterpret_cast<unsigned char *>(signature.data()), &count,
                       reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size())) != 1)
      return {};
    signature.resize(qsizetype(count));
    return input + '.' + b64(signature);
  }
private:
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key_;
};

struct Response final {
  int status = 200;
  QByteArray body;
  QByteArray nonce;
  QByteArray cacheControl;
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
    if (!response.nonce.isEmpty()) setRawHeader("DPoP-Nonce", response.nonce);
    if (!response.cacheControl.isEmpty()) setRawHeader("Cache-Control", response.cacheControl);
    if (!response.retryAfter.isEmpty()) setRawHeader("Retry-After", response.retryAfter);
    if (!response.redirect.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
    if (response.error != NoError) setError(response.error, QStringLiteral("synthetic private response"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled)
      QTimer::singleShot(0, this, [this] {
        if (isFinished()) return;
        ready_ = true;
        emit readyRead();
        if (!isFinished()) { setFinished(true); emit finished(); }
      });
  }
  void abort() override {
    if (!isFinished()) { setError(OperationCanceledError, {}); setFinished(true); emit finished(); }
  }
  qint64 bytesAvailable() const override {
    return (ready_ ? body_.size() - offset_ : 0) + QIODevice::bytesAvailable();
  }
protected:
  qint64 readData(char *destination, qint64 maximum) override {
    if (!ready_) return 0;
    const auto count = qMin(maximum, body_.size() - offset_);
    if (count <= 0) return -1;
    std::memcpy(destination, body_.constData() + offset_, size_t(count));
    offset_ += count;
    return count;
  }
private:
  QByteArray body_;
  qint64 offset_ = 0;
  bool ready_ = false;
};

class FakeNetwork final : public QNetworkAccessManager {
public:
  struct Request { Operation operation; QNetworkRequest request; QByteArray body; };
  QList<Request> requests;
  QQueue<Response> responses;
protected:
  QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
                               QIODevice *outgoing) override {
    requests.append({operation, request, outgoing ? outgoing->readAll() : QByteArray{}});
    Response response;
    if (responses.isEmpty()) { response.status = 0; response.error = QNetworkReply::UnknownNetworkError; }
    else response = responses.dequeue();
    return new FakeReply(request, operation, std::move(response), this);
  }
};

GoogleProvider::Options options() { return {clientId, {}, 1000, 5000}; }
QJsonObject claims(const QString &nonce = {}) {
  const auto now = QDateTime::currentSecsSinceEpoch();
  QJsonObject value{{QStringLiteral("iss"), QStringLiteral("https://accounts.google.com")},
                    {QStringLiteral("sub"), subject}, {QStringLiteral("aud"), clientId},
                    {QStringLiteral("iat"), now}, {QStringLiteral("exp"), now + 3600},
                    {QStringLiteral("email"), email}, {QStringLiteral("email_verified"), true}};
  if (!nonce.isEmpty()) value.insert(QStringLiteral("nonce"), nonce);
  return value;
}
QJsonObject tokenBody(const QByteArray &id = {}, bool initial = false) {
  QJsonObject object{{QStringLiteral("access_token"), QStringLiteral("synthetic-access")},
                      {QStringLiteral("token_type"), QStringLiteral("Bearer")},
                      {QStringLiteral("expires_in"), 3600},
                      {QStringLiteral("scope"), QStringLiteral("openid email")}};
  if (!id.isEmpty()) object.insert(QStringLiteral("id_token"), QString::fromLatin1(id));
  if (initial) object.insert(QStringLiteral("refresh_token"), QStringLiteral("synthetic-refresh"));
  return object;
}
QByteArray userInfo(const QString &id = subject) {
  return json({{QStringLiteral("sub"), id}, {QStringLiteral("email"), email},
                {QStringLiteral("email_verified"), true}});
}
Accounts::ResolvedAccount account() {
  Accounts::ResolvedAccount value;
  value.providerId = QStringLiteral("google");
  value.server = QStringLiteral("https://accounts.google.com");
  value.identity = subject;
  value.displayName = email;
  value.clientId = clientId;
  value.grantedScopes = {QStringLiteral("openid"), QStringLiteral("email")};
  return value;
}
Accounts::Credential credential() {
  Accounts::Credential value;
  value.providerId = QStringLiteral("google");
  value.refreshToken = "synthetic-refresh";
  value.dpopKey = Crypto::generateDpopPrivateKey();
  value.nonce = QStringLiteral("previous-dpop-nonce");
  value.oidcNonce = QString(43, QLatin1Char('n'));
  value.issuer = QStringLiteral("https://accounts.google.com");
  return value;
}
QString serviceScope(const QString &kind) {
  if (kind == QStringLiteral("calendar")) return QStringLiteral("https://www.googleapis.com/auth/calendar");
  if (kind == QStringLiteral("email")) return QStringLiteral("https://www.googleapis.com/auth/gmail.modify");
  return QStringLiteral("https://www.googleapis.com/auth/drive");
}
QByteArray probeBody(const QString &kind) {
  if (kind == QStringLiteral("calendar"))
    return json({{QStringLiteral("items"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("calendar-one")},
                                                              {QStringLiteral("summary"), QStringLiteral("Calendar")}}}}});
  if (kind == QStringLiteral("email"))
    return json({{QStringLiteral("emailAddress"), email}});
  return json({{QStringLiteral("user"), QJsonObject{{QStringLiteral("permissionId"), QStringLiteral("drive-user")},
                                                   {QStringLiteral("displayName"), QStringLiteral("Synthetic User")}}}});
}
QJsonObject proofClaims(const QByteArray &proof) {
  return QJsonDocument::fromJson(QByteArray::fromBase64(proof.split('.')[1], QByteArray::Base64UrlEncoding)).object();
}
void sendCallback(QTcpSocket &browser, const QUrl &authorization) {
  const QUrlQuery query(authorization);
  const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri")));
  browser.connectToHost(redirect.host(), quint16(redirect.port()));
  QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
  browser.write("GET " + redirect.path().toLatin1() + "?state=" +
                QUrl::toPercentEncoding(query.queryItemValue(QStringLiteral("state"))) +
                "&code=synthetic%2Fcode HTTP/1.1\r\nHost: 127.0.0.1:" +
                QByteArray::number(redirect.port()) + "\r\n\r\n");
}
} // namespace

class GoogleProviderTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() {
    qRegisterMetaType<Accounts::Credential>();
    qRegisterMetaType<Accounts::RegisteredServiceAuthorization>();
    QVERIFY(key_.valid());
  }

  void serviceAuthorizationAndProbe_data() {
    QTest::addColumn<QString>("kind");
    QTest::newRow("calendar") << QStringLiteral("calendar");
    QTest::newRow("email") << QStringLiteral("email");
    QTest::newRow("files") << QStringLiteral("files");
  }
  void serviceAuthorizationAndProbe() {
    QFETCH(QString, kind);
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
    QSignalSpy identity(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    provider.beginService(kind, subject, QStringLiteral("https://accounts.google.com"));
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const auto query = QUrlQuery(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")),
             QStringLiteral("openid email ") + serviceScope(kind));
    auto body = tokenBody(key_.sign(claims(query.queryItemValue(QStringLiteral("nonce")))), true);
    body.insert(QStringLiteral("scope"), QStringLiteral("openid email ") + serviceScope(kind));
    network.responses.enqueue({200, json(body), "dpop-nonce"});
    network.responses.enqueue({200, key_.jwks()});
    network.responses.enqueue({200, probeBody(kind)});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(authorized.size(), 1);
    QCOMPARE(failed.size(), 0); QCOMPARE(identity.size(), 0);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests.last().operation, QNetworkAccessManager::GetOperation);
    QCOMPARE(network.requests.last().request.url().scheme(), QStringLiteral("https"));
    QCOMPARE(network.requests.last().request.rawHeader("Authorization"), QByteArray("Bearer synthetic-access"));
    QCOMPARE(network.requests.last().request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
             int(QNetworkRequest::ManualRedirectPolicy));
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(result.identity, subject); QCOMPARE(result.serviceKind, kind);
    QCOMPARE(result.grantedScopes, (QStringList{QStringLiteral("openid"), QStringLiteral("email"), serviceScope(kind)}));
    QCOMPARE(result.details.authorizedOperations,
             kind == QStringLiteral("email")
                 ? (QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")})
                 : (QStringList{QStringLiteral("read"), QStringLiteral("write")}));
    QCOMPARE(result.adapter, kind == QStringLiteral("calendar") ? QStringLiteral("google-calendar-api")
        : kind == QStringLiteral("email") ? QStringLiteral("gmail-api") : QStringLiteral("google-drive-api"));
    QCOMPARE(result.credential.refreshToken, QByteArray("synthetic-refresh"));
    QVERIFY(!json({{QStringLiteral("resource"), result.details.resourceId}}).contains("synthetic-access"));
  }

  void contactsGrant_data() {
    QTest::addColumn<bool>("writable");
    QTest::addColumn<bool>("linked");
    QTest::newRow("standalone read only") << false << false;
    QTest::newRow("linked read only") << false << true;
    QTest::newRow("standalone editable") << true << false;
    QTest::newRow("linked editable") << true << true;
  }

  void contactsGrant() {
    QFETCH(bool, writable);
    QFETCH(bool, linked);
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
    QSignalSpy authenticated(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    const auto kind = writable ? QStringLiteral("contacts") : QStringLiteral("contacts-readonly");
    const auto scope = writable ? QStringLiteral("https://www.googleapis.com/auth/contacts")
        : QStringLiteral("https://www.googleapis.com/auth/contacts.readonly");
    const QStringList scopes{QStringLiteral("openid"), QStringLiteral("email"), scope};
    provider.beginService(kind, linked ? subject : QString{}, linked ? account().server : QString{});
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")), scopes.join(u' '));
    auto body = tokenBody(key_.sign(claims(query.queryItemValue(QStringLiteral("nonce")))), true);
    body.insert(QStringLiteral("scope"), scopes.join(u' '));
    network.responses.enqueue({200, json(body), "dpop-nonce"});
    network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(authorized.size(), 1);
    QCOMPARE(network.requests.size(), 2);
    const auto grant = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(grant.identity, subject);
    QCOMPARE(grant.serviceKind, QStringLiteral("contacts"));
    QCOMPARE(grant.adapter, QStringLiteral("google-people-api"));
    QCOMPARE(grant.grantedScopes, scopes);
    QCOMPARE(grant.details.resourceId, subject);
    QCOMPARE(grant.details.authorizedOperations, writable
        ? (QStringList{QStringLiteral("read"), QStringLiteral("write")}) : QStringList{QStringLiteral("read")});
    QCOMPARE(grant.mailAccessToken, QByteArray("synthetic-access"));
    QVERIFY(grant.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QVERIFY(!Accounts::serializeCredential(grant.credential).contains("synthetic-access"));

    auto refreshed = tokenBody();
    refreshed.insert(QStringLiteral("scope"), scopes.join(u' '));
    network.responses.enqueue({200, json(refreshed)});
    network.responses.enqueue({200, userInfo()});
    provider.checkService(kind, account(), scopes, grant.credential);
    QTRY_COMPARE(authorized.size(), 2);
    const auto renewal = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.last().front());
    QCOMPARE(renewal.details.authorizedOperations, grant.details.authorizedOperations);
    QCOMPARE(renewal.mailAccessToken, QByteArray("synthetic-access"));
    QCOMPARE(renewal.identity, subject);
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(authenticated.size(), 0);

    refreshed.insert(QStringLiteral("scope"), scopes.join(u' ') + QStringLiteral(" https://www.googleapis.com/auth/gmail.modify"));
    network.responses.enqueue({200, json(refreshed)});
    provider.checkService(kind, account(), scopes, grant.credential);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("insufficient-scope"));
    QCOMPARE(authorized.size(), 2);
  }

  void serviceRejectsPartialScopeAndWrongIdentity() {
    for (const auto &returnedScope : {QStringLiteral("openid email"),
            QStringLiteral("openid email https://www.googleapis.com/auth/drive")}) {
      FakeNetwork network; GoogleProvider provider(&network, options());
      QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
      QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
      QSignalSpy failed(&provider, &GoogleProvider::failed);
      provider.beginService(QStringLiteral("calendar"), subject, QStringLiteral("https://accounts.google.com"));
      auto body = tokenBody("synthetic-id-token", true); body.insert(QStringLiteral("scope"), returnedScope);
      network.responses.enqueue({200, json(body), "dpop-nonce"});
      QTcpSocket callback; sendCallback(callback, browser.front().front().toUrl());
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(failed.front().front().toString(), QStringLiteral("insufficient-scope"));
      QCOMPARE(authorized.size(), 0); QCOMPARE(network.requests.size(), 1);
    }
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    provider.beginService(QStringLiteral("calendar"), subject, QStringLiteral("https://accounts.google.com"));
    const auto url = browser.front().front().toUrl();
    auto wrong = claims(QUrlQuery(url).queryItemValue(QStringLiteral("nonce")));
    wrong.insert(QStringLiteral("sub"), QStringLiteral("foreign-subject"));
    auto body = tokenBody(key_.sign(wrong), true);
    body.insert(QStringLiteral("scope"), QStringLiteral("openid email ") + serviceScope(QStringLiteral("calendar")));
    network.responses.enqueue({200, json(body), "dpop-nonce"}); network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0); QCOMPARE(network.requests.size(), 2);
  }

  void serviceProbeFailureAndCancellation() {
    const auto scopes = QStringList{QStringLiteral("openid"), QStringLiteral("email"), serviceScope(QStringLiteral("files"))};
    for (const auto &response : {Response{302, {}, {}, {}, QNetworkReply::NoError, QUrl(QStringLiteral("https://evil.invalid/"))},
                                 Response{200, {}, {}, {}, QNetworkReply::SslHandshakeFailedError},
                                 Response{200, QByteArray(128 * 1024 + 1, 'x')}}) {
      FakeNetwork network; GoogleProvider provider(&network, options());
      QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
      QSignalSpy failed(&provider, &GoogleProvider::failed);
      auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
      network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
      network.responses.enqueue(response);
      provider.checkService(QStringLiteral("files"), account(), scopes, credential());
      QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0);
      QCOMPARE(network.requests.size(), 3);
    }
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
    auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
    network.responses.enqueue({200, probeBody(QStringLiteral("files")), {}, {}, QNetworkReply::NoError, {}, true});
    provider.checkService(QStringLiteral("files"), account(), scopes, credential());
    QTRY_COMPARE(network.requests.size(), 3);
    provider.cancel(); QTest::qWait(20); QCOMPARE(authorized.size(), 0);
  }

  void serviceRefreshRotationAndRegistrationGate() {
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy authorized(&provider, &GoogleProvider::serviceAuthorized);
    const auto scopes = QStringList{QStringLiteral("openid"), QStringLiteral("email"), serviceScope(QStringLiteral("email"))};
    auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    body.insert(QStringLiteral("refresh_token"), QStringLiteral("rotated-service-refresh"));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
    network.responses.enqueue({200, probeBody(QStringLiteral("email"))});
    provider.checkService(QStringLiteral("email"), account(), scopes, credential());
    QTRY_COMPARE(authorized.size(), 1);
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(result.credential.refreshToken, QByteArray("rotated-service-refresh"));
    QCOMPARE(result.details.resourceId, email);
    QCOMPARE(result.mailAccessToken, QByteArray("synthetic-access"));
    QVERIFY(result.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QVERIFY(!Accounts::serializeCredential(result.credential).contains("synthetic-access"));
    GoogleProvider unavailable(&network, {});
    QSignalSpy failed(&unavailable, &GoogleProvider::failed);
    unavailable.beginService(QStringLiteral("calendar"), subject, QStringLiteral("https://accounts.google.com"));
    QCOMPARE(failed.size(), 1); QCOMPARE(failed.front().front().toString(), QStringLiteral("provider-unavailable"));
    QSignalSpy invalid(&provider, &GoogleProvider::failed);
    QSignalSpy prompts(&provider, &GoogleProvider::authorizationRequired);
    provider.beginService(QStringLiteral("other-contacts"), subject, QStringLiteral("https://accounts.google.com"));
    provider.beginService(QStringLiteral("contacts"), subject, {});
    provider.beginService(QStringLiteral("contacts-readonly"), {}, QStringLiteral("https://accounts.google.com"));
    QCOMPARE(invalid.size(), 3);
    QCOMPARE(prompts.size(), 0);
    QCOMPARE(network.requests.size(), 3);
  }

  void rateLimitFailsClosedWithoutAutomaticRetry() {
    FakeNetwork network; GoogleProvider provider(&network, options());
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    Response limited; limited.status = 429; limited.body = "PRIVATE";
    limited.contentType = "text/html"; limited.retryAfter = "120";
    network.responses.enqueue(limited);
    provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("server-unavailable"));
    QCOMPARE(accepted.size(), 0); QVERIFY(!provider.busy());
    QTest::qWait(50);
    QCOMPARE(network.requests.size(), 1);
  }

  void initialFlowAndRequestPolicy() {
    FakeNetwork network;
    GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    provider.begin();
    QCOMPARE(browser.size(), 1);
    QCOMPARE(network.requests.size(), 0);
    const auto url = browser.front().front().toUrl();
    QCOMPARE(url.scheme(), QStringLiteral("https"));
    QCOMPARE(url.host(), QStringLiteral("accounts.google.com"));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")), QStringLiteral("openid email"));
    QCOMPARE(query.queryItemValue(QStringLiteral("access_type")), QStringLiteral("offline"));
    QCOMPARE(query.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    const auto nonce = query.queryItemValue(QStringLiteral("nonce"));
    QVERIFY(nonce.size() >= 43);
    QVERIFY(query.queryItemValue(QStringLiteral("state")) != nonce);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(nonce)), true)), "next-nonce"});
    network.responses.enqueue({200, key_.jwks(), {}, "public, max-age=3600"});
    QTcpSocket callback;
    sendCallback(callback, url);
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(network.requests.size(), 2);
    QCOMPARE(accepted.front()[0].toString(), subject);
    QCOMPARE(accepted.front()[1].toString(), email);
    const auto saved = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(saved.providerId, QStringLiteral("google"));
    QCOMPARE(saved.refreshToken, QByteArray("synthetic-refresh"));
    QCOMPARE(saved.nonce, QStringLiteral("next-nonce"));
    QCOMPARE(saved.oidcNonce, nonce);
    QVERIFY(Crypto::isValidDpopPrivateKey(saved.dpopKey));
    QVERIFY(saved.password.isEmpty());
    const QUrlQuery form(QString::fromLatin1(network.requests[0].body));
    QVERIFY(!form.hasQueryItem(QStringLiteral("client_secret")));
    QCOMPARE(form.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded), QStringLiteral("synthetic/code"));
    QCOMPARE(QString::fromLatin1(Crypto::pkceChallenge(form.queryItemValue(QStringLiteral("code_verifier")).toLatin1())),
             query.queryItemValue(QStringLiteral("code_challenge")));
    const auto proof = proofClaims(network.requests[0].request.rawHeader("DPoP"));
    QCOMPARE(proof.value(QStringLiteral("jti")).toString(),
             QString::fromLatin1(b64(QCryptographicHash::hash("synthetic/code", QCryptographicHash::Sha256))));
    for (const auto &request : network.requests) {
      QCOMPARE(request.request.url().scheme(), QStringLiteral("https"));
      QCOMPARE(request.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt(), int(QNetworkRequest::Manual));
      QVERIFY(!request.request.hasRawHeader("Authorization"));
    }
  }

  void refreshNonceRetryAndUserInfoBinding() {
    FakeNetwork network;
    network.responses.enqueue({400, json({{QStringLiteral("error"), QStringLiteral("use_dpop_nonce")}}), "fresh-challenge"});
    auto body = tokenBody();
    body.remove(QStringLiteral("scope"));
    body.insert(QStringLiteral("refresh_token"), QStringLiteral("rotated-refresh"));
    network.responses.enqueue({200, json(body), "next-nonce"});
    network.responses.enqueue({200, userInfo()});
    GoogleProvider provider(&network, options());
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    const auto original = credential();
    provider.check(account(), original);
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(browser.size(), 0);
    QCOMPARE(network.requests.size(), 3);
    const auto first = proofClaims(network.requests[0].request.rawHeader("DPoP"));
    const auto second = proofClaims(network.requests[1].request.rawHeader("DPoP"));
    QCOMPARE(first.value(QStringLiteral("nonce")).toString(), original.nonce);
    QCOMPARE(second.value(QStringLiteral("nonce")).toString(), QStringLiteral("fresh-challenge"));
    QVERIFY(first.value(QStringLiteral("jti")) != second.value(QStringLiteral("jti")));
    QCOMPARE(network.requests[0].body, network.requests[1].body);
    QCOMPARE(network.requests[2].request.url(), QUrl(QStringLiteral("https://openidconnect.googleapis.com/v1/userinfo")));
    QCOMPARE(network.requests[2].request.rawHeader("Authorization"), QByteArray("Bearer synthetic-access"));
    QVERIFY(!network.requests[2].request.hasRawHeader("DPoP"));
    const auto saved = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(saved.refreshToken, QByteArray("rotated-refresh"));
    QCOMPARE(saved.dpopKey, original.dpopKey);
    QCOMPARE(saved.nonce, QStringLiteral("next-nonce"));
    QCOMPARE(saved.oidcNonce, original.oidcNonce);
    QCOMPARE(saved.issuer, original.issuer);
  }

  void initialResponseRequiresRetainableGrant_data() {
    QTest::addColumn<QByteArray>("missing");
    for (const auto *field : {"nonce", "refresh_token", "id_token", "scope"})
      QTest::newRow(field) << QByteArray(field);
  }

  void initialResponseRequiresRetainableGrant() {
    QFETCH(QByteArray, missing);
    FakeNetwork network;
    GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    provider.begin();
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const auto nonce = QUrlQuery(url).queryItemValue(QStringLiteral("nonce"));
    auto body = tokenBody(key_.sign(claims(nonce)), true);
    body.remove(QString::fromLatin1(missing));
    network.responses.enqueue({200, json(body), missing == "nonce" ? QByteArray{} : QByteArray("next-nonce")});
    QTcpSocket callback;
    sendCallback(callback, url);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), missing == "scope" ? QStringLiteral("insufficient-scope")
                                                                  : QStringLiteral("invalid-response"));
    QCOMPARE(accepted.size(), 0);
    QCOMPARE(network.requests.size(), 1);
  }

  void initialNonceChallengeRetainsPkceAndKey() {
    FakeNetwork network;
    GoogleProvider provider(&network, options());
    QSignalSpy browser(&provider, &GoogleProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    provider.begin();
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const auto nonce = QUrlQuery(url).queryItemValue(QStringLiteral("nonce"));
    network.responses.enqueue({400, json({{QStringLiteral("error"), QStringLiteral("use_dpop_nonce")}}),
                               "challenge", {}, QNetworkReply::ContentAccessDenied});
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(nonce)), true)), "retained-nonce"});
    network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback;
    sendCallback(callback, url);
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests[0].body, network.requests[1].body);
    const auto first = network.requests[0].request.rawHeader("DPoP");
    const auto second = network.requests[1].request.rawHeader("DPoP");
    QVERIFY(!proofClaims(first).contains(QStringLiteral("nonce")));
    QCOMPARE(proofClaims(second).value(QStringLiteral("nonce")).toString(), QStringLiteral("challenge"));
    QCOMPARE(proofClaims(first).value(QStringLiteral("jti")), proofClaims(second).value(QStringLiteral("jti")));
    QCOMPARE(first.split('.')[0], second.split('.')[0]);
  }

  void refreshFailures_data() {
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QString>("failure");
    QTest::newRow("userinfo-subject") << QByteArray("subject") << QStringLiteral("identity-mismatch");
    QTest::newRow("userinfo-malformed") << QByteArray("userinfo") << QStringLiteral("invalid-response");
    QTest::newRow("broader-grant") << QByteArray("scopes") << QStringLiteral("insufficient-scope");
    QTest::newRow("nonce-malformed") << QByteArray("nonce") << QStringLiteral("invalid-response");
    QTest::newRow("bad-token") << QByteArray("token") << QStringLiteral("invalid-response");
    QTest::newRow("bad-id") << QByteArray("id") << QStringLiteral("invalid-response");
    QTest::newRow("revoked") << QByteArray("revoked") << QStringLiteral("credentials-rejected");
    QTest::newRow("second-nonce-challenge") << QByteArray("retry") << QStringLiteral("invalid-response");
    QTest::newRow("redirect") << QByteArray("redirect") << QStringLiteral("unsafe-endpoint");
    QTest::newRow("oversized") << QByteArray("oversized") << QStringLiteral("invalid-response");
    QTest::newRow("tls") << QByteArray("tls") << QStringLiteral("tls");
  }

  void refreshFailures() {
    QFETCH(QByteArray, kind);
    QFETCH(QString, failure);
    FakeNetwork network;
    auto body = tokenBody();
    Response response{200, {}, "next-nonce"};
    if (kind == "scopes") body.insert(QStringLiteral("scope"), QStringLiteral("openid email https://www.googleapis.com/auth/drive"));
    if (kind == "nonce") response.nonce = "invalid nonce";
    if (kind == "token") body.insert(QStringLiteral("access_token"), QStringLiteral("bad\nheader"));
    if (kind == "id") body.insert(QStringLiteral("id_token"), QStringLiteral("not-a-jwt"));
    if (kind == "revoked") { response.status = 400; body = {{QStringLiteral("error"), QStringLiteral("invalid_grant")}, {QStringLiteral("error_description"), QStringLiteral("PRIVATE")}}; }
    if (kind == "retry") { response.status = 400; body = {{QStringLiteral("error"), QStringLiteral("use_dpop_nonce")}}; }
    if (kind == "redirect") { response.status = 302; response.redirect = QUrl(QStringLiteral("https://evil.example")); }
    if (kind == "tls") response.error = QNetworkReply::SslHandshakeFailedError;
    response.body = kind == "oversized" ? QByteArray(128 * 1024 + 1, 'x') : json(body);
    network.responses.enqueue(response);
    if (kind == "retry") network.responses.enqueue(response);
    else if (kind == "id") network.responses.enqueue({200, key_.jwks()});
    else if (kind == "subject") network.responses.enqueue({200, userInfo(QStringLiteral("different-subject"))});
    else if (kind == "userinfo") network.responses.enqueue({200, json({{QStringLiteral("sub"), subject}, {QStringLiteral("email_verified"), "yes"}})});
    GoogleProvider provider(&network, options());
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), failure);
    QCOMPARE(accepted.size(), 0);
    QVERIFY(!provider.busy());
    QVERIFY(network.responses.isEmpty());
  }

  void keyCacheRotationAndRefreshIdPolicy() {
    FakeNetwork network;
    GoogleProvider provider(&network, options());
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    const auto saved = credential();
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims()))), "nonce-1"});
    network.responses.enqueue({200, key_.jwks(), {}, "max-age=3600"});
    provider.check(account(), saved);
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(network.requests.size(), 2);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims()))), "nonce-2"});
    provider.check(account(), saved);
    QTRY_COMPARE(accepted.size(), 2);
    QCOMPARE(network.requests.size(), 3);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(), QStringLiteral("key-two")))), "nonce-3"});
    network.responses.enqueue({200, key_.jwks(QStringLiteral("key-two")), {}, "max-age=3600"});
    provider.check(account(), saved);
    QTRY_COMPARE(accepted.size(), 3);
    QCOMPARE(network.requests.size(), 5);
    auto substituted = claims();
    substituted.insert(QStringLiteral("sub"), QStringLiteral("other-subject"));
    network.responses.enqueue({200, json(tokenBody(key_.sign(substituted, QStringLiteral("key-two")))), "nonce-4"});
    provider.check(account(), saved);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(accepted.size(), 3);
    QCOMPARE(network.requests.size(), 6);
  }

  void expiredCacheRefetchAndUnknownKeyBound() {
    FakeNetwork network;
    GoogleProvider provider(&network, options());
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    const auto saved = credential();
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims()))), "nonce-1"});
    network.responses.enqueue({200, key_.jwks(), {}, "no-cache, max-age=3600"});
    provider.check(account(), saved);
    QTRY_COMPARE(accepted.size(), 1);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(), QStringLiteral("missing")))), "nonce-2"});
    network.responses.enqueue({200, key_.jwks(), {}, "max-age=3600"});
    provider.check(account(), saved);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(accepted.size(), 1);
  }

  void registrationCancellationAndTimeout() {
    FakeNetwork network;
    GoogleProvider missing(&network, {});
    QSignalSpy unavailable(&missing, &GoogleProvider::failed);
    missing.begin();
    QCOMPARE(unavailable.size(), 1);
    QVERIFY(!missing.configured());
    QCOMPARE(network.requests.size(), 0);
    auto quick = options(); quick.requestTimeoutMs = 20;
    GoogleProvider provider(&network, quick);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    network.responses.enqueue({200, {}, {}, {}, QNetworkReply::NoError, {}, true});
    provider.check(account(), credential());
    provider.cancel();
    QVERIFY(!provider.busy());
    QTest::qWait(30);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(accepted.size(), 0);
    network.responses.enqueue({200, {}, {}, {}, QNetworkReply::NoError, {}, true});
    provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("timed-out"));
    auto foreign = account(); foreign.clientId = QStringLiteral("other.apps.googleusercontent.com");
    provider.check(foreign, credential());
    QCOMPARE(failed.size(), 2);
    QCOMPARE(network.requests.size(), 2);
  }

  void optionalNonceAndIdentityMetadata_data() {
    QTest::addColumn<bool>("previousNonce");
    QTest::addColumn<bool>("emailPresent");
    QTest::newRow("initially-empty-nonce-no-email") << false << false;
    QTest::newRow("retain-nonce-no-email") << true << false;
    QTest::newRow("retain-nonce-email-only") << true << true;
  }

  void optionalNonceAndIdentityMetadata() {
    QFETCH(bool, previousNonce);
    QFETCH(bool, emailPresent);
    FakeNetwork network;
    network.responses.enqueue({200, json(tokenBody())});
    QJsonObject info{{QStringLiteral("sub"), subject}};
    if (emailPresent) info.insert(QStringLiteral("email"), email);
    network.responses.enqueue({200, json(info)});
    GoogleProvider provider(&network, options());
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    auto saved = credential();
    if (!previousNonce) saved.nonce.clear();
    provider.check(account(), saved);
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(failed.size(), 0);
    const auto refreshed = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(refreshed.nonce, saved.nonce);
    QCOMPARE(refreshed.refreshToken, saved.refreshToken);
    QCOMPARE(refreshed.dpopKey, saved.dpopKey);
    QCOMPARE(accepted.front()[1].toString(), emailPresent ? email : subject);
    QCOMPARE(accepted.front()[2].toBool(), false);
    const auto proof = proofClaims(network.requests[0].request.rawHeader("DPoP"));
    QCOMPARE(proof.contains(QStringLiteral("nonce")), previousNonce);
  }

  void strictResponseFailures_data() {
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QString>("failure");
    for (const auto *kind : {"duplicate-token", "duplicate-userinfo", "non-ascii-access", "non-ascii-refresh",
                             "non-ascii-id", "invalid-utf8", "missing-scope", "null-email", "string-verified"})
      QTest::newRow(kind) << QByteArray(kind) << QStringLiteral("invalid-response");
    QTest::newRow("offline-no-json") << QByteArray("offline") << QStringLiteral("network");
    QTest::newRow("transport-timeout") << QByteArray("timeout") << QStringLiteral("timed-out");
    QTest::newRow("html-server-error") << QByteArray("server") << QStringLiteral("server-unavailable");
    QTest::newRow("registration-refused") << QByteArray("client") << QStringLiteral("provider-unavailable");
  }

  void strictResponseFailures() {
    QFETCH(QByteArray, kind);
    QFETCH(QString, failure);
    FakeNetwork network;
    auto body = tokenBody();
    Response response{200, {}, "next-nonce"};
    if (kind == "non-ascii-access") body.insert(QStringLiteral("access_token"), QString::fromUtf8("token\xC4\x80"));
    if (kind == "non-ascii-refresh") body.insert(QStringLiteral("refresh_token"), QString::fromUtf8("token\xC4\x80"));
    if (kind == "non-ascii-id") body.insert(QStringLiteral("id_token"), QString::fromUtf8("token\xC4\x80"));
    if (kind == "client") {
      response.status = 400;
      response.error = QNetworkReply::ContentAccessDenied;
      body = {{QStringLiteral("error"), QStringLiteral("invalid_client")}};
    }
    response.body = json(body);
    if (kind == "duplicate-token") response.body.insert(1, "\"access_token\":\"substituted\",");
    if (kind == "invalid-utf8") response.body.replace("synthetic-access", QByteArray("bad\xC0\xAF"));
    if (kind == "offline" || kind == "timeout" || kind == "server") {
      response.status = kind == "server" ? 503 : 0;
      response.body = "";
      response.contentType = "text/html";
      response.error = kind == "timeout" ? QNetworkReply::TimeoutError : QNetworkReply::HostNotFoundError;
    }
    // Explicit null scope must not be silently treated as an omitted refresh scope.
    if (kind == "missing-scope") {
      body.insert(QStringLiteral("scope"), QJsonValue::Null);
      response.body = json(body);
      failure = QStringLiteral("insufficient-scope");
    }
    network.responses.enqueue(response);
    if (kind == "duplicate-userinfo")
      network.responses.enqueue({200, "{\"sub\":\"other\",\"sub\":\"synthetic-subject\"}"});
    if (kind == "null-email")
      network.responses.enqueue({200, json({{QStringLiteral("sub"), subject}, {QStringLiteral("email"), QJsonValue::Null}})});
    if (kind == "string-verified")
      network.responses.enqueue({200, json({{QStringLiteral("sub"), subject}, {QStringLiteral("email_verified"), "true"}})});
    GoogleProvider provider(&network, options());
    QSignalSpy failed(&provider, &GoogleProvider::failed);
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), failure);
    QCOMPARE(accepted.size(), 0);
    QVERIFY(!provider.busy());
    QVERIFY(network.responses.isEmpty());
  }

  void nativeClientSecretIsOptionalAndBounded() {
    FakeNetwork network;
    auto registered = options();
    registered.clientSecret = QStringLiteral("synthetic-registration");
    GoogleProvider provider(&network, registered);
    QVERIFY(provider.configured());
    network.responses.enqueue({200, json(tokenBody())});
    network.responses.enqueue({200, userInfo()});
    QSignalSpy accepted(&provider, &GoogleProvider::authenticated);
    provider.check(account(), credential());
    QTRY_COMPARE(accepted.size(), 1);
    const QUrlQuery form(QString::fromLatin1(network.requests.front().body));
    QCOMPARE(form.queryItemValue(QStringLiteral("client_secret")), registered.clientSecret);
    registered.clientSecret = QString::fromUtf8("invalid\xC4\x80");
    GoogleProvider invalid(&network, registered);
    QVERIFY(!invalid.configured());
  }
private:
  SigningKey key_;
};

QTEST_GUILESS_MAIN(GoogleProviderTest)
#include "google_provider_test.moc"
