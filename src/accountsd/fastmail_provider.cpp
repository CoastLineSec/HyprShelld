#include "fastmail_provider.h"
#include "fastmail_registration.h"
#include "oauth_crypto.h"
#include "oauth_provider_utils.h"
#include "component/strict_json.h"

#include <QDateTime>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <cmath>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 128 * 1024;
constexpr auto origin = "https://api.fastmail.com";
constexpr auto authorizationEndpoint = "https://api.fastmail.com/oauth/authorize";
constexpr auto tokenEndpoint = "https://api.fastmail.com/oauth/refresh";
constexpr auto sessionEndpoint = "https://api.fastmail.com/jmap/session";
constexpr auto coreScope = "urn:ietf:params:jmap:core";
constexpr auto contactsScope = "urn:ietf:params:jmap:contacts";
constexpr auto mailScope = "urn:ietf:params:jmap:mail";
constexpr auto submissionScope = "urn:ietf:params:jmap:submission";
using OAuthProviderUtils::clear;
using OAuthProviderUtils::printable;

bool displayText(const QString &value) {
  if (value.size() > 256 || !value.isValidUtf16() || value.trimmed() != value)
    return false;
  for (auto character : value)
    if (character.category() == QChar::Other_Control || character.category() == QChar::Other_Format ||
        character.category() == QChar::Separator_Line || character.category() == QChar::Separator_Paragraph)
      return false;
  return true;
}

QStringList scopesFor(QStringView service) {
  if (service == u"contacts")
    return {QString::fromLatin1(coreScope), QString::fromLatin1(contactsScope)};
  if (service == u"email")
    return {QString::fromLatin1(coreScope), QString::fromLatin1(mailScope),
            QString::fromLatin1(submissionScope)};
  return {QString::fromLatin1(coreScope)};
}

bool exactScopes(const QStringList &scopes, QStringView service) {
  const auto expected = scopesFor(service);
  if (scopes.size() != expected.size()) return false;
  for (const auto &scope : expected) if (scopes.count(scope) != 1) return false;
  return true;
}

bool contactsCapability(const QJsonObject &capability) {
  const auto count = capability.value(QStringLiteral("maxAddressBooksPerCard"));
  return capability.value(QStringLiteral("mayCreateAddressBook")).isBool()
      && (count.isNull() || (count.isDouble() && count.toInteger() >= 1));
}

QString oauthFailure(const QJsonObject &object) {
  const auto error = object.value(QStringLiteral("error")).toString();
  if (error == QStringLiteral("invalid_grant"))
    return object.value(QStringLiteral("temporary")) == QJsonValue(true)
        ? QStringLiteral("fastmail-temporarily-unavailable") : QStringLiteral("credentials-rejected");
  if (error == QStringLiteral("invalid_client") || error == QStringLiteral("unauthorized_client"))
    return QStringLiteral("provider-unavailable");
  if (error == QStringLiteral("access_denied"))
    return QStringLiteral("authorization-denied");
  if (error == QStringLiteral("invalid_scope"))
    return QStringLiteral("insufficient-scope");
  if (error == QStringLiteral("temporarily_unavailable") || error == QStringLiteral("server_error"))
    return QStringLiteral("server-unavailable");
  return QStringLiteral("invalid-response");
}
} // namespace

FastmailProvider::FastmailProvider(QObject *parent)
    : FastmailProvider(nullptr, {QString::fromUtf8(HYPRSHELLD_FASTMAIL_CLIENT_ID)}, parent) {}

FastmailProvider::FastmailProvider(QNetworkAccessManager *network, Options options, QObject *parent)
    : QObject(parent), network_(network), options_(std::move(options)) {
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.signInTimeoutMs = qBound(1, options_.signInTimeoutMs, 10 * 60 * 1000);
  requestTimer_.setSingleShot(true);
  operationTimer_.setSingleShot(true);
  connect(&requestTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&operationTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&callback_, &GoogleCallback::failed, this, &FastmailProvider::fail);
  connect(&callback_, &GoogleCallback::received, this, [this](const QByteArray &code) {
    if (stage_ != Stage::Browser)
      return;
    code_ = code;
    request(Stage::Token);
  });
}

FastmailProvider::~FastmailProvider() { cancel(); }
bool FastmailProvider::configured() const { return Accounts::validFastmailClientId(options_.clientId); }
bool FastmailProvider::busy() const { return stage_ != Stage::Idle; }

void FastmailProvider::begin() {
  cancel();
  beginAuthorization();
}

void FastmailProvider::beginAuthorization() {
  if (!configured()) { emit failed(QStringLiteral("provider-unavailable")); return; }
  const auto state = OAuthCrypto::randomUrlToken();
  verifier_ = OAuthCrypto::randomUrlToken();
  if (state.isEmpty() || verifier_.isEmpty()) { fail(QStringLiteral("invalid-credentials")); return; }
  redirect_ = callback_.start(state, options_.signInTimeoutMs, 2000, GoogleCallback::Provider::Fastmail);
  if (redirect_.isEmpty()) { fail(QStringLiteral("callback-unavailable")); return; }
  credential_.providerId = QStringLiteral("fastmail");
  credential_.issuer = QString::fromLatin1(origin);
  QUrl url(QString::fromLatin1(authorizationEndpoint));
  // OAuth authorization uses form query semantics. QUrlQuery preserves '+' and
  // recognizes existing percent escapes; neither is lossless for opaque client
  // IDs. Encode the original bytes once, just as for the token POST below.
  const QByteArray query = "client_id=" + QUrl::toPercentEncoding(options_.clientId) +
      "&redirect_uri=" + redirect_.toEncoded().toPercentEncoding() +
      "&response_type=code&scope=" + QUrl::toPercentEncoding(scopesFor(serviceKind_).join(u' ')) +
      "&state=" + state.toPercentEncoding() +
      "&code_challenge_method=S256&code_challenge=" + OAuthCrypto::pkceChallenge(verifier_).toPercentEncoding();
  url.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
  stage_ = Stage::Browser;
  operationTimer_.start(options_.signInTimeoutMs);
  emit authorizationRequired(url);
}

void FastmailProvider::beginService(const QString &serviceKind, const QString &expectedIdentity) {
  cancel();
  if ((serviceKind != u"email" && serviceKind != u"contacts") ||
      (!expectedIdentity.isEmpty() && !Accounts::validFastmailIdentity(expectedIdentity))) {
    emit failed(QStringLiteral("invalid-credentials")); return;
  }
  serviceKind_ = serviceKind;
  expectedIdentity_ = expectedIdentity;
  beginAuthorization();
}

void FastmailProvider::check(const Accounts::ResolvedAccount &account, const Accounts::Credential &credential) {
  cancel();
  checkAuthorization(account, credential);
}

void FastmailProvider::checkAuthorization(const Accounts::ResolvedAccount &account,
                                          const Accounts::Credential &credential) {
  if (!configured() || account.clientId != options_.clientId) {
    emit failed(QStringLiteral("provider-unavailable")); return;
  }
  if (account.providerId != QStringLiteral("fastmail") || account.server != QString::fromLatin1(origin) ||
      !Accounts::validFastmailIdentity(account.identity) || !Accounts::validFastmailScopes(account.grantedScopes) ||
      credential.providerId != QStringLiteral("fastmail") || credential.issuer != account.server ||
      !credential.loginName.isEmpty() || !credential.password.isEmpty() || !credential.dpopKey.isEmpty() ||
      !credential.nonce.isEmpty() || !credential.oidcNonce.isEmpty() || !printable(credential.refreshToken, 16384)) {
    emit failed(QStringLiteral("invalid-credentials")); return;
  }
  credential_ = credential;
  expectedIdentity_ = account.identity;
  refresh_ = true;
  operationTimer_.start(qMin(options_.signInTimeoutMs, 60000));
  request(Stage::Token);
}

void FastmailProvider::checkService(const Accounts::ResolvedAccount &account,
                                    const Accounts::Credential &credential,
                                    const QString &serviceKind) {
  cancel();
  if ((serviceKind != u"email" && serviceKind != u"contacts") || !exactScopes(account.grantedScopes, serviceKind)) {
    emit failed(QStringLiteral("insufficient-scope")); return;
  }
  auto scoped = account;
  scoped.grantedScopes = {QString::fromLatin1(coreScope)};
  serviceKind_ = serviceKind;
  checkAuthorization(scoped, credential);
}

void FastmailProvider::cancel() {
  ++generation_;
  callback_.cancel();
  requestTimer_.stop();
  operationTimer_.stop();
  stage_ = Stage::Idle;
  if (reply_) {
    auto *reply = reply_.data();
    reply_.clear();
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  clear(verifier_); clear(code_); clear(accessToken_); clear(body_); clear(credential_.refreshToken);
  credential_ = {};
  expectedIdentity_.clear();
  redirect_.clear();
  refresh_ = false;
  accessExpiresAtUnixMs_ = 0;
  serviceKind_.clear();
}

void FastmailProvider::request(Stage stage) {
  stage_ = stage;
  if (!network_) { fail(QStringLiteral("network")); return; }
  const auto generation = generation_;
  auto request = OAuthProviderUtils::request(QUrl(QString::fromLatin1(
      stage == Stage::Token ? tokenEndpoint : sessionEndpoint)), options_.requestTimeoutMs);
  if (stage == Stage::Token) {
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    QByteArray payload = "client_id=" + QUrl::toPercentEncoding(options_.clientId);
    if (refresh_)
      payload += "&grant_type=refresh_token&refresh_token=" + credential_.refreshToken.toPercentEncoding();
    else
      payload += "&grant_type=authorization_code&code=" + code_.toPercentEncoding() +
                 "&redirect_uri=" + redirect_.toEncoded().toPercentEncoding() +
                 "&code_verifier=" + verifier_.toPercentEncoding();
    reply_ = network_->post(request, payload);
    clear(payload);
  } else {
    request.setRawHeader("Authorization", QByteArray("Bearer ") + accessToken_);
    reply_ = network_->get(request);
  }
  clear(body_);
  auto *reply = reply_.data();
  if (!reply) { fail(QStringLiteral("network")); return; }
  reply->setReadBufferSize(maximumResponseBytes + 1);
  connect(reply, &QNetworkReply::readyRead, this,
          [this, reply, generation] { readAvailable(reply, generation); });
  connect(reply, &QNetworkReply::finished, this,
          [this, reply, generation] { finish(reply, generation); });
  connect(reply, &QNetworkReply::sslErrors, this, [this, generation] {
    if (generation == generation_) fail(QStringLiteral("tls"));
  });
  requestTimer_.start(options_.requestTimeoutMs);
}

void FastmailProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply) return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes) fail(QStringLiteral("invalid-response"));
}

void FastmailProvider::finish(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply) return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply) return;
  requestTimer_.stop();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto error = reply->error();
  const bool redirected = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
  const auto contentType = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray().split(';').front().trimmed().toLower();
  reply_.clear();
  reply->disconnect(this);
  reply->deleteLater();
  if (redirected || (status >= 300 && status < 400)) { fail(QStringLiteral("unsafe-endpoint")); return; }
  if (error == QNetworkReply::SslHandshakeFailedError) { fail(QStringLiteral("tls")); return; }
  if (status == 429 || status >= 500) { fail(QStringLiteral("server-unavailable")); return; }
  const bool tokenError = stage_ == Stage::Token && (status == 400 || status == 401 || status == 403);
  if (!tokenError && (status == 401 || status == 403)) { fail(QStringLiteral("credentials-rejected")); return; }
  if (error != QNetworkReply::NoError && !tokenError) {
    fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out") : QStringLiteral("network")); return;
  }
  if (contentType != "application/json") { fail(QStringLiteral("invalid-response")); return; }
  const auto parsed = Components::parseStrictJsonObject(body_, {maximumResponseBytes, 8});
  if (!parsed) { fail(QStringLiteral("invalid-response")); return; }
  if (tokenError) { fail(oauthFailure(*parsed.value)); return; }
  if (status != 200) { fail(QStringLiteral("invalid-response")); return; }
  if (stage_ == Stage::Token) acceptTokens(*parsed.value);
  else if (stage_ == Stage::Session) acceptSession(*parsed.value);
}

void FastmailProvider::acceptTokens(const QJsonObject &object) {
  const auto access = object.value(QStringLiteral("access_token"));
  const auto expires = object.value(QStringLiteral("expires_in"));
  const auto type = object.value(QStringLiteral("token_type"));
  const auto refresh = object.value(QStringLiteral("refresh_token"));
  const auto scope = object.value(QStringLiteral("scope"));
  if (!access.isString() || !printable(access.toString().toUtf8(), 16384) ||
      !refresh.isString() || !printable(refresh.toString().toUtf8(), 16384) ||
      !type.isString() || type.toString().compare(QStringLiteral("Bearer"), Qt::CaseInsensitive) != 0 ||
      !expires.isDouble() || expires.toDouble() <= 0 || expires.toDouble() > 86400 ||
      std::floor(expires.toDouble()) != expires.toDouble() ||
      (refresh_ && refresh.toString().toLatin1() == credential_.refreshToken)) {
    fail(QStringLiteral("invalid-response")); return;
  }
  if (!scope.isString() || !exactScopes(scope.toString().split(u' ', Qt::KeepEmptyParts), serviceKind_)) {
    fail(QStringLiteral("insufficient-scope")); return;
  }
  accessToken_ = access.toString().toLatin1();
  if (accessToken_ == credential_.refreshToken || accessToken_ == refresh.toString().toLatin1()) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  accessExpiresAtUnixMs_ = QDateTime::currentMSecsSinceEpoch() + expires.toInteger() * 1000;
  clear(credential_.refreshToken);
  credential_.refreshToken = refresh.toString().toLatin1();
  clear(code_); clear(verifier_); clear(body_);
  request(Stage::Session);
}

void FastmailProvider::acceptSession(const QJsonObject &object) {
  const auto capabilities = object.value(QStringLiteral("capabilities"));
  const auto accounts = object.value(QStringLiteral("accounts"));
  if (!capabilities.isObject() || !capabilities.toObject().value(QString::fromLatin1(coreScope)).isObject() ||
      !accounts.isObject() || accounts.toObject().size() > 256) {
    fail(QStringLiteral("invalid-response")); return;
  }
  QString identity, label;
  const auto records = accounts.toObject();
  for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
    if (!Accounts::validFastmailIdentity(it.key()) || !it.value().isObject()) {
      fail(QStringLiteral("invalid-response")); return;
    }
    const auto entry = it.value().toObject();
    const auto personal = entry.value(QStringLiteral("isPersonal"));
    if (!personal.isBool()) { fail(QStringLiteral("invalid-response")); return; }
    if (!personal.toBool()) continue;
    if (!identity.isEmpty()) { fail(QStringLiteral("fastmail-identity-unavailable")); return; }
    const auto name = entry.value(QStringLiteral("name"));
    if (!name.isString() || !displayText(name.toString())) { fail(QStringLiteral("invalid-response")); return; }
    identity = it.key();
    label = name.toString().isEmpty() ? identity : name.toString();
  }
  if (identity.isEmpty()) { fail(QStringLiteral("fastmail-identity-unavailable")); return; }
  if (!expectedIdentity_.isEmpty() && identity != expectedIdentity_) { fail(QStringLiteral("identity-mismatch")); return; }
  if (!serviceKind_.isEmpty()) {
    const bool contacts = serviceKind_ == u"contacts";
    const auto entry = records.value(identity).toObject();
    const auto perAccount = entry.value(QStringLiteral("accountCapabilities")).toObject();
    const auto readOnly = entry.value(QStringLiteral("isReadOnly"));
    const auto scopes = scopesFor(serviceKind_);
    for (const auto &scope : scopes) {
      if (scope != QString::fromLatin1(coreScope)
          && (!capabilities.toObject().value(scope).isObject() || !perAccount.value(scope).isObject())) {
        fail(QStringLiteral("insufficient-scope")); return;
      }
    }
    if (!readOnly.isBool() || (!contacts && readOnly.toBool())
        || (contacts && !contactsCapability(perAccount.value(QString::fromLatin1(contactsScope)).toObject()))) {
      fail(QStringLiteral("insufficient-scope")); return;
    }
    Accounts::RegisteredServiceAuthorization result;
    result.providerId = QStringLiteral("fastmail");
    result.identity = identity;
    result.accountDisplayName = label;
    result.grantedScopes = scopes;
    result.credential = credential_;
    result.serviceKind = serviceKind_;
    result.adapter = contacts ? QStringLiteral("fastmail-jmap-contacts") : QStringLiteral("fastmail-jmap-mail");
    result.details.resourceId = identity;
    result.details.displayName = label;
    result.details.authorizedOperations = {QStringLiteral("read")};
    if (!contacts) result.details.authorizedOperations.append(QStringLiteral("send"));
    if (!readOnly.toBool()) result.details.authorizedOperations.append(QStringLiteral("write"));
    if (refresh_ || contacts) {
      result.mailAccessToken = std::move(accessToken_);
      result.mailAccessExpiresAtUnixMs = accessExpiresAtUnixMs_;
    }
    cancel();
    emit serviceAuthorized(result);
    clear(result.mailAccessToken);
    clear(result.credential.refreshToken);
    return;
  }
  // No advertised endpoint or content method is followed. The collection ID is
  // bound only to this authenticated fixed-origin Session and native registration.
  auto credential = credential_;
  cancel();
  emit authenticated(identity, label, false, {QString::fromLatin1(coreScope)}, credential);
  clear(credential.refreshToken);
}

void FastmailProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}

} // namespace HyprShelld
