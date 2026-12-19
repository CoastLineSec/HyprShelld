#include "microsoft_provider.h"
#include "microsoft_registration.h"
#include "oauth_crypto.h"
#include "oauth_provider_utils.h"
#include "component/strict_json.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrlQuery>

#include <cmath>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 128 * 1024;
constexpr auto authorizationEndpoint = "https://login.microsoftonline.com/common/oauth2/v2.0/authorize";
constexpr auto tokenEndpoint = "https://login.microsoftonline.com/common/oauth2/v2.0/token";
constexpr auto keysEndpoint = "https://login.microsoftonline.com/common/discovery/v2.0/keys";
constexpr auto userInfoEndpoint = "https://graph.microsoft.com/oidc/userinfo";
constexpr auto requestedScopes = "openid profile email offline_access";

using Accounts::microsoftServiceScopes;
using OAuthProviderUtils::clear;
using OAuthProviderUtils::printable;
using OAuthProviderUtils::identityText;

bool contactsService(QStringView kind) {
  return kind == u"contacts" || kind == u"contacts-readonly";
}

QStringList identityScopes() {
  return {QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
}

bool matchesScopes(const QString &value, const QStringList &expected) {
  if (value.size() > 2048)
    return false;
  auto list = value.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (list.removeDuplicates())
    return false;
  list.removeAll(QStringLiteral("offline_access"));
  if (list.size() != expected.size())
    return false;
  for (const auto &scope : expected)
    if (!list.contains(scope)) return false;
  return true;
}

bool displayText(const QString &value) {
  if (value.isEmpty() || value.size() > 256 || !value.isValidUtf16() || value.trimmed() != value)
    return false;
  for (auto character : value)
    if (character.category() == QChar::Other_Control || character.category() == QChar::Other_Format ||
        character.category() == QChar::Separator_Line || character.category() == QChar::Separator_Paragraph)
      return false;
  return true;
}

QString oauthFailure(const QJsonObject &object) {
  const auto error = object.value(QStringLiteral("error")).toString();
  // Fixed classifications only: never forward descriptions, tenant names or claims challenges.
  const auto codes = object.value(QStringLiteral("error_codes")).toArray();
  for (const auto &code : codes) {
    if (!code.isDouble())
      continue;
    const auto number = code.toDouble();
    if (number == 50076 || number == 50079 || number == 65001)
      return QStringLiteral("microsoft-interaction-required");
    if (number == 53000 || number == 53001 || number == 53002 || number == 53003 ||
        number == 53004 || number == 50105 || number == 90094)
      return QStringLiteral("microsoft-policy-blocked");
  }
  if (error == QStringLiteral("interaction_required") || error == QStringLiteral("consent_required") ||
      error == QStringLiteral("login_required"))
    return QStringLiteral("microsoft-interaction-required");
  if (error == QStringLiteral("unauthorized_client") || error == QStringLiteral("access_denied"))
    return QStringLiteral("microsoft-policy-blocked");
  if (error == QStringLiteral("invalid_client"))
    return QStringLiteral("provider-unavailable");
  if (error == QStringLiteral("invalid_grant"))
    return QStringLiteral("credentials-rejected");
  if (error == QStringLiteral("invalid_scope"))
    return QStringLiteral("insufficient-scope");
  if (error == QStringLiteral("temporarily_unavailable") || error == QStringLiteral("server_error"))
    return QStringLiteral("server-unavailable");
  return QStringLiteral("invalid-response");
}
} // namespace

MicrosoftProvider::MicrosoftProvider(QObject *parent)
    : MicrosoftProvider(nullptr, {QString::fromUtf8(HYPRSHELLD_MICROSOFT_CLIENT_ID)}, parent) {}

MicrosoftProvider::MicrosoftProvider(QNetworkAccessManager *network, Options options, QObject *parent)
    : QObject(parent), network_(network), options_(std::move(options)) {
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.signInTimeoutMs = qBound(1, options_.signInTimeoutMs, 10 * 60 * 1000);
  requestTimer_.setSingleShot(true);
  operationTimer_.setSingleShot(true);
  connect(&requestTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&operationTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&callback_, &GoogleCallback::failed, this, &MicrosoftProvider::fail);
  connect(&callback_, &GoogleCallback::received, this, [this](const QByteArray &code) {
    if (stage_ != Stage::Browser)
      return;
    code_ = code;
    request(Stage::Token);
  });
}

MicrosoftProvider::~MicrosoftProvider() { cancel(); }
bool MicrosoftProvider::configured() const { return Accounts::validMicrosoftClientId(options_.clientId); }
bool MicrosoftProvider::busy() const { return stage_ != Stage::Idle; }

void MicrosoftProvider::begin() {
  beginAuthorization({}, {}, {});
}

void MicrosoftProvider::beginService(const QString &serviceKind, const QString &expectedIdentity,
                                     const QString &expectedIssuer) {
  if (microsoftServiceScopes(serviceKind).isEmpty()) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  beginAuthorization(serviceKind, expectedIdentity, expectedIssuer);
}

void MicrosoftProvider::beginAuthorization(const QString &serviceKind, const QString &expectedIdentity,
                                            const QString &expectedIssuer) {
  cancel();
  const bool standalone = contactsService(serviceKind) && expectedIdentity.isEmpty() && expectedIssuer.isEmpty();
  if (!serviceKind.isEmpty() && (microsoftServiceScopes(serviceKind).isEmpty() ||
      (!standalone && (!identityText(expectedIdentity, 255) || !Accounts::validMicrosoftIssuer(expectedIssuer))))) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  if (!configured()) {
    emit failed(QStringLiteral("provider-unavailable"));
    return;
  }
  const auto state = OAuthCrypto::randomUrlToken();
  verifier_ = OAuthCrypto::randomUrlToken();
  credential_.providerId = QStringLiteral("microsoft");
  credential_.oidcNonce = QString::fromLatin1(OAuthCrypto::randomUrlToken());
  if (state.isEmpty() || verifier_.isEmpty() || credential_.oidcNonce.isEmpty()) {
    fail(QStringLiteral("invalid-credentials"));
    return;
  }
  redirect_ = callback_.start(state, options_.signInTimeoutMs, 2000, GoogleCallback::Provider::Microsoft);
  if (redirect_.isEmpty()) {
    fail(QStringLiteral("callback-unavailable"));
    return;
  }
  context_.clientId = options_.clientId;
  context_.nonce = credential_.oidcNonce;
  scopes_ = serviceKind.isEmpty() ? identityScopes() : microsoftServiceScopes(serviceKind);
  serviceKind_ = serviceKind;
  expectedSubject_ = expectedIdentity;
  expectedIssuer_ = expectedIssuer;
  QUrl url(QString::fromLatin1(authorizationEndpoint));
  QUrlQuery query;
  query.addQueryItem(QStringLiteral("client_id"), options_.clientId);
  query.addQueryItem(QStringLiteral("redirect_uri"), redirect_.toString());
  query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
  query.addQueryItem(QStringLiteral("response_mode"), QStringLiteral("query"));
  query.addQueryItem(QStringLiteral("scope"), serviceKind.isEmpty()
      ? QString::fromLatin1(requestedScopes)
      : scopes_.join(QLatin1Char(' ')) + QStringLiteral(" offline_access"));
  query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));
  query.addQueryItem(QStringLiteral("state"), QString::fromLatin1(state));
  query.addQueryItem(QStringLiteral("nonce"), credential_.oidcNonce);
  query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
  query.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(OAuthCrypto::pkceChallenge(verifier_)));
  url.setQuery(query);
  stage_ = Stage::Browser;
  operationTimer_.start(options_.signInTimeoutMs);
  emit authorizationRequired(url);
}

void MicrosoftProvider::check(const Accounts::ResolvedAccount &account, const Accounts::Credential &credential) {
  checkAuthorization({}, account, account.grantedScopes, credential);
}

void MicrosoftProvider::checkService(const QString &serviceKind, const Accounts::ResolvedAccount &account,
                                      const QStringList &grantedScopes, const Accounts::Credential &credential) {
  if (microsoftServiceScopes(serviceKind).isEmpty()) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  checkAuthorization(serviceKind, account, grantedScopes, credential);
}

void MicrosoftProvider::checkAuthorization(const QString &serviceKind, const Accounts::ResolvedAccount &account,
                                            const QStringList &grantedScopes, const Accounts::Credential &credential) {
  cancel();
  if (!configured() || account.clientId != options_.clientId) {
    emit failed(QStringLiteral("provider-unavailable"));
    return;
  }
  if (account.providerId != QStringLiteral("microsoft") || !Accounts::validMicrosoftIssuer(account.server) ||
      !identityText(account.identity, 255) ||
      (serviceKind.isEmpty() ? !Accounts::validMicrosoftScopes(grantedScopes)
                             : !Accounts::validMicrosoftServiceScopes(grantedScopes, serviceKind)) ||
      credential.providerId != QStringLiteral("microsoft") || credential.issuer != account.server ||
      !credential.loginName.isEmpty() || !credential.password.isEmpty() ||
      !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty() ||
      !printable(credential.refreshToken, 16384) || !printable(credential.oidcNonce.toUtf8(), 128)) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  credential_ = credential;
  scopes_ = grantedScopes;
  serviceKind_ = serviceKind;
  expectedSubject_ = account.identity;
  expectedIssuer_ = account.server;
  refresh_ = true;
  context_.clientId = options_.clientId;
  context_.nonce = credential.oidcNonce;
  context_.expectedSubject = account.identity;
  context_.expectedIssuer = credential.issuer;
  context_.refresh = true;
  identity_.subject = account.identity;
  identity_.issuer = credential.issuer;
  operationTimer_.start(qMin(options_.signInTimeoutMs, 60000));
  request(Stage::Token);
}

void MicrosoftProvider::cancel() {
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
  clear(verifier_); clear(code_); clear(accessToken_); clear(idToken_); clear(body_);
  clear(credential_.refreshToken); clear(credential_.oidcNonce);
  credential_ = {};
  clear(context_.nonce);
  context_ = {};
  identity_ = {};
  redirect_.clear();
  scopes_.clear();
  serviceKind_.clear();
  expectedSubject_.clear();
  expectedIssuer_.clear();
  refresh_ = false;
  accessExpiresAtUnixMs_ = 0;
  fetchedKeys_ = false;
}

void MicrosoftProvider::request(Stage stage) {
  stage_ = stage;
  if (!network_) {
    fail(QStringLiteral("network"));
    return;
  }
  const auto generation = generation_;
  QUrl url(stage == Stage::ServiceProbe
      ? QUrl(serviceKind_ == QStringLiteral("calendar")
          ? QStringLiteral("https://graph.microsoft.com/v1.0/me/calendars?$top=1&$select=id,name")
          : serviceKind_ == QStringLiteral("email")
          ? QStringLiteral("https://graph.microsoft.com/v1.0/me/mailFolders?$top=1&$select=id,displayName")
          : QStringLiteral("https://graph.microsoft.com/v1.0/me/drives?$top=1&$select=id,name"))
      : QUrl(QString::fromLatin1(stage == Stage::Token ? tokenEndpoint
                                  : stage == Stage::Keys ? keysEndpoint : userInfoEndpoint)));
  if (stage == Stage::Token && refresh_) {
    // Refresh grants are not tenant-bound at Microsoft. Keep renewal pinned to
    // the previously verified tenant; this value passed the exact issuer validator.
    url = QUrl(credential_.issuer.chopped(5) + QStringLiteral("/oauth2/v2.0/token"));
  }
  auto request = OAuthProviderUtils::request(url, options_.requestTimeoutMs);
  if (stage == Stage::Token) {
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    // A refresh must request exactly the saved grant, even when a new
    // browser sign-in would request additional permissions.
    const QByteArray requested = (scopes_.join(QLatin1Char(' ')) + QStringLiteral(" offline_access")).toUtf8();
    QByteArray payload = "client_id=" + QUrl::toPercentEncoding(options_.clientId) +
                         "&scope=" + requested.toPercentEncoding();
    if (refresh_)
      payload += "&grant_type=refresh_token&refresh_token=" + credential_.refreshToken.toPercentEncoding();
    else
      payload += "&grant_type=authorization_code&code=" + code_.toPercentEncoding() +
                 "&redirect_uri=" + redirect_.toEncoded().toPercentEncoding() +
                 "&code_verifier=" + verifier_.toPercentEncoding();
    reply_ = network_->post(request, payload);
    clear(payload);
  } else {
    if (stage == Stage::UserInfo || stage == Stage::ServiceProbe)
      request.setRawHeader("Authorization", QByteArray("Bearer ") + accessToken_);
    reply_ = network_->get(request);
  }
  clear(body_);
  auto *reply = reply_.data();
  if (!reply) {
    fail(QStringLiteral("network"));
    return;
  }
  reply->setReadBufferSize(maximumResponseBytes + 1);
  connect(reply, &QNetworkReply::readyRead, this,
          [this, reply, generation] { readAvailable(reply, generation); });
  connect(reply, &QNetworkReply::finished, this,
          [this, reply, generation] { finish(reply, generation); });
  connect(reply, &QNetworkReply::sslErrors, this, [this, generation] {
    if (generation == generation_)
      fail(QStringLiteral("tls"));
  });
  requestTimer_.start(options_.requestTimeoutMs);
}

void MicrosoftProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes)
    fail(QStringLiteral("invalid-response"));
}

void MicrosoftProvider::finish(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply)
    return;
  requestTimer_.stop();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto error = reply->error();
  const bool redirected = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
  const auto freshness = OAuthProviderUtils::cacheLifetime(reply->rawHeader("Cache-Control"), reply->rawHeader("Age"));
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
    fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out") : QStringLiteral("network"));
    return;
  }
  if (contentType != "application/json") { fail(QStringLiteral("invalid-response")); return; }
  const auto parsed = Components::parseStrictJsonObject(body_, {maximumResponseBytes, 8});
  if (!parsed) { fail(QStringLiteral("invalid-response")); return; }
  const auto &object = *parsed.value;
  if (tokenError) { fail(oauthFailure(object)); return; }
  if (status != 200) { fail(QStringLiteral("invalid-response")); return; }
  if (stage_ == Stage::Token) {
    acceptTokens(object);
  } else if (stage_ == Stage::Keys) {
    trustedKeys_ = body_;
    keysExpiry_ = QDeadlineTimer(freshness);
    fetchedKeys_ = true;
    verifyIdentity();
  } else if (stage_ == Stage::ServiceProbe) {
    completeService(object);
  } else if (stage_ == Stage::UserInfo) {
    const auto subject = object.value(QStringLiteral("sub"));
    const auto email = object.value(QStringLiteral("email"));
    const auto name = object.value(QStringLiteral("name"));
    if (!subject.isString() || !identityText(subject.toString(), 255) ||
        (!email.isUndefined() && (!email.isString() || (!email.toString().isEmpty() && !identityText(email.toString(), 256)))) ||
        (!name.isUndefined() && (!name.isString() || (!name.toString().isEmpty() && !displayText(name.toString()))))) {
      fail(QStringLiteral("invalid-response"));
      return;
    }
    if (subject.toString() != identity_.subject) { fail(QStringLiteral("identity-mismatch")); return; }
    identity_.email = email.toString();
    identity_.displayName = name.toString();
    completeIdentity();
  }
}

void MicrosoftProvider::acceptTokens(const QJsonObject &object) {
  const auto access = object.value(QStringLiteral("access_token"));
  const auto expires = object.value(QStringLiteral("expires_in"));
  const auto tokenType = object.value(QStringLiteral("token_type"));
  const auto id = object.value(QStringLiteral("id_token"));
  const auto refresh = object.value(QStringLiteral("refresh_token"));
  const auto granted = object.value(QStringLiteral("scope"));
  if (!serviceKind_.isEmpty() && !granted.isString()) {
    fail(QStringLiteral("insufficient-scope"));
    return;
  }
  if (!access.isString() || !printable(access.toString().toUtf8(), 16384) ||
      !tokenType.isString() || tokenType.toString().compare(QStringLiteral("Bearer"), Qt::CaseInsensitive) != 0 ||
      !expires.isDouble() || expires.toDouble() <= 0 || expires.toDouble() > 86400 ||
      std::floor(expires.toDouble()) != expires.toDouble() ||
      (!id.isUndefined() && (!id.isString() || !printable(id.toString().toUtf8(), 32768))) ||
      (!refresh.isUndefined() && (!refresh.isString() || !printable(refresh.toString().toUtf8(), 16384))) ||
      (!refresh_ && (id.isUndefined() || refresh.isUndefined()))) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  // Identity-only responses may omit the scopes. Reject any change to
  // the permissions requested in the browser or saved for renewal.
  if (!granted.isUndefined() && (!granted.isString() || !matchesScopes(granted.toString(), scopes_))) {
    fail(QStringLiteral("insufficient-scope")); return;
  }
  accessToken_ = access.toString().toLatin1();
  if (accessToken_ == credential_.refreshToken || accessToken_ == refresh.toString().toLatin1()) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  accessExpiresAtUnixMs_ = QDateTime::currentMSecsSinceEpoch() + expires.toInteger() * 1000;
  idToken_ = id.toString().toLatin1();
  if (!refresh.isUndefined())
    credential_.refreshToken = refresh.toString().toLatin1();
  clear(code_); clear(verifier_); clear(body_);
  if (idToken_.isEmpty())
    request(Stage::UserInfo);
  else if (trustedKeys_.isEmpty() || keysExpiry_.hasExpired())
    request(Stage::Keys);
  else
    verifyIdentity();
}

void MicrosoftProvider::verifyIdentity() {
  QString error;
  MicrosoftCrypto::Identity verified;
  if (!MicrosoftCrypto::verifyIdToken(idToken_, trustedKeys_, context_, &verified, &error)) {
    if (error == QStringLiteral("unknown-key") && !fetchedKeys_) { request(Stage::Keys); return; }
    if (fetchedKeys_)
      keysExpiry_ = QDeadlineTimer(0);
    fail(QStringLiteral("invalid-response"));
    return;
  }
  identity_ = verified;
  if (!expectedSubject_.isEmpty() &&
      (identity_.subject != expectedSubject_ || identity_.issuer != expectedIssuer_)) {
    fail(QStringLiteral("identity-mismatch")); return;
  }
  credential_.issuer = identity_.issuer;
  clear(idToken_);
  completeIdentity();
}

void MicrosoftProvider::completeIdentity() {
  if (serviceKind_.isEmpty()) {
    complete();
    return;
  }
  if (!contactsService(serviceKind_)) {
    request(Stage::ServiceProbe);
    return;
  }
  // The Contacts adapter checks access by discovering folders before saving.
  Accounts::RegisteredServiceDetails details;
  details.resourceId = identity_.subject;
  details.displayName = QStringLiteral("Contacts");
  details.authorizedOperations = {QStringLiteral("read")};
  if (serviceKind_ == u"contacts")
    details.authorizedOperations.append(QStringLiteral("write"));
  authorizeService(details);
}

void MicrosoftProvider::completeService(const QJsonObject &object) {
  const auto values = object.value(QStringLiteral("value"));
  if (!values.isArray() || values.toArray().size() > 1 ||
      (!values.toArray().isEmpty() && !values.toArray().first().isObject())) {
    fail(QStringLiteral("invalid-response")); return;
  }
  Accounts::RegisteredServiceDetails details;
  if (serviceKind_ == QStringLiteral("files") && values.toArray().isEmpty()) {
    fail(QStringLiteral("drive-unavailable")); return;
  }
  if (!values.toArray().isEmpty()) {
    const auto row = values.toArray().first().toObject();
    details.resourceId = row.value(QStringLiteral("id")).toString();
    details.displayName = row.value(serviceKind_ == QStringLiteral("email")
        ? QStringLiteral("displayName") : QStringLiteral("name")).toString();
    if (!identityText(details.resourceId, 1024) ||
        (!details.displayName.isEmpty() && !displayText(details.displayName))) {
      fail(QStringLiteral("invalid-response")); return;
    }
  }
  details.authorizedOperations = serviceKind_ == QStringLiteral("email")
      ? QStringList{QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")}
      : QStringList{QStringLiteral("read"), QStringLiteral("write")};
  authorizeService(details);
}

void MicrosoftProvider::authorizeService(const Accounts::RegisteredServiceDetails &details) {
  const bool contacts = contactsService(serviceKind_);
  Accounts::RegisteredServiceAuthorization authorization;
  authorization.providerId = QStringLiteral("microsoft");
  authorization.identity = identity_.subject;
  authorization.accountDisplayName = !identity_.email.isEmpty() ? identity_.email
      : !identity_.displayName.isEmpty() ? identity_.displayName : identity_.subject;
  authorization.grantedScopes = scopes_;
  authorization.credential = credential_;
  authorization.serviceKind = contacts ? QStringLiteral("contacts") : serviceKind_;
  authorization.adapter = contacts ? QStringLiteral("microsoft-graph-contacts")
      : serviceKind_ == QStringLiteral("calendar") ? QStringLiteral("microsoft-graph-calendar")
      : serviceKind_ == QStringLiteral("email") ? QStringLiteral("microsoft-graph-mail")
      : QStringLiteral("microsoft-graph-files");
  authorization.details = details;
  if (contacts || (refresh_ && (serviceKind_ == "email" || serviceKind_ == "files"))) {
    authorization.mailAccessToken = std::move(accessToken_);
    authorization.mailAccessExpiresAtUnixMs = accessExpiresAtUnixMs_;
  }
  cancel();
  emit serviceAuthorized(authorization);
  clear(authorization.mailAccessToken);
  clear(authorization.credential.refreshToken); clear(authorization.credential.oidcNonce);
}

void MicrosoftProvider::complete() {
  const auto subject = identity_.subject;
  const auto displayName = !identity_.email.isEmpty() ? identity_.email
                         : !identity_.displayName.isEmpty() ? identity_.displayName : subject;
  const auto scopes = scopes_;
  auto credential = credential_;
  cancel();
  emit authenticated(subject, displayName, false, scopes, credential);
  clear(credential.refreshToken); clear(credential.oidcNonce);
}

void MicrosoftProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}
} // namespace HyprShelld
