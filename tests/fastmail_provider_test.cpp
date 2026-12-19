#include "accountsd/fastmail_provider.h"
#include "accountsd/oauth_crypto.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTest>
#include <QUrlQuery>

#include <cstring>

using HyprShelld::FastmailProvider;
namespace Accounts = HyprShelld::Accounts;
Q_DECLARE_METATYPE(Accounts::Credential)

namespace {
const QString clientId = QStringLiteral("synthetic-native-client");
const QString contacts = QStringLiteral("urn:ietf:params:jmap:contacts");
const QString core = QStringLiteral("urn:ietf:params:jmap:core");
const QString origin = QStringLiteral("https://api.fastmail.com");
const QString identity = QStringLiteral("u_synthetic-account");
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
    if (response.error != NoError) setError(response.error, QStringLiteral("PRIVATE synthetic diagnostic"));
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    if (!response.stalled)
      QTimer::singleShot(0, this, [this] {
        if (isFinished()) return;
        ready_ = true; emit readyRead();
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

FastmailProvider::Options options() { return {clientId, 1000, 5000}; }
QJsonObject tokens() {
  return {{QStringLiteral("access_token"), QStringLiteral("synthetic-access")},
          {QStringLiteral("refresh_token"), QStringLiteral("synthetic-new-refresh")},
          {QStringLiteral("token_type"), QStringLiteral("bearer")},
          {QStringLiteral("expires_in"), 3600}, {QStringLiteral("scope"), core}};
}
QJsonObject personal(const QString &name = QStringLiteral("Synthetic Account")) {
  return {{QStringLiteral("name"), name}, {QStringLiteral("isPersonal"), true},
          {QStringLiteral("isReadOnly"), false}, {QStringLiteral("accountCapabilities"), QJsonObject{}}};
}
QJsonObject session() {
  return {{QStringLiteral("capabilities"), QJsonObject{{core, QJsonObject{}}}},
          {QStringLiteral("accounts"), QJsonObject{{identity, personal()}}},
          {QStringLiteral("primaryAccounts"), QJsonObject{}},
          {QStringLiteral("username"), QStringLiteral("mutable@example.test")},
          {QStringLiteral("apiUrl"), QStringLiteral("https://never-contact.example.test/mail")}};
}
QJsonObject contactsSession(bool readOnly = false) {
  auto data = session();
  auto entry = personal();
  entry["isReadOnly"] = readOnly;
  entry["accountCapabilities"] = QJsonObject{{contacts, QJsonObject{
      {"maxAddressBooksPerCard", QJsonValue::Null}, {"mayCreateAddressBook", !readOnly}}}};
  data["accounts"] = QJsonObject{{identity, entry}};
  data["capabilities"] = QJsonObject{{core, QJsonObject{}}, {contacts, QJsonObject{}}};
  return data;
}

Accounts::ResolvedAccount account() {
  Accounts::ResolvedAccount value;
  value.providerId = QStringLiteral("fastmail"); value.server = origin; value.identity = identity;
  value.clientId = clientId; value.grantedScopes = {core}; value.displayName = QStringLiteral("Old label");
  return value;
}
Accounts::Credential credential() {
  Accounts::Credential value;
  value.providerId = QStringLiteral("fastmail"); value.refreshToken = "synthetic-old-refresh"; value.issuer = origin;
  return value;
}
void callback(QTcpSocket &socket, const QUrl &authorization, bool wrongState = false) {
  const QUrlQuery query(authorization);
  const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
  socket.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
  QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
  socket.write("GET " + redirect.path().toLatin1() + "?state=" +
      (wrongState ? QByteArray("wrong") : QUrl::toPercentEncoding(query.queryItemValue(QStringLiteral("state")))) +
      "&code=synthetic%2Fcode HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(redirect.port()) + "\r\n\r\n");
}
} // namespace

class FastmailProviderTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() {
    qRegisterMetaType<Accounts::Credential>();
    qRegisterMetaType<Accounts::RegisteredServiceAuthorization>();
  }

  void contactsGrantAndRenewalAreIndependent() {
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy browser(&provider, &FastmailProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &FastmailProvider::serviceAuthorized);
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    provider.beginService("contacts", identity);
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    QCOMPARE(QUrlQuery(url).queryItemValue("scope", QUrl::FullyDecoded), core + " " + contacts);
    auto token = tokens();
    token["scope"] = contacts + " " + core;
    network.responses.enqueue({200, json(token)});
    network.responses.enqueue({200, json(contactsSession())});
    QTcpSocket socket;
    callback(socket, url);
    QTRY_COMPARE(authorized.size(), 1);
    auto grant = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.first().first());
    QCOMPARE(grant.serviceKind, "contacts");
    QCOMPARE(grant.adapter, "fastmail-jmap-contacts");
    QCOMPARE(grant.details.authorizedOperations, (QStringList{"read", "write"}));
    QCOMPARE(grant.grantedScopes, (QStringList{core, contacts}));
    QCOMPARE(grant.identity, identity);
    QCOMPARE(grant.mailAccessToken, "synthetic-access");
    QVERIFY(grant.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QVERIFY(!Accounts::serializeCredential(grant.credential).contains("synthetic-access"));
    auto scoped = account();
    scoped.grantedScopes = grant.grantedScopes;
    token["refresh_token"] = "rotated-test-refresh";
    token["access_token"] = "renewed-test-access";
    network.responses.enqueue({200, json(token)});
    network.responses.enqueue({200, json(contactsSession(true))});
    provider.checkService(scoped, grant.credential, "contacts");
    QTRY_COMPARE(authorized.size(), 2);
    const auto renewed = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.last().first());
    QCOMPARE(renewed.mailAccessToken, "renewed-test-access");
    QCOMPARE(renewed.credential.refreshToken, "rotated-test-refresh");
    QCOMPARE(renewed.details.authorizedOperations, QStringList{"read"});
    QCOMPARE(accepted.size(), 0);
  }

  void contactsRejectsWrongGrantAndSession() {
    for (const auto &kind : {"mail", "extra", "missing", "account", "capability", "identity", "duplicate"}) {
      FakeNetwork network; FastmailProvider provider(&network, options());
      QSignalSpy failed(&provider, &FastmailProvider::failed);
      QSignalSpy authorized(&provider, &FastmailProvider::serviceAuthorized);
      auto record = account();
      record.grantedScopes = {core, contacts};
      auto token = tokens();
      token["scope"] = core + " " + contacts;
      auto data = contactsSession();
      const QString problem(kind);
      if (problem == "mail")
        record.grantedScopes = {core, "urn:ietf:params:jmap:mail", "urn:ietf:params:jmap:submission"};
      if (problem == "extra") token["scope"] = core + " " + contacts + " urn:ietf:params:jmap:mail";
      if (problem == "duplicate") token["scope"] = core + " " + core;
      if (problem == "missing") data["capabilities"] = QJsonObject{{core, QJsonObject{}}};
      if (problem == "account") data["accounts"] = session().value("accounts");
      if (problem == "identity") record.identity = "other-user";
      if (problem == "capability") {
        auto entry = personal();
        entry["accountCapabilities"] = QJsonObject{{contacts, QJsonObject{{"maxAddressBooksPerCard", 0},
                                                                           {"mayCreateAddressBook", true}}}};
        data["accounts"] = QJsonObject{{identity, entry}};
      }
      network.responses.enqueue({200, json(token)});
      network.responses.enqueue({200, json(data)});
      provider.checkService(record, credential(), "contacts");
      QTRY_COMPARE(failed.size(), 1);
      QCOMPARE(authorized.size(), 0);
      if (problem == "mail") QVERIFY(network.requests.isEmpty());
    }
  }

  void emailAuthorizationRequiresExactScopesAndCapabilities() {
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy browser(&provider, &FastmailProvider::authorizationRequired);
    QSignalSpy authorized(&provider, &FastmailProvider::serviceAuthorized);
    QSignalSpy identityOnly(&provider, &FastmailProvider::authenticated);
    provider.beginService(QStringLiteral("email"), identity);
    QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded),
             QStringLiteral("urn:ietf:params:jmap:core urn:ietf:params:jmap:mail urn:ietf:params:jmap:submission"));
    auto token = tokens(); token[QStringLiteral("scope")] = query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded);
    auto data = session();
    auto capabilities = data.value(QStringLiteral("capabilities")).toObject();
    capabilities.insert(QStringLiteral("urn:ietf:params:jmap:mail"), QJsonObject{});
    capabilities.insert(QStringLiteral("urn:ietf:params:jmap:submission"), QJsonObject{});
    data[QStringLiteral("capabilities")] = capabilities;
    auto records = data.value(QStringLiteral("accounts")).toObject();
    auto entry = records.value(identity).toObject();
    entry[QStringLiteral("accountCapabilities")] = capabilities;
    records[identity] = entry; data[QStringLiteral("accounts")] = records;
    network.responses.enqueue({200, json(token)}); network.responses.enqueue({200, json(data)});
    QTcpSocket socket; callback(socket, url);
    QTRY_COMPARE(authorized.size(), 1); QCOMPARE(identityOnly.size(), 0);
    const auto result = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.front().front());
    QCOMPARE(result.providerId, QStringLiteral("fastmail")); QCOMPARE(result.identity, identity);
    QCOMPARE(result.serviceKind, QStringLiteral("email")); QCOMPARE(result.adapter, QStringLiteral("fastmail-jmap-mail"));
    QCOMPARE(result.details.resourceId, identity);
    QCOMPARE(result.details.authorizedOperations,
             (QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")}));
    QCOMPARE(result.credential.refreshToken, QByteArray("synthetic-new-refresh"));
    QVERIFY(result.mailAccessToken.isEmpty());
    auto scoped = account();
    scoped.grantedScopes = result.grantedScopes;
    network.responses.enqueue({200, json(token)}); network.responses.enqueue({200, json(data)});
    provider.checkService(scoped, credential(), QStringLiteral("email"));
    QTRY_COMPARE(authorized.size(), 2);
    const auto refreshed = qvariant_cast<Accounts::RegisteredServiceAuthorization>(authorized.last().front());
    QCOMPARE(refreshed.mailAccessToken, QByteArray("synthetic-access"));
    QVERIFY(refreshed.mailAccessExpiresAtUnixMs > QDateTime::currentMSecsSinceEpoch());
    QVERIFY(!Accounts::serializeCredential(refreshed.credential).contains("synthetic-access"));
  }

  void emailAuthorizationRejectsPartialCapabilityAndWrongIdentity() {
    for (const auto &kind : {QStringLiteral("scope"), QStringLiteral("top"),
                             QStringLiteral("account"), QStringLiteral("readonly"), QStringLiteral("identity")}) {
      FakeNetwork network; FastmailProvider provider(&network, options());
      QSignalSpy failed(&provider, &FastmailProvider::failed);
      QSignalSpy authorized(&provider, &FastmailProvider::serviceAuthorized);
      auto accountRecord = account();
      accountRecord.grantedScopes = {QStringLiteral("urn:ietf:params:jmap:core"),
          QStringLiteral("urn:ietf:params:jmap:mail"), QStringLiteral("urn:ietf:params:jmap:submission")};
      auto token = tokens(); token[QStringLiteral("scope")] = kind == QStringLiteral("scope")
          ? QStringLiteral("urn:ietf:params:jmap:core urn:ietf:params:jmap:mail")
          : QStringLiteral("urn:ietf:params:jmap:core urn:ietf:params:jmap:mail urn:ietf:params:jmap:submission");
      auto data = session(); auto capabilities = data.value(QStringLiteral("capabilities")).toObject();
      capabilities[QStringLiteral("urn:ietf:params:jmap:mail")] = QJsonObject{};
      if (kind != QStringLiteral("top")) capabilities[QStringLiteral("urn:ietf:params:jmap:submission")] = QJsonObject{};
      data[QStringLiteral("capabilities")] = capabilities;
      auto records = data.value(QStringLiteral("accounts")).toObject(); auto entry = records.value(identity).toObject();
      auto perAccount = capabilities;
      if (kind == QStringLiteral("account")) perAccount.remove(QStringLiteral("urn:ietf:params:jmap:submission"));
      entry[QStringLiteral("accountCapabilities")] = perAccount;
      if (kind == QStringLiteral("readonly")) entry[QStringLiteral("isReadOnly")] = true;
      records[identity] = entry; data[QStringLiteral("accounts")] = records;
      if (kind == QStringLiteral("identity")) accountRecord.identity = QStringLiteral("different-personal-account");
      network.responses.enqueue({200, json(token)}); network.responses.enqueue({200, json(data)});
      provider.checkService(accountRecord, credential(), QStringLiteral("email"));
      QTRY_COMPARE(failed.size(), 1); QCOMPARE(authorized.size(), 0);
      QCOMPARE(failed.front().front().toString(), kind == QStringLiteral("identity")
          ? QStringLiteral("identity-mismatch") : QStringLiteral("insufficient-scope"));
    }
  }

  void completeNativeFlowHasOnlyCoreAndSession() {
    FakeNetwork network;
    FastmailProvider provider(&network, options());
    QSignalSpy browser(&provider, &FastmailProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    QSignalSpy failed(&provider, &FastmailProvider::failed);
    QVERIFY(provider.configured()); provider.begin();
    QCOMPARE(browser.size(), 1); QCOMPARE(network.requests.size(), 0); QVERIFY(provider.busy());
    const auto url = browser.front().front().toUrl();
    QCOMPARE(url.adjusted(QUrl::RemoveQuery), QUrl(origin + QStringLiteral("/oauth/authorize")));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItems().size(), 7);
    QCOMPARE(query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded), core);
    QCOMPARE(query.queryItemValue(QStringLiteral("client_id"), QUrl::FullyDecoded), clientId);
    QCOMPARE(query.queryItemValue(QStringLiteral("response_type")), QStringLiteral("code"));
    QCOMPARE(query.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
    QCOMPARE(redirect.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(redirect.path(), QStringLiteral("/hyprshelld/fastmail")); QVERIFY(redirect.port() > 0);
    network.responses.enqueue({200, json(tokens())}); network.responses.enqueue({200, json(session())});
    QTcpSocket wrong; callback(wrong, url, true);
    QTRY_COMPARE(wrong.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(network.requests.size(), 0); QCOMPARE(accepted.size(), 0);
    QTcpSocket good; callback(good, url);
    QTRY_COMPARE(accepted.size(), 1); QCOMPARE(failed.size(), 0); QVERIFY(!provider.busy());
    QCOMPARE(accepted.front()[0].toString(), identity);
    QCOMPARE(accepted.front()[1].toString(), QStringLiteral("Synthetic Account"));
    QCOMPARE(accepted.front()[2].toBool(), false); QCOMPARE(accepted.front()[3].toStringList(), QStringList{core});
    const auto saved = qvariant_cast<Accounts::Credential>(accepted.front()[4]);
    QCOMPARE(saved.providerId, QStringLiteral("fastmail")); QCOMPARE(saved.issuer, origin);
    QCOMPARE(saved.refreshToken, QByteArray("synthetic-new-refresh"));
    QVERIFY(saved.password.isEmpty() && saved.loginName.isEmpty() && saved.dpopKey.isEmpty() && saved.nonce.isEmpty() && saved.oidcNonce.isEmpty());
    QCOMPARE(network.requests.size(), 2);
    const auto &exchange = network.requests[0];
    QCOMPARE(exchange.operation, QNetworkAccessManager::PostOperation);
    QCOMPARE(exchange.request.url(), QUrl(origin + QStringLiteral("/oauth/refresh")));
    const QUrlQuery payload(QString::fromUtf8(exchange.body));
    QCOMPARE(payload.queryItems().size(), 5);
    QCOMPARE(payload.queryItemValue(QStringLiteral("grant_type")), QStringLiteral("authorization_code"));
    QCOMPARE(payload.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded), QStringLiteral("synthetic/code"));
    QCOMPARE(payload.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded), redirect.toString());
    QCOMPARE(HyprShelld::OAuthCrypto::pkceChallenge(payload.queryItemValue(QStringLiteral("code_verifier")).toLatin1()),
             query.queryItemValue(QStringLiteral("code_challenge")).toLatin1());
    const auto &check = network.requests[1];
    QCOMPARE(check.operation, QNetworkAccessManager::GetOperation);
    QCOMPARE(check.request.url(), QUrl(origin + QStringLiteral("/jmap/session")));
    QCOMPARE(check.request.rawHeader("Authorization"), QByteArray("Bearer synthetic-access"));
    for (const auto &request : network.requests) {
      QCOMPARE(request.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), int(QNetworkRequest::ManualRedirectPolicy));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt(), int(QNetworkRequest::Manual));
      QCOMPARE(request.request.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool(), false);
      QCOMPARE(request.request.rawHeader("Cache-Control"), QByteArray("no-store"));
    }
  }

  void refreshKeepsIdentityNotLabel_data() {
    QTest::addColumn<bool>("blank"); QTest::newRow("renamed") << false; QTest::newRow("empty-label") << true;
  }

  void registrationSymbolsSurviveFormEncoding() {
    FakeNetwork network; auto settings = options();
    settings.clientId = QStringLiteral("synthetic+&=%2B%id");
    FastmailProvider provider(&network, settings);
    QSignalSpy browser(&provider, &FastmailProvider::authorizationRequired);
    QVERIFY(provider.configured()); provider.begin(); QCOMPARE(browser.size(), 1);
    const auto url = browser.front().front().toUrl();
    QHash<QByteArray, QByteArray> fields;
    for (const auto &field : url.query(QUrl::FullyEncoded).toLatin1().split('&')) {
      const auto equal = field.indexOf('='); QVERIFY(equal > 0);
      auto bytes = field.mid(equal + 1); bytes.replace('+', ' ');
      fields.insert(field.left(equal), QByteArray::fromPercentEncoding(bytes));
    }
    QCOMPARE(fields.size(), 7);
    QCOMPARE(fields.value("client_id"), settings.clientId.toLatin1());
    QCOMPARE(fields.value("scope"), core.toLatin1());
    network.responses.enqueue({200, json(tokens())}); network.responses.enqueue({200, json(session())});
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    QTcpSocket good; callback(good, url); QTRY_COMPARE(accepted.size(), 1);
    auto postId = network.requests.front().body.split('&').front().mid(10); postId.replace('+', ' ');
    QCOMPARE(QByteArray::fromPercentEncoding(postId), settings.clientId.toLatin1());
  }
  void refreshKeepsIdentityNotLabel() {
    QFETCH(bool, blank);
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    auto data = session();
    auto records = data.value(QStringLiteral("accounts")).toObject();
    records.insert(identity, personal(blank ? QString{} : QStringLiteral("Renamed account")));
    auto shared = personal(); shared.insert(QStringLiteral("isPersonal"), false);
    records.insert(QStringLiteral("a-shared"), shared); data.insert(QStringLiteral("accounts"), records);
    data.insert(QStringLiteral("username"), QStringLiteral("renamed@example.test"));
    network.responses.enqueue({200, json(tokens())}); network.responses.enqueue({200, json(data)});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(accepted.front()[0].toString(), identity);
    QCOMPARE(accepted.front()[1].toString(), blank ? identity : QStringLiteral("Renamed account"));
    QCOMPARE(qvariant_cast<Accounts::Credential>(accepted.front()[4]).refreshToken, QByteArray("synthetic-new-refresh"));
    QCOMPARE(network.requests.size(), 2);
    const QUrlQuery body(QString::fromUtf8(network.requests.front().body));
    QCOMPARE(body.queryItems().size(), 3);
    QCOMPARE(body.queryItemValue(QStringLiteral("refresh_token")), QStringLiteral("synthetic-old-refresh"));
    QCOMPARE(body.queryItemValue(QStringLiteral("grant_type")), QStringLiteral("refresh_token"));
  }

  void invalidToken_data() {
    QTest::addColumn<QString>("kind");
    for (const auto *kind : {"missing-refresh", "same-refresh", "blank-refresh", "unicode-refresh", "missing-access",
                             "bad-type", "bad-expiry", "fractional-expiry", "too-long-expiry", "missing-scope", "mail-scope"})
      QTest::newRow(kind) << QString::fromLatin1(kind);
  }
  void invalidToken() {
    QFETCH(QString, kind);
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy failed(&provider, &FastmailProvider::failed); QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    auto body = tokens();
    if (kind == "missing-refresh") body.remove(QStringLiteral("refresh_token"));
    if (kind == "same-refresh") body.insert(QStringLiteral("refresh_token"), QStringLiteral("synthetic-old-refresh"));
    if (kind == "blank-refresh") body.insert(QStringLiteral("refresh_token"), QStringLiteral(""));
    if (kind == "unicode-refresh") body.insert(QStringLiteral("refresh_token"), QString::fromUtf8("private-€"));
    if (kind == "missing-access") body.remove(QStringLiteral("access_token"));
    if (kind == "bad-type") body.insert(QStringLiteral("token_type"), QStringLiteral("DPoP"));
    if (kind == "bad-expiry") body.insert(QStringLiteral("expires_in"), 0);
    if (kind == "fractional-expiry") body.insert(QStringLiteral("expires_in"), 0.5);
    if (kind == "too-long-expiry") body.insert(QStringLiteral("expires_in"), 86401);
    if (kind == "missing-scope") body.remove(QStringLiteral("scope"));
    if (kind == "mail-scope") body.insert(QStringLiteral("scope"), core + QStringLiteral(" urn:ietf:params:jmap:mail"));
    network.responses.enqueue({200, json(body)}); provider.check(account(), credential());
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(accepted.size(), 0); QCOMPARE(network.requests.size(), 1);
    QCOMPARE(failed.front().front().toString(), kind.endsWith(QStringLiteral("scope")) ? QStringLiteral("insufficient-scope") : QStringLiteral("invalid-response"));
  }

  void invalidSession_data() {
    QTest::addColumn<QString>("kind");
    for (const auto *kind : {"missing-core", "missing-accounts", "empty-accounts", "shared-only", "ambiguous", "wrong-identity",
                             "invalid-id", "missing-personal", "invalid-personal", "unsafe-name", "invalid-name", "oversized-accounts"})
      QTest::newRow(kind) << QString::fromLatin1(kind);
  }
  void invalidSession() {
    QFETCH(QString, kind);
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy failed(&provider, &FastmailProvider::failed); QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    auto data = session(); auto records = data.value(QStringLiteral("accounts")).toObject(); auto record = personal();
    if (kind == "missing-core") data.insert(QStringLiteral("capabilities"), QJsonObject{});
    if (kind == "empty-accounts") records = {};
    if (kind == "shared-only") { record.insert(QStringLiteral("isPersonal"), false); records[identity] = record; }
    if (kind == "ambiguous") records.insert(QStringLiteral("second-personal"), personal());
    if (kind == "wrong-identity") records = {{QStringLiteral("other-user"), personal()}};
    if (kind == "invalid-id") records = {{QStringLiteral("not/a/jmap/id"), personal()}};
    if (kind == "missing-personal") { record.remove(QStringLiteral("isPersonal")); records[identity] = record; }
    if (kind == "invalid-personal") { record[QStringLiteral("isPersonal")] = 1; records[identity] = record; }
    if (kind == "unsafe-name") records[identity] = personal(QStringLiteral("private\u2028label"));
    if (kind == "invalid-name") { record[QStringLiteral("name")] = 1; records[identity] = record; }
    if (kind == "oversized-accounts") for (int i = 0; i < 256; ++i) records.insert(QStringLiteral("shared-%1").arg(i), personal());
    data[QStringLiteral("accounts")] = records;
    if (kind == "missing-accounts") data.remove(QStringLiteral("accounts"));
    network.responses.enqueue({200, json(tokens())}); network.responses.enqueue({200, json(data)});
    provider.check(account(), credential()); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(accepted.size(), 0); QCOMPARE(network.requests.size(), 2);
    const auto expected = kind == "wrong-identity" ? QStringLiteral("identity-mismatch")
        : kind == "empty-accounts" || kind == "shared-only" || kind == "ambiguous"
          ? QStringLiteral("fastmail-identity-unavailable") : QStringLiteral("invalid-response");
    QCOMPARE(failed.front().front().toString(), expected);
  }

  void safeFailures_data() {
    QTest::addColumn<QByteArray>("body"); QTest::addColumn<QString>("expected");
    QTest::newRow("revoked") << QByteArray(R"({"error":"invalid_grant","error_description":"PRIVATE"})") << QStringLiteral("credentials-rejected");
    QTest::newRow("temporarily-locked") << QByteArray(R"({"error":"invalid_grant","temporary":true,"error_description":"PRIVATE"})") << QStringLiteral("fastmail-temporarily-unavailable");
    QTest::newRow("wrong-temporary-type") << QByteArray(R"({"error":"invalid_grant","temporary":"true"})") << QStringLiteral("credentials-rejected");
    QTest::newRow("registration") << QByteArray(R"({"error":"invalid_client"})") << QStringLiteral("provider-unavailable");
    QTest::newRow("denied") << QByteArray(R"({"error":"access_denied"})") << QStringLiteral("authorization-denied");
    QTest::newRow("scope") << QByteArray(R"({"error":"invalid_scope"})") << QStringLiteral("insufficient-scope");
    QTest::newRow("unknown") << QByteArray(R"({"error":"PRIVATE"})") << QStringLiteral("invalid-response");
    QTest::newRow("duplicate") << QByteArray(R"({"error":"invalid_grant","error":"PRIVATE"})") << QStringLiteral("invalid-response");
  }
  void safeFailures() {
    QFETCH(QByteArray, body); QFETCH(QString, expected);
    FakeNetwork network; FastmailProvider provider(&network, options()); QSignalSpy failed(&provider, &FastmailProvider::failed);
    network.responses.enqueue({400, body}); provider.check(account(), credential()); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), expected); QCOMPARE(network.requests.size(), 1);
  }

  void transportLimits_data() {
    QTest::addColumn<QString>("kind");
    for (const auto *kind : {"oversized", "malformed", "redirect", "network", "tls", "unavailable", "content-type", "timeout", "session-failure"})
      QTest::newRow(kind) << QString::fromLatin1(kind);
  }
  void transportLimits() {
    QFETCH(QString, kind);
    FakeNetwork network; auto settings = options(); settings.requestTimeoutMs = 30;
    FastmailProvider provider(&network, settings); QSignalSpy failed(&provider, &FastmailProvider::failed);
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
    Response response{200, json(tokens())}; QString expected = QStringLiteral("invalid-response");
    if (kind == "oversized") response.body = QByteArray(128 * 1024 + 1, 'x');
    if (kind == "malformed") response.body = "[PRIVATE]";
    if (kind == "redirect") { response.status = 302; response.redirect = QUrl(QStringLiteral("https://evil.example.test")); expected = QStringLiteral("unsafe-endpoint"); }
    if (kind == "network") { response.status = 0; response.error = QNetworkReply::HostNotFoundError; expected = QStringLiteral("network"); }
    if (kind == "tls") { response.status = 0; response.error = QNetworkReply::SslHandshakeFailedError; expected = QStringLiteral("tls"); }
    if (kind == "unavailable") { response.status = 503; expected = QStringLiteral("server-unavailable"); }
    if (kind == "content-type") response.contentType = "text/html";
    if (kind == "timeout") { response.stalled = true; expected = QStringLiteral("timed-out"); }
    network.responses.enqueue(response);
    if (kind == "session-failure") { network.responses.enqueue({401, "PRIVATE"}); expected = QStringLiteral("credentials-rejected"); }
    provider.check(account(), credential()); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), expected); QCOMPARE(accepted.size(), 0); QVERIFY(!provider.busy());
    QCOMPARE(network.requests.size(), kind == "session-failure" ? 2 : 1);
  }

  void registrationAndCredentialBinding() {
    FakeNetwork network;
    for (const auto &invalid : {QString{}, QStringLiteral("has space"), QString(257, QLatin1Char('x')), QString::fromUtf8("unicode-€")}) {
      FastmailProvider provider(&network, {invalid}); QSignalSpy failed(&provider, &FastmailProvider::failed);
      QVERIFY(!provider.configured()); provider.begin(); QCOMPARE(failed.size(), 1);
    }
    FastmailProvider provider(&network, options()); QSignalSpy failed(&provider, &FastmailProvider::failed);
    auto record = account(); record.clientId = QStringLiteral("another-client");
    provider.check(record, credential()); QCOMPARE(failed.takeFirst().front().toString(), QStringLiteral("provider-unavailable"));
    auto wrong = credential(); wrong.issuer = QStringLiteral("https://evil.example.test");
    provider.check(account(), wrong); QCOMPARE(failed.takeFirst().front().toString(), QStringLiteral("invalid-credentials"));
    wrong = credential(); wrong.oidcNonce = QStringLiteral("not-fastmail");
    provider.check(account(), wrong); QCOMPARE(failed.takeFirst().front().toString(), QStringLiteral("invalid-credentials"));
    QCOMPARE(network.requests.size(), 0);
  }

  void rateLimitFailsClosedWithoutAutomaticRetry() {
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy failed(&provider, &FastmailProvider::failed);
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated);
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

  void cancelAndRestartNeverCompleteStaleWork() {
    FakeNetwork network; FastmailProvider provider(&network, options());
    QSignalSpy browser(&provider, &FastmailProvider::authorizationRequired);
    QSignalSpy accepted(&provider, &FastmailProvider::authenticated); QSignalSpy failed(&provider, &FastmailProvider::failed);
    provider.begin(); const QUrlQuery first(browser.front().front().toUrl()); provider.cancel(); QVERIFY(!provider.busy());
    provider.begin(); const QUrlQuery second(browser.back().front().toUrl());
    QVERIFY(first.queryItemValue(QStringLiteral("state")) != second.queryItemValue(QStringLiteral("state")));
    QVERIFY(first.queryItemValue(QStringLiteral("code_challenge")) != second.queryItemValue(QStringLiteral("code_challenge")));
    provider.cancel();
    network.responses.enqueue({200, json(tokens())}); provider.check(account(), credential()); provider.cancel();
    QTest::qWait(20); QCOMPARE(accepted.size(), 0); QCOMPARE(failed.size(), 0); QCOMPARE(network.requests.size(), 1);
    network.responses.enqueue({200, json(tokens())}); network.responses.enqueue({200, json(session())});
    provider.check(account(), credential()); QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(network.requests.size(), 3);
  }

  void browserDeadline() {
    FakeNetwork network; auto settings = options(); settings.signInTimeoutMs = 20;
    FastmailProvider provider(&network, settings); QSignalSpy failed(&provider, &FastmailProvider::failed);
    provider.begin(); QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("timed-out")); QCOMPARE(network.requests.size(), 0);
  }
};

QTEST_GUILESS_MAIN(FastmailProviderTest)
#include "fastmail_provider_test.moc"
