#include "accountsd/microsoft_provider.h"
#include "accountsd/oauth_crypto.h"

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

using HyprShelld::MicrosoftProvider;
namespace Accounts = HyprShelld::Accounts;
namespace Crypto = HyprShelld::OAuthCrypto;
Q_DECLARE_METATYPE(Accounts::Credential)

namespace {
const QString clientId = QStringLiteral("01234567-89ab-4cde-8f01-23456789abcd");
const QString tenant = QStringLiteral("fedcba98-7654-4321-8123-456789abcdef");
const QString personalTenant = QStringLiteral("9188040d-6c67-4c5b-b112-36a304b66dad");
const QString subject = QStringLiteral("synthetic-subject");
const QString email = QStringLiteral("synthetic@example.test");
QString issuer(const QString &id = tenant) { return QStringLiteral("https://login.microsoftonline.com/%1/v2.0").arg(id); }
QByteArray json(const QJsonObject &value) { return QJsonDocument(value).toJson(QJsonDocument::Compact); }
QByteArray b64(const QByteArray &value) { return value.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals); }

class SigningKey final {
public:
  SigningKey() : key_(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", 2048), EVP_PKEY_free) {}
  bool valid() const { return bool(key_); }
  QByteArray jwks(const QString &kid = QStringLiteral("key-one")) const {
    const auto parameter = [this](const char *name) {
      BIGNUM *number = nullptr;
      if (EVP_PKEY_get_bn_param(key_.get(), name, &number) != 1) return QString{};
      QByteArray bytes(BN_num_bytes(number), Qt::Uninitialized);
      BN_bn2bin(number, reinterpret_cast<unsigned char *>(bytes.data()));
      BN_free(number);
      return QString::fromLatin1(b64(bytes));
    };
    const QJsonObject key{{QStringLiteral("kty"), QStringLiteral("RSA")}, {QStringLiteral("alg"), QStringLiteral("RS256")},
      {QStringLiteral("use"), QStringLiteral("sig")}, {QStringLiteral("kid"), kid},
      {QStringLiteral("issuer"), QStringLiteral("https://login.microsoftonline.com/{tenantid}/v2.0")},
      {QStringLiteral("n"), parameter(OSSL_PKEY_PARAM_RSA_N)}, {QStringLiteral("e"), parameter(OSSL_PKEY_PARAM_RSA_E)}};
    return json({{QStringLiteral("keys"), QJsonArray{key}}});
  }
  QByteArray sign(const QJsonObject &claims, const QString &kid = QStringLiteral("key-one")) const {
    const auto input = b64(json({{QStringLiteral("alg"), QStringLiteral("RS256")},
                                 {QStringLiteral("kid"), kid}})) + '.' + b64(json(claims));
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!context || EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key_.get()) != 1) return {};
    size_t count = 0;
    if (EVP_DigestSign(context.get(), nullptr, &count,
                       reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size())) != 1) return {};
    QByteArray signature(qsizetype(count), Qt::Uninitialized);
    if (EVP_DigestSign(context.get(), reinterpret_cast<unsigned char *>(signature.data()), &count,
                       reinterpret_cast<const unsigned char *>(input.constData()), size_t(input.size())) != 1) return {};
    signature.resize(qsizetype(count));
    return input + '.' + b64(signature);
  }
private:
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key_;
};

struct Response final {
  int status = 200;
  QByteArray body;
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
  qint64 bytesAvailable() const override { return (ready_ ? body_.size() - offset_ : 0) + QIODevice::bytesAvailable(); }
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
  QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request, QIODevice *outgoing) override {
    requests.append({operation, request, outgoing ? outgoing->readAll() : QByteArray{}});
    Response response;
    if (responses.isEmpty()) { response.status = 0; response.error = QNetworkReply::UnknownNetworkError; }
    else response = responses.dequeue();
    return new FakeReply(request, operation, std::move(response), this);
  }
};

MicrosoftProvider::Options options() { return {clientId, 1000, 5000}; }
QJsonObject claims(const QString &nonce = {}, const QString &tenantId = tenant) {
  const auto now = QDateTime::currentSecsSinceEpoch();
  QJsonObject value{{QStringLiteral("iss"), issuer(tenantId)}, {QStringLiteral("tid"), tenantId},
    {QStringLiteral("ver"), QStringLiteral("2.0")}, {QStringLiteral("sub"), subject},
    {QStringLiteral("aud"), clientId}, {QStringLiteral("iat"), now}, {QStringLiteral("nbf"), now},
    {QStringLiteral("exp"), now + 3600}, {QStringLiteral("email"), email}, {QStringLiteral("name"), QStringLiteral("Synthetic User")}};
  if (!nonce.isEmpty()) value.insert(QStringLiteral("nonce"), nonce);
  return value;
}
QJsonObject tokenBody(const QByteArray &id = {}, bool initial = false) {
  QJsonObject object{{QStringLiteral("access_token"), QStringLiteral("synthetic-access")},
    {QStringLiteral("token_type"), QStringLiteral("Bearer")}, {QStringLiteral("expires_in"), 3600},
    {QStringLiteral("scope"), QStringLiteral("openid profile email")}};
  if (!id.isEmpty()) object.insert(QStringLiteral("id_token"), QString::fromLatin1(id));
  if (initial) object.insert(QStringLiteral("refresh_token"), QStringLiteral("synthetic-refresh"));
  return object;
}
QByteArray userInfo(const QString &id = subject) {
  return json({{QStringLiteral("sub"), id}, {QStringLiteral("email"), email}, {QStringLiteral("name"), QStringLiteral("Synthetic User")}});
}
Accounts::ResolvedAccount account() {
  Accounts::ResolvedAccount value;
  value.providerId = QStringLiteral("microsoft"); value.server = issuer(); value.identity = subject;
  value.displayName = email; value.clientId = clientId;
  value.grantedScopes = {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
  return value;
}
Accounts::Credential credential() {
  Accounts::Credential value;
  value.providerId = QStringLiteral("microsoft"); value.refreshToken = "synthetic-refresh";
  value.oidcNonce = QString(43, QLatin1Char('n')); value.issuer = issuer();
  return value;
}
QStringList serviceScopes(const QString &kind) {
  QStringList values{QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
  if (kind == QStringLiteral("calendar")) values << QStringLiteral("Calendars.ReadWrite");
  else if (kind == QStringLiteral("email"))
    values << QStringLiteral("Mail.ReadWrite") << QStringLiteral("Mail.Send") << QStringLiteral("User.Read");
  else values << QStringLiteral("Files.ReadWrite");
  return values;
}
QByteArray probeBody(const QString &kind) {
  return json({{QStringLiteral("value"), QJsonArray{QJsonObject{
      {QStringLiteral("id"), QStringLiteral("resource-one")},
      {kind == QStringLiteral("email") ? QStringLiteral("displayName") : QStringLiteral("name"),
       QStringLiteral("Synthetic Resource")}}}}});
}
void sendCallback(QTcpSocket &browser, const QUrl &authorization, const QByteArray &overrideQuery = {}) {
  const QUrlQuery query(authorization);
  const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri")));
  // Connect to the actual IPv4 listener while sending the registered localhost host.
  browser.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
  QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
  const auto fields = overrideQuery.isEmpty()
      ? "state=" + QUrl::toPercentEncoding(query.queryItemValue(QStringLiteral("state"))) + "&code=synthetic%2Fcode"
      : overrideQuery;
  browser.write("GET " + redirect.path().toLatin1() + '?' + fields + " HTTP/1.1\r\nHost: localhost:" +
                QByteArray::number(redirect.port()) + "\r\n\r\n");
}
} // namespace

class MicrosoftProviderTest final : public QObject {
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
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    QSignalSpy identity(&provider, &MicrosoftProvider::authenticated);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    provider.beginService(kind, subject, issuer());
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")),
             serviceScopes(kind).join(QLatin1Char(' ')) + QStringLiteral(" offline_access"));
    auto body = tokenBody(key_.sign(claims(query.queryItemValue(QStringLiteral("nonce")))), true);
    body.insert(QStringLiteral("scope"), serviceScopes(kind).join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, key_.jwks()});
    network.responses.enqueue({200, probeBody(kind)});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(authorized.size(), 1); QCOMPARE(failed.size(), 0); QCOMPARE(identity.size(), 0);
    QCOMPARE(network.requests.size(), 3);
    QCOMPARE(network.requests.last().operation, QNetworkAccessManager::GetOperation);
    QCOMPARE(network.requests.last().request.url().host(), QStringLiteral("graph.microsoft.com"));
    QCOMPARE(network.requests.last().request.rawHeader("Authorization"), QByteArray("Bearer synthetic-access"));
    QCOMPARE(network.requests.last().request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
             int(QNetworkRequest::ManualRedirectPolicy));
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(result.providerId, QStringLiteral("microsoft")); QCOMPARE(result.identity, subject);
    QCOMPARE(result.serviceKind, kind); QCOMPARE(result.grantedScopes, serviceScopes(kind));
    QCOMPARE(result.credential.issuer, issuer());
    QCOMPARE(result.details.resourceId, QStringLiteral("resource-one"));
    QCOMPARE(result.details.authorizedOperations,
             kind == QStringLiteral("email")
                 ? (QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")})
                 : (QStringList{QStringLiteral("read"), QStringLiteral("write")}));
  }

  void mailRejectsPermissionChanges_data() {
    QTest::addColumn<bool>("refresh");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("connect-missing-profile") << false << false;
    QTest::newRow("refresh-lost-profile") << true << false;
    QTest::newRow("legacy-unrequested-profile") << true << true;
  }

  void mailRejectsPermissionChanges() {
    QFETCH(bool, refresh);
    QFETCH(bool, legacy);
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    const auto kind = QStringLiteral("email");
    const auto current = serviceScopes(kind);
    auto old = current;
    old.removeAll(QStringLiteral("User.Read"));
    auto body = tokenBody("synthetic-id", !refresh);
    body.insert(QStringLiteral("scope"), (legacy ? current : old).join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)});
    QTcpSocket callback;
    if (refresh) {
      provider.checkService(kind, account(), legacy ? old : current, credential());
    } else {
      QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
      provider.beginService(kind, subject, issuer());
      QCOMPARE(browser.size(), 1);
      sendCallback(callback, browser.front().front().toUrl());
    }
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.first().first().toString(), QStringLiteral("insufficient-scope"));
    QCOMPARE(network.requests.size(), 1);
    QVERIFY(authorized.isEmpty());
  }

  void serviceRejectsPartialScopeAndWrongTenant() {
    for (const auto &returnedScope : {QStringLiteral("openid profile email"),
            QStringLiteral("openid profile email Files.ReadWrite")}) {
      FakeNetwork network; MicrosoftProvider provider(&network, options());
      QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
      QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
      QSignalSpy failed(&provider, &MicrosoftProvider::failed);
      provider.beginService(QStringLiteral("calendar"), subject, issuer());
      auto body = tokenBody("synthetic-id-token", true);
      body.insert(QStringLiteral("scope"), returnedScope);
      network.responses.enqueue({200, json(body)});
      QTcpSocket callback; sendCallback(callback, browser.front().front().toUrl());
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(failed.front().front().toString(), QStringLiteral("insufficient-scope"));
      QCOMPARE(authorized.size(), 0); QCOMPARE(network.requests.size(), 1);
    }
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    provider.beginService(QStringLiteral("calendar"), subject, issuer());
    const auto url = browser.front().front().toUrl();
    auto body = tokenBody(key_.sign(claims(QUrlQuery(url).queryItemValue(QStringLiteral("nonce")), personalTenant)), true);
    body.insert(QStringLiteral("scope"), serviceScopes(QStringLiteral("calendar")).join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0); QCOMPARE(network.requests.size(), 2);
  }

  void emptyDriveListCannotAuthorizeFiles() {
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    const auto scopes = serviceScopes(QStringLiteral("files"));
    auto body = tokenBody();
    body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)});
    network.responses.enqueue({200, userInfo()});
    network.responses.enqueue({200, R"({"value":[]})"});
    provider.checkService(QStringLiteral("files"), account(), scopes, credential());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.first().first().toString(), QStringLiteral("drive-unavailable"));
    QCOMPARE(authorized.size(), 0);
    QVERIFY(!provider.busy());
  }

  void serviceProbeFailuresCancellationAndRegistration() {
    const auto scopes = serviceScopes(QStringLiteral("files"));
    for (const auto &response : {Response{302, {}, {}, QNetworkReply::NoError, QUrl(QStringLiteral("https://evil.invalid/"))},
                                 Response{200, {}, {}, QNetworkReply::SslHandshakeFailedError},
                                 Response{200, QByteArray(128 * 1024 + 1, 'x')}}) {
      FakeNetwork network; MicrosoftProvider provider(&network, options());
      QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
      QSignalSpy failed(&provider, &MicrosoftProvider::failed);
      auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
      network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
      network.responses.enqueue(response);
      provider.checkService(QStringLiteral("files"), account(), scopes, credential());
      QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0); QCOMPARE(network.requests.size(), 3);
    }
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
    network.responses.enqueue({200, probeBody(QStringLiteral("files")), {}, QNetworkReply::NoError, {}, true});
    provider.checkService(QStringLiteral("files"), account(), scopes, credential());
    QTRY_COMPARE(network.requests.size(), 3);
    provider.cancel(); QTest::qWait(20); QCOMPARE(authorized.size(), 0);
    MicrosoftProvider unavailable(&network, {});
    QSignalSpy failed(&unavailable, &MicrosoftProvider::failed);
    unavailable.beginService(QStringLiteral("calendar"), subject, issuer());
    QCOMPARE(failed.size(), 1);
    QSignalSpy invalid(&provider, &MicrosoftProvider::failed);
    provider.beginService(QStringLiteral("directory"), subject, issuer());
    provider.beginService(QStringLiteral("contacts"), subject, {});
    provider.beginService(QStringLiteral("contacts-readonly"), {}, issuer());
    QCOMPARE(invalid.size(), 3);
  }

  void contactsGrant_data() {
    QTest::addColumn<bool>("writable");
    QTest::addColumn<bool>("linked");
    QTest::newRow("personal standalone read") << false << false;
    QTest::newRow("personal standalone edit") << true << false;
    QTest::newRow("organization linked read") << false << true;
    QTest::newRow("organization linked edit") << true << true;
  }

  void contactsGrant() {
    QFETCH(bool, writable);
    QFETCH(bool, linked);
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    const auto kind = writable ? QStringLiteral("contacts") : QStringLiteral("contacts-readonly");
    const auto tenantId = linked ? tenant : personalTenant;
    auto scopes = account().grantedScopes;
    scopes.append(writable ? QStringLiteral("Contacts.ReadWrite") : QStringLiteral("Contacts.Read"));
    provider.beginService(kind, linked ? subject : QString{}, linked ? issuer() : QString{});
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")), scopes.join(u' ') + QStringLiteral(" offline_access"));
    auto body = tokenBody(key_.sign(claims(query.queryItemValue(QStringLiteral("nonce")), tenantId)), true);
    body.insert(QStringLiteral("scope"), scopes.join(u' '));
    network.responses.enqueue({200, json(body)});
    network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(authorized.size(), 1);
    QCOMPARE(network.requests.size(), 2);
    const auto grant = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(grant.credential.issuer, issuer(tenantId));
    QCOMPARE(grant.identity, subject);
    QCOMPARE(grant.serviceKind, QStringLiteral("contacts"));
    QCOMPARE(grant.adapter, QStringLiteral("microsoft-graph-contacts"));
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
    auto saved = account();
    saved.server = grant.credential.issuer;
    provider.checkService(kind, saved, scopes, grant.credential);
    QTRY_COMPARE(authorized.size(), 2);
    const auto renewal = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.last().front());
    QCOMPARE(renewal.details.authorizedOperations, grant.details.authorizedOperations);
    QCOMPARE(renewal.mailAccessToken, QByteArray("synthetic-access"));
    QCOMPARE(renewal.credential.issuer, issuer(tenantId));
    QCOMPARE(network.requests.size(), 4);
    QCOMPARE(failed.size(), 0);

    refreshed.insert(QStringLiteral("scope"), scopes.join(u' ') + QStringLiteral(" People.Read"));
    network.responses.enqueue({200, json(refreshed)});
    provider.checkService(kind, saved, scopes, grant.credential);
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("insufficient-scope"));
    QCOMPARE(authorized.size(), 2);
  }

  void serviceRefreshRotatesAndStaysTenantBound_data() {
    QTest::addColumn<bool>("legacy");
    QTest::newRow("verified-sender") << false;
    QTest::newRow("legacy-mail") << true;
  }

  void serviceRefreshRotatesAndStaysTenantBound() {
    QFETCH(bool, legacy);
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy authorized(&provider, &MicrosoftProvider::serviceAuthorized);
    auto scopes = serviceScopes(QStringLiteral("email"));
    if (legacy) scopes.removeAll(QStringLiteral("User.Read"));
    auto body = tokenBody(); body.insert(QStringLiteral("scope"), scopes.join(QLatin1Char(' ')));
    body.insert(QStringLiteral("refresh_token"), QStringLiteral("rotated-service-refresh"));
    network.responses.enqueue({200, json(body)}); network.responses.enqueue({200, userInfo()});
    network.responses.enqueue({200, probeBody(QStringLiteral("email"))});
    provider.checkService(QStringLiteral("email"), account(), scopes, credential());
    QTRY_COMPARE(authorized.size(), 1);
    QCOMPARE(network.requests.front().request.url().host(), QStringLiteral("login.microsoftonline.com"));
    QVERIFY(network.requests.front().request.url().path().startsWith(QStringLiteral("/") + tenant + QStringLiteral("/")));
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    const QUrlQuery form(QString::fromLatin1(network.requests.first().body));
    QCOMPARE(form.queryItemValue(QStringLiteral("scope")), scopes.join(QLatin1Char(' ')) + QStringLiteral(" offline_access"));
    QCOMPARE(result.grantedScopes, scopes);
    QCOMPARE(result.credential.refreshToken, QByteArray("rotated-service-refresh"));
    QCOMPARE(result.credential.issuer, issuer());
    QCOMPARE(result.mailAccessToken, QByteArray("synthetic-access"));
    QVERIFY(result.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QVERIFY(!Accounts::serializeCredential(result.credential).contains("synthetic-access"));
    QCOMPARE(result.details.authorizedOperations, (QStringList{QStringLiteral("read"),
        QStringLiteral("send"), QStringLiteral("write")}));
  }

  void initialFlow_data() {
    QTest::addColumn<QString>("tenantId"); QTest::addColumn<bool>("scopePresent");
    QTest::newRow("work-school") << tenant << true;
    QTest::newRow("personal") << personalTenant << true;
    QTest::newRow("documented-omitted-scope") << tenant << false;
  }
  void initialFlow() {
    QFETCH(QString, tenantId); QFETCH(bool, scopePresent);
    FakeNetwork network;
    MicrosoftProvider provider(&network, options());
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated);
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    provider.begin();
    QCOMPARE(browser.size(), 1); QCOMPARE(network.requests.size(), 0);
    const auto url = browser.front().front().toUrl();
    QCOMPARE(url.adjusted(QUrl::RemoveQuery), QUrl(QStringLiteral("https://login.microsoftonline.com/common/oauth2/v2.0/authorize")));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope")), QStringLiteral("openid profile email offline_access"));
    QCOMPARE(query.queryItemValue(QStringLiteral("response_type")), QStringLiteral("code"));
    QCOMPARE(query.queryItemValue(QStringLiteral("response_mode")), QStringLiteral("query"));
    QCOMPARE(query.queryItemValue(QStringLiteral("prompt")), QStringLiteral("select_account"));
    QCOMPARE(query.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri")));
    QCOMPARE(redirect.host(), QStringLiteral("localhost"));
    QCOMPARE(redirect.path(), QStringLiteral("/hyprshelld/microsoft"));
    const auto nonce = query.queryItemValue(QStringLiteral("nonce"));
    QVERIFY(nonce.size() >= 43); QVERIFY(query.queryItemValue(QStringLiteral("state")) != nonce);
    auto body = tokenBody(key_.sign(claims(nonce, tenantId)), true);
    if (!scopePresent) body.remove(QStringLiteral("scope"));
    network.responses.enqueue({200, json(body)});
    network.responses.enqueue({200, key_.jwks(), "public, max-age=3600"});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(accepted.size(), 1); QCOMPARE(failed.size(), 0); QCOMPARE(network.requests.size(), 2);
    QCOMPARE(accepted.front()[0].toString(), subject); QCOMPARE(accepted.front()[1].toString(), email);
    QCOMPARE(accepted.front()[2].toBool(), false);
    QCOMPARE(accepted.front()[3].toStringList(), account().grantedScopes);
    const auto saved = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(saved.providerId, QStringLiteral("microsoft")); QCOMPARE(saved.refreshToken, QByteArray("synthetic-refresh"));
    QCOMPARE(saved.oidcNonce, nonce); QCOMPARE(saved.issuer, issuer(tenantId));
    QVERIFY(saved.password.isEmpty()); QVERIFY(saved.dpopKey.isEmpty()); QVERIFY(saved.nonce.isEmpty());
    const QUrlQuery form(QString::fromLatin1(network.requests[0].body));
    QVERIFY(!form.hasQueryItem(QStringLiteral("client_secret")));
    QCOMPARE(form.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded), QStringLiteral("synthetic/code"));
    QCOMPARE(QString::fromLatin1(Crypto::pkceChallenge(form.queryItemValue(QStringLiteral("code_verifier")).toLatin1())),
             query.queryItemValue(QStringLiteral("code_challenge")));
    QCOMPARE(form.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded), redirect.toString());
    QCOMPARE(network.requests[0].request.url(), QUrl(QStringLiteral("https://login.microsoftonline.com/common/oauth2/v2.0/token")));
    QCOMPARE(network.requests[1].request.url(), QUrl(QStringLiteral("https://login.microsoftonline.com/common/discovery/v2.0/keys")));
    for (const auto &request : network.requests) {
      QCOMPARE(request.request.url().scheme(), QStringLiteral("https"));
      QCOMPARE(request.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt(), int(QNetworkRequest::Manual));
      QVERIFY(!request.request.hasRawHeader("Authorization")); QVERIFY(!request.request.hasRawHeader("DPoP"));
    }
  }

  void refreshRotationAndTenantBinding_data() {
    QTest::addColumn<bool>("rotate"); QTest::addColumn<bool>("withId");
    QTest::newRow("rotate-userinfo") << true << false;
    QTest::newRow("retain-userinfo") << false << false;
    QTest::newRow("rotate-id-token") << true << true;
  }
  void refreshRotationAndTenantBinding() {
    QFETCH(bool, rotate); QFETCH(bool, withId);
    FakeNetwork network;
    auto body = tokenBody(withId ? key_.sign(claims()) : QByteArray{});
    body.remove(QStringLiteral("scope"));
    if (rotate) body.insert(QStringLiteral("refresh_token"), QStringLiteral("rotated-refresh"));
    network.responses.enqueue({200, json(body)});
    network.responses.enqueue({200, withId ? key_.jwks() : userInfo()});
    MicrosoftProvider provider(&network, options());
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated);
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    const auto original = credential();
    provider.check(account(), original);
    QTRY_COMPARE(accepted.size(), 1); QCOMPARE(browser.size(), 0); QCOMPARE(network.requests.size(), 2);
    QCOMPARE(network.requests[0].request.url(), QUrl(QStringLiteral("https://login.microsoftonline.com/%1/oauth2/v2.0/token").arg(tenant)));
    const QUrlQuery form(QString::fromLatin1(network.requests[0].body));
    QCOMPARE(form.queryItemValue(QStringLiteral("scope")), QStringLiteral("openid profile email offline_access"));
    QCOMPARE(form.queryItemValue(QStringLiteral("grant_type")), QStringLiteral("refresh_token"));
    QVERIFY(!form.hasQueryItem(QStringLiteral("client_secret")));
    if (!withId) {
      QCOMPARE(network.requests[1].request.url(), QUrl(QStringLiteral("https://graph.microsoft.com/oidc/userinfo")));
      QCOMPARE(network.requests[1].request.rawHeader("Authorization"), QByteArray("Bearer synthetic-access"));
    }
    const auto saved = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(saved.refreshToken, rotate ? QByteArray("rotated-refresh") : original.refreshToken);
    QCOMPARE(saved.oidcNonce, original.oidcNonce); QCOMPARE(saved.issuer, original.issuer);
    QVERIFY(saved.dpopKey.isEmpty()); QVERIFY(saved.nonce.isEmpty());
  }

  void invalidInitialGrant_data() {
    QTest::addColumn<QByteArray>("missing");
    for (const auto *field : {"refresh_token", "id_token", "access_token", "nonce"}) QTest::newRow(field) << QByteArray(field);
  }
  void invalidInitialGrant() {
    QFETCH(QByteArray, missing);
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated); QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    provider.begin(); QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    auto body = tokenBody(key_.sign(claims(missing == "nonce" ? QString{} : QUrlQuery(url).queryItemValue(QStringLiteral("nonce")))), true);
    body.remove(QString::fromLatin1(missing));
    network.responses.enqueue({200, json(body)});
    if (missing == "nonce") network.responses.enqueue({200, key_.jwks()});
    QTcpSocket callback; sendCallback(callback, url);
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(failed.front().front().toString(), QStringLiteral("invalid-response"));
    QCOMPARE(accepted.size(), 0); QVERIFY(!provider.busy());
  }

  void rejectedResponses_data() {
    QTest::addColumn<QByteArray>("kind"); QTest::addColumn<QString>("failure");
    for (const auto *kind : {"duplicate-token", "duplicate-userinfo", "non-ascii-token", "null-email", "bad-name", "line-separator", "oversized", "invalid-utf8", "bad-id", "wrong-tenant", "wrong-sub", "wrong-nonce"})
      QTest::newRow(kind) << QByteArray(kind) << QStringLiteral("invalid-response");
    QTest::newRow("userinfo-sub") << QByteArray("userinfo-sub") << QStringLiteral("identity-mismatch");
    QTest::newRow("broad-scope") << QByteArray("scope") << QStringLiteral("insufficient-scope");
    QTest::newRow("null-scope") << QByteArray("null-scope") << QStringLiteral("insufficient-scope");
    QTest::newRow("redirect") << QByteArray("redirect") << QStringLiteral("unsafe-endpoint");
    QTest::newRow("offline") << QByteArray("offline") << QStringLiteral("network");
    QTest::newRow("tls") << QByteArray("tls") << QStringLiteral("tls");
    QTest::newRow("server") << QByteArray("server") << QStringLiteral("server-unavailable");
    QTest::newRow("revoked") << QByteArray("invalid_grant") << QStringLiteral("credentials-rejected");
    QTest::newRow("policy") << QByteArray("unauthorized_client") << QStringLiteral("microsoft-policy-blocked");
    QTest::newRow("conditional-access") << QByteArray("conditional-access") << QStringLiteral("microsoft-policy-blocked");
    QTest::newRow("mfa") << QByteArray("interaction_required") << QStringLiteral("microsoft-interaction-required");
    QTest::newRow("mfa-required-code") << QByteArray("mfa-code") << QStringLiteral("microsoft-interaction-required");
    QTest::newRow("consent-required-code") << QByteArray("consent-code") << QStringLiteral("microsoft-interaction-required");
    QTest::newRow("registration") << QByteArray("invalid_client") << QStringLiteral("provider-unavailable");
  }
  void rejectedResponses() {
    QFETCH(QByteArray, kind); QFETCH(QString, failure);
    FakeNetwork network;
    auto body = tokenBody(); Response response;
    bool keys = false; bool info = false;
    QByteArray infoBody = userInfo();
    if (kind == "scope") body.insert(QStringLiteral("scope"), QStringLiteral("openid profile email User.Read"));
    if (kind == "null-scope") body.insert(QStringLiteral("scope"), QJsonValue::Null);
    if (kind == "non-ascii-token") body.insert(QStringLiteral("access_token"), QString::fromUtf8("token\xC4\x80"));
    if (kind == "bad-id" || kind == "wrong-tenant" || kind == "wrong-sub" || kind == "wrong-nonce") {
      auto id = claims();
      if (kind == "wrong-tenant") id = claims({}, personalTenant);
      if (kind == "wrong-sub") id.insert(QStringLiteral("sub"), QStringLiteral("other"));
      if (kind == "wrong-nonce") id.insert(QStringLiteral("nonce"), QStringLiteral("wrong"));
      body.insert(QStringLiteral("id_token"), kind == "bad-id" ? QStringLiteral("invalid.jwt.value") : QString::fromLatin1(key_.sign(id)));
      keys = true;
    }
    if (kind == "duplicate-userinfo") { info = true; infoBody = "{\"sub\":\"other\",\"sub\":\"synthetic-subject\"}"; }
    if (kind == "userinfo-sub") { info = true; infoBody = userInfo(QStringLiteral("other")); }
    if (kind == "null-email") { info = true; infoBody = json({{QStringLiteral("sub"), subject}, {QStringLiteral("email"), QJsonValue::Null}}); }
    if (kind == "bad-name") { info = true; infoBody = json({{QStringLiteral("sub"), subject}, {QStringLiteral("name"), QStringLiteral("unsafe\nname")}}); }
    if (kind == "line-separator") { info = true; infoBody = json({{QStringLiteral("sub"), subject}, {QStringLiteral("name"), QStringLiteral("unsafe\u2028name")}}); }
    if (kind == "invalid_grant" || kind == "unauthorized_client" || kind == "interaction_required" || kind == "invalid_client" || kind == "conditional-access" || kind == "mfa-code" || kind == "consent-code") {
      response.status = 400; response.error = QNetworkReply::ContentAccessDenied;
      body = {{QStringLiteral("error"), QString::fromLatin1(kind)}, {QStringLiteral("error_description"), QStringLiteral("PRIVATE DESCRIPTION")}};
      if (kind == "conditional-access") { body.insert(QStringLiteral("error"), QStringLiteral("invalid_grant")); body.insert(QStringLiteral("error_codes"), QJsonArray{53003}); }
      if (kind == "mfa-code" || kind == "consent-code") { body.insert(QStringLiteral("error"), QStringLiteral("invalid_grant")); body.insert(QStringLiteral("error_codes"), QJsonArray{kind == "mfa-code" ? 50076 : 65001}); }
    }
    if (kind == "redirect") { response.status = 302; response.redirect = QUrl(QStringLiteral("https://evil.example")); }
    if (kind == "offline") { response.status = 0; response.error = QNetworkReply::HostNotFoundError; response.contentType = "text/html"; }
    if (kind == "server") { response.status = 503; response.contentType = "text/html"; }
    if (kind == "tls") response.error = QNetworkReply::SslHandshakeFailedError;
    response.body = json(body);
    if (kind == "duplicate-token") response.body.insert(1, "\"access_token\":\"substituted\",");
    if (kind == "invalid-utf8") response.body.replace("synthetic-access", QByteArray("bad\xC0\xAF"));
    if (kind == "oversized") response.body = QByteArray(128 * 1024 + 1, 'x');
    network.responses.enqueue(response);
    if (keys) network.responses.enqueue({200, key_.jwks()});
    if (info) network.responses.enqueue({200, infoBody});
    MicrosoftProvider provider(&network, options());
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated); QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(failed.front().front().toString(), failure);
    QCOMPARE(accepted.size(), 0); QVERIFY(!provider.busy()); QVERIFY(network.responses.isEmpty());
  }

  void registrationAndCredentialBinding() {
    FakeNetwork network; MicrosoftProvider missing(&network, {});
    QSignalSpy unavailable(&missing, &MicrosoftProvider::failed); missing.begin();
    QCOMPARE(unavailable.size(), 1); QVERIFY(!missing.configured());
    MicrosoftProvider provider(&network, options()); QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    auto foreign = account(); foreign.clientId = QStringLiteral("11111111-2222-4333-8444-555555555555");
    provider.check(foreign, credential()); QCOMPARE(failed.size(), 1);
    QCOMPARE(failed.back().front().toString(), QStringLiteral("provider-unavailable"));
    auto bad = credential(); bad.issuer = issuer(personalTenant);
    provider.check(account(), bad); QCOMPARE(failed.size(), 2);
    QCOMPARE(failed.back().front().toString(), QStringLiteral("invalid-credentials"));
    bad = credential(); bad.dpopKey = "google-key";
    provider.check(account(), bad); QCOMPARE(failed.size(), 3);
    QCOMPARE(network.requests.size(), 0);
  }

  void rateLimitFailsClosedWithoutAutomaticRetry() {
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated);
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

  void cancellationTimeoutAndStaleCallback() {
    FakeNetwork network; auto quick = options(); quick.requestTimeoutMs = 20;
    MicrosoftProvider provider(&network, quick);
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated); QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    QSignalSpy browser(&provider, &MicrosoftProvider::authorizationRequired);
    network.responses.enqueue({200, {}, {}, QNetworkReply::NoError, {}, true});
    provider.check(account(), credential()); provider.cancel(); QTest::qWait(30);
    QCOMPARE(failed.size(), 0); QCOMPARE(accepted.size(), 0); QVERIFY(!provider.busy());
    network.responses.enqueue({200, {}, {}, QNetworkReply::NoError, {}, true});
    provider.check(account(), credential()); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.back().front().toString(), QStringLiteral("timed-out"));
    provider.begin(); QCOMPARE(browser.size(), 1);
    const auto old = browser.front().front().toUrl(); provider.cancel(); provider.begin(); QCOMPARE(browser.size(), 2);
    const auto current = browser.back().front().toUrl();
    QTcpSocket stale; sendCallback(stale, current, "state=" + QUrl::toPercentEncoding(QUrlQuery(old).queryItemValue(QStringLiteral("state"))) + "&code=stale");
    QTRY_COMPARE(stale.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(network.requests.size(), 2); QVERIFY(provider.busy()); provider.cancel();
  }

  void keyCacheRotationAndBoundedRefetch() {
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated); QSignalSpy failed(&provider, &MicrosoftProvider::failed);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims())))});
    network.responses.enqueue({200, key_.jwks(), "max-age=3600"});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 1); QCOMPARE(network.requests.size(), 2);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims())))});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 2); QCOMPARE(network.requests.size(), 3);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(), QStringLiteral("key-two"))))});
    network.responses.enqueue({200, key_.jwks(QStringLiteral("key-two")), "no-cache"});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 3); QCOMPARE(network.requests.size(), 5);
    network.responses.enqueue({200, json(tokenBody(key_.sign(claims(), QStringLiteral("missing"))))});
    network.responses.enqueue({200, key_.jwks(), "max-age=3600"});
    provider.check(account(), credential()); QTRY_COMPARE(failed.size(), 1); QCOMPARE(network.requests.size(), 7);
  }

  void metadataIsOptionalAndNotVerifiedEmail() {
    FakeNetwork network; MicrosoftProvider provider(&network, options());
    QSignalSpy accepted(&provider, &MicrosoftProvider::authenticated);
    network.responses.enqueue({200, json(tokenBody())});
    network.responses.enqueue({200, json({{QStringLiteral("sub"), subject}, {QStringLiteral("name"), QString{}}, {QStringLiteral("email"), QString{}}})});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(accepted.back()[1].toString(), subject); QCOMPARE(accepted.back()[2].toBool(), false);
    auto id = claims(); id.remove(QStringLiteral("email"));
    network.responses.enqueue({200, json(tokenBody(key_.sign(id)))}); network.responses.enqueue({200, key_.jwks()});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 2);
    QCOMPARE(accepted.back()[1].toString(), QStringLiteral("Synthetic User")); QCOMPARE(accepted.back()[2].toBool(), false);
  }
private:
  SigningKey key_;
};

QTEST_GUILESS_MAIN(MicrosoftProviderTest)
#include "microsoft_provider_test.moc"
