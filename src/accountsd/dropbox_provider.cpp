#include "dropbox_provider.h"
#include "dropbox_registration.h"
#include "oauth_crypto.h"
#include "oauth_provider_utils.h"
#include "component/strict_json.h"

#include <QJsonObject>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>

#include <cmath>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 128 * 1024;
constexpr auto authorizationEndpoint = "https://www.dropbox.com/oauth2/authorize";
constexpr auto tokenEndpoint = "https://api.dropbox.com/oauth2/token";
constexpr auto accountEndpoint = "https://api.dropboxapi.com/2/users/get_current_account";
constexpr auto cursorEndpoint = "https://api.dropboxapi.com/2/files/list_folder/get_latest_cursor";
constexpr auto issuer = "https://api.dropboxapi.com";
constexpr auto scopeText = "account_info.read files.metadata.read files.content.read files.content.write";
using OAuthProviderUtils::clear;
using OAuthProviderUtils::printable;

QStringList scopes() {
  return {QStringLiteral("account_info.read"), QStringLiteral("files.metadata.read"),
          QStringLiteral("files.content.read"), QStringLiteral("files.content.write")};
}

bool exactScopes(const QStringList &values) {
  if (values.size() != 4) return false;
  for (const auto &scope : scopes()) if (values.count(scope) != 1) return false;
  return true;
}

bool accountId(const QString &value) {
  static const QRegularExpression pattern(QStringLiteral("\\Adbid:[A-Za-z0-9_-]{1,255}\\z"));
  return pattern.match(value).hasMatch();
}

bool namespaceId(const QString &value) {
  static const QRegularExpression pattern(QStringLiteral("\\A[0-9]{1,64}\\z"));
  return pattern.match(value).hasMatch();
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
  const auto code = object.value(QStringLiteral("error")).toString();
  if (code == QStringLiteral("invalid_grant")) return QStringLiteral("credentials-rejected");
  if (code == QStringLiteral("invalid_client") || code == QStringLiteral("unauthorized_client"))
    return QStringLiteral("provider-unavailable");
  if (code == QStringLiteral("access_denied")) return QStringLiteral("authorization-denied");
  if (code == QStringLiteral("invalid_scope")) return QStringLiteral("insufficient-scope");
  if (code == QStringLiteral("temporarily_unavailable") || code == QStringLiteral("server_error"))
    return QStringLiteral("server-unavailable");
  return QStringLiteral("invalid-response");
}
} // namespace

DropboxProvider::DropboxProvider(QObject *parent)
    : DropboxProvider(nullptr,
        {QString::fromUtf8(HYPRSHELLD_DROPBOX_CLIENT_ID), 15000,
         10 * 60 * 1000, HYPRSHELLD_DROPBOX_REDIRECT_PORT}, parent) {}

DropboxProvider::DropboxProvider(QNetworkAccessManager *network, Options options, QObject *parent)
    : QObject(parent), network_(network), options_(std::move(options)) {
  if (!network_) network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.signInTimeoutMs = qBound(1, options_.signInTimeoutMs, 10 * 60 * 1000);
  requestTimer_.setSingleShot(true);
  operationTimer_.setSingleShot(true);
  connect(&requestTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&operationTimer_, &QTimer::timeout, this, [this] { fail(QStringLiteral("timed-out")); });
  connect(&callback_, &GoogleCallback::failed, this, &DropboxProvider::fail);
  connect(&callback_, &GoogleCallback::received, this, [this](const QByteArray &code) {
    if (stage_ != Stage::Browser) return;
    code_ = code;
    request(Stage::Token);
  });
}

DropboxProvider::~DropboxProvider() { cancel(); }
bool DropboxProvider::configured() const {
  if (options_.clientId.isEmpty() || options_.clientId.size() > 256 ||
      options_.redirectPort < 1024) return false;
  for (const auto character : options_.clientId)
    if (character.unicode() < 0x21 || character.unicode() > 0x7e) return false;
  return true;
}
bool DropboxProvider::busy() const { return stage_ != Stage::Idle; }

void DropboxProvider::beginService(const QString &expectedIdentity) {
  cancel();
  if (!configured()) { emit failed(QStringLiteral("provider-unavailable")); return; }
  if (!expectedIdentity.isEmpty() && !accountId(expectedIdentity)) {
    emit failed(QStringLiteral("invalid-credentials")); return;
  }
  const auto state = OAuthCrypto::randomUrlToken();
  verifier_ = OAuthCrypto::randomUrlToken();
  if (state.isEmpty() || verifier_.isEmpty()) { fail(QStringLiteral("invalid-credentials")); return; }
  redirect_ = callback_.start(state, options_.signInTimeoutMs, 2000,
                              GoogleCallback::Provider::Dropbox,
                              options_.redirectPort);
  if (redirect_.isEmpty()) { fail(QStringLiteral("callback-unavailable")); return; }
  expectedIdentity_ = expectedIdentity;
  credential_.providerId = QStringLiteral("dropbox");
  credential_.issuer = QString::fromLatin1(issuer);
  credential_.clientId = options_.clientId;
  QUrl url(QString::fromLatin1(authorizationEndpoint));
  const QByteArray query = "client_id=" + QUrl::toPercentEncoding(options_.clientId) +
      "&redirect_uri=" + redirect_.toEncoded().toPercentEncoding() +
      "&response_type=code&token_access_type=offline&scope=" + QByteArray(scopeText).toPercentEncoding() +
      "&state=" + state.toPercentEncoding() +
      "&code_challenge_method=S256&code_challenge=" + OAuthCrypto::pkceChallenge(verifier_).toPercentEncoding();
  url.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
  stage_ = Stage::Browser;
  operationTimer_.start(options_.signInTimeoutMs);
  emit authorizationRequired(url);
}

void DropboxProvider::checkService(const Accounts::ResolvedAccount &account,
                                   const Accounts::Credential &credential) {
  cancel();
  if (!configured() || account.clientId != options_.clientId) {
    emit failed(QStringLiteral("provider-unavailable")); return;
  }
  if (account.providerId != QStringLiteral("dropbox") || account.server != QString::fromLatin1(issuer) ||
      !accountId(account.identity) || !exactScopes(account.grantedScopes) ||
      credential.providerId != QStringLiteral("dropbox") || credential.issuer != account.server ||
      credential.clientId != options_.clientId || credential.identity != account.identity ||
      !credential.loginName.isEmpty() || !credential.password.isEmpty() || !credential.dpopKey.isEmpty() ||
      !credential.nonce.isEmpty() || !credential.oidcNonce.isEmpty() ||
      !printable(credential.refreshToken, 16384)) {
    emit failed(QStringLiteral("invalid-credentials")); return;
  }
  credential_ = credential;
  expectedIdentity_ = account.identity;
  refresh_ = true;
  operationTimer_.start(qMin(options_.signInTimeoutMs, 60000));
  request(Stage::Token);
}

void DropboxProvider::cancel() {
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
  redirect_.clear();
  expectedIdentity_.clear(); tokenIdentity_.clear(); identity_.clear(); displayName_.clear(); rootNamespace_.clear();
  refresh_ = false;
}

void DropboxProvider::request(Stage stage) {
  stage_ = stage;
  if (!network_) { fail(QStringLiteral("network")); return; }
  const auto generation = generation_;
  const auto endpoint = stage == Stage::Token ? tokenEndpoint : stage == Stage::Account ? accountEndpoint : cursorEndpoint;
  auto request = OAuthProviderUtils::request(QUrl(QString::fromLatin1(endpoint)), options_.requestTimeoutMs);
  QByteArray payload;
  if (stage == Stage::Token) {
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    payload = "client_id=" + QUrl::toPercentEncoding(options_.clientId);
    if (refresh_) payload += "&grant_type=refresh_token&refresh_token=" + credential_.refreshToken.toPercentEncoding();
    else payload += "&grant_type=authorization_code&code=" + code_.toPercentEncoding() +
                    "&redirect_uri=" + redirect_.toEncoded().toPercentEncoding() +
                    "&code_verifier=" + verifier_.toPercentEncoding();
  } else {
    request.setRawHeader("Content-Type", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + accessToken_);
    if (stage == Stage::Cursor) payload = "{\"path\":\"\",\"recursive\":false}";
  }
  reply_ = network_->post(request, payload);
  clear(payload);
  clear(body_);
  auto *reply = reply_.data();
  if (!reply) { fail(QStringLiteral("network")); return; }
  reply->setReadBufferSize(maximumResponseBytes + 1);
  connect(reply, &QNetworkReply::readyRead, this, [this, reply, generation] { readAvailable(reply, generation); });
  connect(reply, &QNetworkReply::finished, this, [this, reply, generation] { finish(reply, generation); });
  connect(reply, &QNetworkReply::sslErrors, this, [this, generation] {
    if (generation == generation_) fail(QStringLiteral("tls"));
  });
  requestTimer_.start(options_.requestTimeoutMs);
}

void DropboxProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply) return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes) fail(QStringLiteral("invalid-response"));
}

void DropboxProvider::finish(QNetworkReply *reply, quint64 generation) {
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
  const auto parsed = Components::parseStrictJsonObject(body_, {maximumResponseBytes, 10});
  if (!parsed) { fail(QStringLiteral("invalid-response")); return; }
  if (tokenError) { fail(oauthFailure(*parsed.value)); return; }
  if (status != 200) { fail(QStringLiteral("invalid-response")); return; }
  if (stage_ == Stage::Token) acceptTokens(*parsed.value);
  else if (stage_ == Stage::Account) acceptAccount(*parsed.value);
  else if (stage_ == Stage::Cursor) acceptCursor(*parsed.value);
}

void DropboxProvider::acceptTokens(const QJsonObject &object) {
  const auto access = object.value(QStringLiteral("access_token"));
  const auto expiry = object.value(QStringLiteral("expires_in"));
  const auto type = object.value(QStringLiteral("token_type"));
  const auto scope = object.value(QStringLiteral("scope"));
  const auto identity = object.value(QStringLiteral("account_id"));
  const auto refresh = object.value(QStringLiteral("refresh_token"));
  // Dropbox documents decimal-string expiry and omits scope/account_id when
  // exchanging a reusable refresh token; the saved grant is bound above.
  bool validExpiry = false;
  if (expiry.isString()) {
    static const QRegularExpression digits(QStringLiteral("\\A[0-9]{1,5}\\z"));
    if (digits.match(expiry.toString()).hasMatch()) {
      const auto seconds = expiry.toString().toInt();
      validExpiry = seconds > 0 && seconds <= 86400;
    }
  } else if (expiry.isDouble()) {
    validExpiry = expiry.toDouble() > 0 && expiry.toDouble() <= 86400 &&
        std::floor(expiry.toDouble()) == expiry.toDouble();
  }
  if (!access.isString() || !printable(access.toString().toUtf8(), 16384) ||
      !type.isString() || type.toString().compare(QStringLiteral("Bearer"), Qt::CaseInsensitive) != 0 ||
      !validExpiry ||
      (!identity.isUndefined() && (!identity.isString() || !accountId(identity.toString()))) ||
      (!refresh_ && (!refresh.isString() || !printable(refresh.toString().toUtf8(), 16384))) ||
      (refresh_ && !refresh.isUndefined() && (!refresh.isString() || !printable(refresh.toString().toUtf8(), 16384)))) {
    fail(QStringLiteral("invalid-response")); return;
  }
  if ((!refresh_ && !scope.isString()) ||
      (!scope.isUndefined() && (!scope.isString() || !exactScopes(scope.toString().split(u' ', Qt::KeepEmptyParts))))) {
    fail(QStringLiteral("insufficient-scope")); return;
  }
  if (!refresh_ && identity.isUndefined()) { fail(QStringLiteral("invalid-response")); return; }
  if (!identity.isUndefined() && !expectedIdentity_.isEmpty() && identity.toString() != expectedIdentity_) {
    fail(QStringLiteral("identity-mismatch")); return;
  }
  tokenIdentity_ = identity.toString();
  accessToken_ = access.toString().toUtf8();
  if (accessToken_ == credential_.refreshToken || accessToken_ == refresh.toString().toUtf8()) {
    fail(QStringLiteral("invalid-response")); return;
  }
  accessExpiresAtUnixMs_ = QDateTime::currentMSecsSinceEpoch() + expiry.toVariant().toLongLong() * 1000;
  if (!refresh.isUndefined()) {
    clear(credential_.refreshToken);
    credential_.refreshToken = refresh.toString().toUtf8();
  }
  clear(code_); clear(verifier_); clear(body_);
  request(Stage::Account);
}

void DropboxProvider::acceptAccount(const QJsonObject &object) {
  const auto identity = object.value(QStringLiteral("account_id"));
  const auto root = object.value(QStringLiteral("root_info"));
  const auto name = object.value(QStringLiteral("name"));
  if (!identity.isString() || !accountId(identity.toString()) || !root.isObject() ||
      !namespaceId(root.toObject().value(QStringLiteral("root_namespace_id")).toString())) {
    fail(QStringLiteral("invalid-response")); return;
  }
  if ((!tokenIdentity_.isEmpty() && identity.toString() != tokenIdentity_) ||
      (!expectedIdentity_.isEmpty() && identity.toString() != expectedIdentity_)) {
    fail(QStringLiteral("identity-mismatch")); return;
  }
  identity_ = identity.toString();
  credential_.identity = identity_;
  rootNamespace_ = root.toObject().value(QStringLiteral("root_namespace_id")).toString();
  const auto displayed = name.isObject() ? name.toObject().value(QStringLiteral("display_name")).toString() : QString{};
  displayName_ = displayText(displayed) ? displayed : identity_;
  request(Stage::Cursor);
}

void DropboxProvider::acceptCursor(const QJsonObject &object) {
  const auto cursor = object.value(QStringLiteral("cursor"));
  if (!cursor.isString() || !printable(cursor.toString().toUtf8(), 16384)) {
    fail(QStringLiteral("invalid-response")); return;
  }
  Accounts::RegisteredServiceAuthorization result;
  result.providerId = QStringLiteral("dropbox");
  result.identity = identity_;
  result.accountDisplayName = displayName_;
  result.grantedScopes = scopes();
  result.credential = credential_;
  result.serviceKind = QStringLiteral("files");
  result.adapter = QStringLiteral("dropbox-files-api");
  result.details.resourceId = rootNamespace_;
  result.details.displayName = QStringLiteral("Dropbox");
  result.details.authorizedOperations = {QStringLiteral("read"), QStringLiteral("write")};
  if (refresh_) {
    result.mailAccessToken = std::move(accessToken_);
    result.mailAccessExpiresAtUnixMs = accessExpiresAtUnixMs_;
  }
  cancel();
  emit serviceAuthorized(result);
  clear(result.mailAccessToken);
  clear(result.credential.refreshToken);
}

void DropboxProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}

} // namespace HyprShelld
