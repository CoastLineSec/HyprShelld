#include "google_provider.h"
#include "google_registration.h"
#include "oauth_provider_utils.h"
#include "component/strict_json.h"

#include <QDateTime>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

#include <cmath>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 128 * 1024;
constexpr auto authorizationEndpoint = "https://accounts.google.com/o/oauth2/v2/auth";
constexpr auto tokenEndpoint = "https://oauth2.googleapis.com/token";
constexpr auto keysEndpoint = "https://www.googleapis.com/oauth2/v3/certs";
constexpr auto userInfoEndpoint = "https://openidconnect.googleapis.com/v1/userinfo";
constexpr auto calendarScope = "https://www.googleapis.com/auth/calendar";
constexpr auto emailScope = "https://www.googleapis.com/auth/gmail.modify";
constexpr auto filesScope = "https://www.googleapis.com/auth/drive";

using OAuthProviderUtils::clear;
using OAuthProviderUtils::printable;
using OAuthProviderUtils::identityText;
using OAuthProviderUtils::cacheLifetime;

bool contactsService(QStringView kind) {
  return kind == u"contacts" || kind == u"contacts-readonly";
}

QString serviceScope(const QString &kind) {
  if (kind == u"contacts") return QStringLiteral("https://www.googleapis.com/auth/contacts");
  if (kind == u"contacts-readonly") return QStringLiteral("https://www.googleapis.com/auth/contacts.readonly");
  if (kind == QStringLiteral("calendar")) return QString::fromLatin1(calendarScope);
  if (kind == QStringLiteral("email")) return QString::fromLatin1(emailScope);
  if (kind == QStringLiteral("files")) return QString::fromLatin1(filesScope);
  return {};
}

QStringList requestedServiceScopes(const QString &kind) {
  return {QStringLiteral("openid"), QStringLiteral("email"), serviceScope(kind)};
}

QStringList scopes(const QString &value, const QString &serviceKind) {
  if (value.size() > 2048)
    return {};
  auto list = value.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  for (auto &scope : list)
    if (scope == QStringLiteral("https://www.googleapis.com/auth/userinfo.email"))
      scope = QStringLiteral("email");
  const auto count = list.size();
  list.removeDuplicates();
  if (list.size() != count) return {};
  const auto expected = serviceKind.isEmpty()
      ? QStringList{QStringLiteral("openid"), QStringLiteral("email")}
      : requestedServiceScopes(serviceKind);
  if (list.size() != expected.size())
    return {};
  for (const auto &scope : expected)
    if (!list.contains(scope)) return {};
  return expected;
}

bool displayText(const QString &value) {
  if (value.isEmpty() || value.size() > 256 || !value.isValidUtf16() || value.trimmed() != value)
    return false;
  for (const auto character : value)
    if (character.category() == QChar::Other_Control || character.category() == QChar::Other_Format ||
        character.category() == QChar::Separator_Line || character.category() == QChar::Separator_Paragraph)
      return false;
  return true;
}

} // namespace

GoogleProvider::GoogleProvider(QObject *parent)
    : GoogleProvider(nullptr,
                     {QString::fromUtf8(HYPRSHELLD_GOOGLE_CLIENT_ID),
                      QString::fromUtf8(HYPRSHELLD_GOOGLE_CLIENT_SECRET)}, parent) {}

GoogleProvider::GoogleProvider(QNetworkAccessManager *network, Options options,
                               QObject *parent)
    : QObject(parent), network_(network), options_(std::move(options)) {
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.signInTimeoutMs = qBound(1, options_.signInTimeoutMs, 10 * 60 * 1000);
  requestTimer_.setSingleShot(true);
  operationTimer_.setSingleShot(true);
  connect(&requestTimer_, &QTimer::timeout, this,
          [this] { fail(QStringLiteral("timed-out")); });
  connect(&operationTimer_, &QTimer::timeout, this,
          [this] { fail(QStringLiteral("timed-out")); });
  connect(&callback_, &GoogleCallback::failed, this, &GoogleProvider::fail);
  connect(&callback_, &GoogleCallback::received, this, [this](const QByteArray &code) {
    if (stage_ != Stage::Browser)
      return;
    code_ = code;
    request(Stage::Token);
  });
}

GoogleProvider::~GoogleProvider() { cancel(); }

bool GoogleProvider::configured() const {
  return Accounts::validGoogleClientId(options_.clientId) &&
         (options_.clientSecret.isEmpty() || printable(options_.clientSecret.toUtf8(), 512));
}

bool GoogleProvider::busy() const { return stage_ != Stage::Idle; }

void GoogleProvider::begin() {
  beginAuthorization({}, {}, {});
}

void GoogleProvider::beginService(const QString &serviceKind, const QString &expectedIdentity,
                                  const QString &expectedIssuer) {
  if (serviceScope(serviceKind).isEmpty()) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  beginAuthorization(serviceKind, expectedIdentity, expectedIssuer);
}

void GoogleProvider::beginAuthorization(const QString &serviceKind, const QString &expectedIdentity,
                                         const QString &expectedIssuer) {
  cancel();
  const bool standalone = contactsService(serviceKind) && expectedIdentity.isEmpty() && expectedIssuer.isEmpty();
  if ((!serviceKind.isEmpty() && serviceScope(serviceKind).isEmpty()) ||
      (!serviceKind.isEmpty() && !standalone && (!identityText(expectedIdentity, 255) ||
       expectedIssuer != QStringLiteral("https://accounts.google.com")))) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  if (!configured()) {
    emit failed(QStringLiteral("provider-unavailable"));
    return;
  }
  const auto state = GoogleCrypto::randomUrlToken();
  verifier_ = GoogleCrypto::randomUrlToken();
  credential_.providerId = QStringLiteral("google");
  credential_.oidcNonce = QString::fromLatin1(GoogleCrypto::randomUrlToken());
  credential_.dpopKey = GoogleCrypto::generateDpopPrivateKey();
  if (state.isEmpty() || verifier_.isEmpty() || credential_.oidcNonce.isEmpty() ||
      credential_.dpopKey.isEmpty()) {
    fail(QStringLiteral("invalid-credentials"));
    return;
  }
  redirect_ = callback_.start(state, options_.signInTimeoutMs);
  if (redirect_.isEmpty()) {
    fail(QStringLiteral("callback-unavailable"));
    return;
  }
  context_.clientId = options_.clientId;
  context_.nonce = credential_.oidcNonce;
  serviceKind_ = serviceKind;
  expectedSubject_ = expectedIdentity;
  expectedIssuer_ = expectedIssuer;
  QUrl url(QString::fromLatin1(authorizationEndpoint));
  QUrlQuery query;
  query.addQueryItem(QStringLiteral("client_id"), options_.clientId);
  query.addQueryItem(QStringLiteral("redirect_uri"), redirect_.toString());
  query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
  query.addQueryItem(QStringLiteral("scope"), serviceKind.isEmpty() ? QStringLiteral("openid email")
      : requestedServiceScopes(serviceKind).join(QLatin1Char(' ')));
  query.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
  query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent select_account"));
  query.addQueryItem(QStringLiteral("state"), QString::fromLatin1(state));
  query.addQueryItem(QStringLiteral("nonce"), credential_.oidcNonce);
  query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
  query.addQueryItem(QStringLiteral("code_challenge"),
                     QString::fromLatin1(GoogleCrypto::pkceChallenge(verifier_)));
  url.setQuery(query);
  stage_ = Stage::Browser;
  operationTimer_.start(options_.signInTimeoutMs);
  emit authorizationRequired(url);
}

void GoogleProvider::check(const Accounts::ResolvedAccount &account,
                           const Accounts::Credential &credential) {
  checkAuthorization({}, account, account.grantedScopes, credential);
}

void GoogleProvider::checkService(const QString &serviceKind, const Accounts::ResolvedAccount &account,
                                   const QStringList &grantedScopes, const Accounts::Credential &credential) {
  if (serviceScope(serviceKind).isEmpty()) {
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  checkAuthorization(serviceKind, account, grantedScopes, credential);
}

void GoogleProvider::checkAuthorization(const QString &serviceKind, const Accounts::ResolvedAccount &account,
                                         const QStringList &grantedScopes, const Accounts::Credential &credential) {
  cancel();
  if (!configured() || account.clientId != options_.clientId) {
    emit failed(QStringLiteral("provider-unavailable"));
    return;
  }
  if (account.providerId != QStringLiteral("google") ||
      account.server != QStringLiteral("https://accounts.google.com") ||
      !identityText(account.identity, 255) ||
      (serviceKind.isEmpty() ? !Accounts::validGoogleScopes(grantedScopes)
                             : grantedScopes != requestedServiceScopes(serviceKind)) ||
      credential.providerId != QStringLiteral("google") ||
      !credential.loginName.isEmpty() || !credential.password.isEmpty() ||
      !printable(credential.refreshToken, 16384) ||
      (!credential.nonce.isEmpty() && !printable(credential.nonce.toUtf8(), 1024)) ||
      !printable(credential.oidcNonce.toUtf8(), 128) ||
      (credential.issuer != QStringLiteral("https://accounts.google.com") &&
       credential.issuer != QStringLiteral("accounts.google.com")) ||
      !GoogleCrypto::isValidDpopPrivateKey(credential.dpopKey)) {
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

void GoogleProvider::cancel() {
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
  clear(credential_.password); clear(credential_.refreshToken); clear(credential_.dpopKey);
  clear(credential_.nonce); clear(credential_.oidcNonce);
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
  nonceRetries_ = 0;
}

void GoogleProvider::request(Stage stage) {
  stage_ = stage;
  if (!network_) {
    fail(QStringLiteral("network"));
    return;
  }
  const auto generation = generation_;
  const QUrl url(stage == Stage::ServiceProbe
      ? QUrl(serviceKind_ == QStringLiteral("calendar")
          ? QStringLiteral("https://www.googleapis.com/calendar/v3/users/me/calendarList?maxResults=1&fields=items(id,summary)")
          : serviceKind_ == QStringLiteral("email")
          ? QStringLiteral("https://gmail.googleapis.com/gmail/v1/users/me/profile")
          : QStringLiteral("https://www.googleapis.com/drive/v3/about?fields=user(permissionId,displayName),storageQuota(limit,usage)"))
      : QUrl(QString::fromLatin1(stage == Stage::Token ? tokenEndpoint
                                 : stage == Stage::Keys ? keysEndpoint : userInfoEndpoint)));
  auto request = OAuthProviderUtils::request(url, options_.requestTimeoutMs);
  if (stage == Stage::Token) {
    auto proof = GoogleCrypto::dpopProof(credential_.dpopKey,
                                        refresh_ ? QByteArray{} : code_,
                                        credential_.nonce.toLatin1());
    if (proof.isEmpty()) {
      fail(QStringLiteral("invalid-credentials"));
      return;
    }
    request.setRawHeader("DPoP", proof);
    clear(proof);
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    QByteArray payload = "client_id=" + QUrl::toPercentEncoding(options_.clientId);
    if (!options_.clientSecret.isEmpty())
      payload += "&client_secret=" + QUrl::toPercentEncoding(options_.clientSecret);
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

void GoogleProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes)
    fail(QStringLiteral("invalid-response"));
}

void GoogleProvider::finish(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply)
    return;
  requestTimer_.stop();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto error = reply->error();
  const bool redirected = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
  const auto nonce = reply->rawHeader("DPoP-Nonce");
  const auto freshness = cacheLifetime(reply->rawHeader("Cache-Control"), reply->rawHeader("Age"));
  const auto contentType = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray()
                               .split(';').front().trimmed().toLower();
  reply_.clear();
  reply->disconnect(this);
  reply->deleteLater();
  if (redirected || (status >= 300 && status < 400)) {
    fail(QStringLiteral("unsafe-endpoint"));
    return;
  }
  if (error == QNetworkReply::SslHandshakeFailedError) {
    fail(QStringLiteral("tls"));
    return;
  }
  if (status == 429 || status >= 500) {
    fail(QStringLiteral("server-unavailable"));
    return;
  }
  if (status == 401 || status == 403) {
    fail(QStringLiteral("credentials-rejected"));
    return;
  }
  // OAuth errors have an HTTP 400 response even when Qt reports a content error.
  // A transport failure, in contrast, need not have JSON or a Content-Type.
  if (error != QNetworkReply::NoError && !(stage_ == Stage::Token && status == 400)) {
    fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out")
                                            : QStringLiteral("network"));
    return;
  }
  if (contentType != "application/json") {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto parsed = Components::parseStrictJsonObject(body_, {maximumResponseBytes, 8});
  if (!parsed) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto &object = *parsed.value;
  if (stage_ == Stage::Token && status == 400) {
    const auto oauthError = object.value(QStringLiteral("error")).toString();
    if (oauthError == QStringLiteral("use_dpop_nonce") && nonceRetries_ == 0 &&
        printable(nonce, 1024)) {
      ++nonceRetries_;
      credential_.nonce = QString::fromLatin1(nonce);
      request(Stage::Token);
      return;
    }
    fail(oauthError == QStringLiteral("invalid_grant") ? QStringLiteral("credentials-rejected")
         : oauthError == QStringLiteral("invalid_client") ? QStringLiteral("provider-unavailable")
                                                          : QStringLiteral("invalid-response"));
    return;
  }
  if (status != 200) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  if (stage_ == Stage::Token) {
    acceptTokens(object, nonce);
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
    const auto verified = object.value(QStringLiteral("email_verified"));
    if (!subject.isString() || !identityText(subject.toString(), 255) ||
        (!email.isUndefined() && (!email.isString() || !identityText(email.toString(), 256))) ||
        (!verified.isUndefined() && !verified.isBool())) {
      fail(QStringLiteral("invalid-response"));
      return;
    }
    if (subject.toString() != identity_.subject) {
      fail(QStringLiteral("identity-mismatch"));
      return;
    }
    identity_.email = email.toString();
    identity_.emailVerified = !identity_.email.isEmpty() && verified.toBool();
    identity_.displayName = identity_.email.isEmpty() ? identity_.subject : identity_.email;
    completeIdentity();
  }
}

void GoogleProvider::acceptTokens(const QJsonObject &object, const QByteArray &nonce) {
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
  if (!access.isString() || !printable(access.toString().toUtf8(), 8192) ||
      !tokenType.isString() || tokenType.toString().compare(QStringLiteral("Bearer"), Qt::CaseInsensitive) != 0 ||
      !expires.isDouble() || expires.toDouble() <= 0 || expires.toDouble() > 86400 ||
      std::floor(expires.toDouble()) != expires.toDouble() ||
      (!nonce.isEmpty() && !printable(nonce, 1024)) ||
      (!refresh_ && nonce.isEmpty()) ||
      (!id.isUndefined() && (!id.isString() || !printable(id.toString().toUtf8(), 32768))) ||
      (!refresh.isUndefined() && (!refresh.isString() || !printable(refresh.toString().toUtf8(), 16384))) ||
      (!refresh_ && (id.isUndefined() || refresh.isUndefined()))) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  if (!granted.isUndefined()) {
    scopes_ = granted.isString() ? scopes(granted.toString(), serviceKind_) : QStringList{};
  } else if (!refresh_) {
    scopes_.clear();
  }
  if (serviceKind_.isEmpty() ? !Accounts::validGoogleScopes(scopes_)
                             : scopes_ != requestedServiceScopes(serviceKind_)) {
    fail(QStringLiteral("insufficient-scope"));
    return;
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
  if (!nonce.isEmpty())
    credential_.nonce = QString::fromLatin1(nonce);
  clear(code_);
  clear(verifier_);
  clear(body_);
  if (idToken_.isEmpty()) {
    request(Stage::UserInfo);
  } else if (trustedKeys_.isEmpty() || keysExpiry_.hasExpired()) {
    request(Stage::Keys);
  } else {
    verifyIdentity();
  }
}

void GoogleProvider::verifyIdentity() {
  QString error;
  GoogleCrypto::Identity verified;
  if (!GoogleCrypto::verifyIdToken(idToken_, trustedKeys_, context_, &verified, &error)) {
    if (error == QStringLiteral("unknown-key") && !fetchedKeys_) {
      request(Stage::Keys);
      return;
    }
    if (fetchedKeys_)
      keysExpiry_ = QDeadlineTimer(0);
    fail(QStringLiteral("invalid-response"));
    return;
  }
  identity_ = verified;
  const bool matchingIssuer = identity_.issuer == expectedIssuer_ ||
      (expectedIssuer_ == QStringLiteral("https://accounts.google.com") &&
       identity_.issuer == QStringLiteral("accounts.google.com"));
  if (!expectedSubject_.isEmpty() &&
      (identity_.subject != expectedSubject_ || !matchingIssuer)) {
    fail(QStringLiteral("identity-mismatch"));
    return;
  }
  credential_.issuer = identity_.issuer;
  clear(idToken_);
  if (identity_.email.isEmpty())
    request(Stage::UserInfo);
  else
    completeIdentity();
}

void GoogleProvider::completeIdentity() {
  if (serviceKind_.isEmpty()) complete();
  // Contacts verifies access during address book discovery before saving.
  else if (contactsService(serviceKind_)) completeService({});
  else request(Stage::ServiceProbe);
}

void GoogleProvider::completeService(const QJsonObject &object) {
  Accounts::RegisteredServiceDetails details;
  const bool contacts = contactsService(serviceKind_);
  if (contacts) {
    details.resourceId = identity_.subject;
    details.displayName = QStringLiteral("Contacts");
    details.authorizedOperations = {QStringLiteral("read")};
    if (serviceKind_ == u"contacts")
      details.authorizedOperations.append(QStringLiteral("write"));
  } else if (serviceKind_ == QStringLiteral("calendar")) {
    const auto items = object.value(QStringLiteral("items"));
    if (!items.isUndefined() && !items.isArray()) { fail(QStringLiteral("invalid-response")); return; }
    const auto rows = items.toArray();
    if (rows.size() > 1 || (!rows.isEmpty() && !rows.first().isObject())) {
      fail(QStringLiteral("invalid-response")); return;
    }
    if (!rows.isEmpty()) {
      const auto row = rows.first().toObject();
      details.resourceId = row.value(QStringLiteral("id")).toString();
      details.displayName = row.value(QStringLiteral("summary")).toString();
      if (!identityText(details.resourceId, 1024) ||
          (!details.displayName.isEmpty() && !displayText(details.displayName))) {
        fail(QStringLiteral("invalid-response")); return;
      }
    }
    details.authorizedOperations = {QStringLiteral("read"), QStringLiteral("write")};
  } else if (serviceKind_ == QStringLiteral("email")) {
    details.resourceId = object.value(QStringLiteral("emailAddress")).toString();
    if (!identityText(details.resourceId, 256)) { fail(QStringLiteral("invalid-response")); return; }
    details.displayName = details.resourceId;
    details.authorizedOperations = {QStringLiteral("read"), QStringLiteral("send"), QStringLiteral("write")};
  } else {
    const auto user = object.value(QStringLiteral("user"));
    if (!user.isObject()) { fail(QStringLiteral("invalid-response")); return; }
    details.resourceId = user.toObject().value(QStringLiteral("permissionId")).toString();
    details.displayName = user.toObject().value(QStringLiteral("displayName")).toString();
    if (!identityText(details.resourceId, 256) ||
        (!details.displayName.isEmpty() && !displayText(details.displayName))) {
      fail(QStringLiteral("invalid-response")); return;
    }
    details.authorizedOperations = {QStringLiteral("read"), QStringLiteral("write")};
  }
  Accounts::RegisteredServiceAuthorization authorization;
  authorization.providerId = QStringLiteral("google");
  authorization.identity = identity_.subject;
  authorization.accountDisplayName = identity_.email.isEmpty() ? identity_.subject : identity_.email;
  authorization.emailVerified = identity_.emailVerified;
  authorization.grantedScopes = scopes_;
  authorization.credential = credential_;
  authorization.serviceKind = contacts ? QStringLiteral("contacts") : serviceKind_;
  authorization.adapter = contacts ? QStringLiteral("google-people-api")
      : serviceKind_ == QStringLiteral("calendar") ? QStringLiteral("google-calendar-api")
      : serviceKind_ == QStringLiteral("email") ? QStringLiteral("gmail-api") : QStringLiteral("google-drive-api");
  authorization.details = details;
  if (contacts || (refresh_ && (serviceKind_ == "email" || serviceKind_ == "files"))) {
    authorization.mailAccessToken = std::move(accessToken_);
    authorization.mailAccessExpiresAtUnixMs = accessExpiresAtUnixMs_;
  }
  cancel();
  emit serviceAuthorized(authorization);
  clear(authorization.mailAccessToken);
  clear(authorization.credential.refreshToken); clear(authorization.credential.dpopKey);
  clear(authorization.credential.nonce); clear(authorization.credential.oidcNonce);
}

void GoogleProvider::complete() {
  const auto subject = identity_.subject;
  const auto displayName = identity_.email.isEmpty() ? identity_.subject : identity_.email;
  const auto verified = identity_.emailVerified;
  const auto scopes = scopes_;
  auto credential = credential_;
  cancel();
  emit authenticated(subject, displayName, verified, scopes, credential);
  clear(credential.refreshToken); clear(credential.dpopKey);
  clear(credential.nonce); clear(credential.oidcNonce);
}

void GoogleProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}
} // namespace HyprShelld
