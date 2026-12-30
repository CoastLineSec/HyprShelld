#include "nextcloud_provider.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace HyprShelld {
namespace {

constexpr qsizetype maximumResponseBytes = 128 * 1024;
constexpr qsizetype maximumUrlLength = 4096;
constexpr qsizetype maximumServerLength = 2048;
constexpr qsizetype maximumIdentityLength = 1024;
constexpr qsizetype maximumDisplayNameLength = 256;
constexpr qsizetype maximumCredentialLength = 4096;

bool boundedText(const QString &text, qsizetype maximum) {
  if (text.isEmpty() || text.size() > maximum || text.trimmed().isEmpty() ||
      !text.isValidUtf16())
    return false;
  for (const auto character : text) {
    if (character.isNull() || character.category() == QChar::Other_Control ||
        character.category() == QChar::Other_Format ||
        character == QChar::LineSeparator ||
        character == QChar::ParagraphSeparator)
      return false;
  }
  return true;
}

bool safePath(const QUrl &url) {
  const auto encoded = url.path(QUrl::FullyEncoded).toLower();
  // Reject encoded separators and double encodings rather than relying on a
  // reverse proxy to normalize them identically to QUrl.
  if (encoded.contains(QStringLiteral("%2f")) ||
      encoded.contains(QStringLiteral("%5c")) ||
      encoded.contains(QStringLiteral("%25")))
    return false;
  const auto path = url.path(QUrl::FullyDecoded);
  if (path.contains(QLatin1Char('\\')) || path.contains(QStringLiteral("//")))
    return false;
  for (const auto &part : path.split(QLatin1Char('/'))) {
    if (part == QStringLiteral(".") || part == QStringLiteral(".."))
      return false;
  }
  return path.isEmpty() || boundedText(path, maximumUrlLength);
}

bool safeHttpsUrl(const QUrl &url) {
  return url.isValid() && !url.isRelative() &&
         url.scheme() == QStringLiteral("https") && !url.host().isEmpty() &&
         url.userInfo().isEmpty() && !url.hasFragment() &&
         url.toEncoded().size() <= maximumUrlLength &&
         url.port(443) > 0 && safePath(url);
}

bool temporaryFailure(QNetworkReply::NetworkError error) {
  switch (error) {
  case QNetworkReply::ConnectionRefusedError:
  case QNetworkReply::RemoteHostClosedError:
  case QNetworkReply::HostNotFoundError:
  case QNetworkReply::TimeoutError:
  case QNetworkReply::OperationCanceledError: // Qt transfer timeout. Explicit cancel disconnects first.
  case QNetworkReply::TemporaryNetworkFailureError:
  case QNetworkReply::NetworkSessionFailedError:
  case QNetworkReply::UnknownNetworkError:
  case QNetworkReply::ProxyConnectionRefusedError:
  case QNetworkReply::ProxyConnectionClosedError:
  case QNetworkReply::ProxyNotFoundError:
  case QNetworkReply::ProxyTimeoutError:
    return true;
  default:
    return false;
  }
}

// Retry-After is either a delay in seconds or an absolute HTTP date.
// Saturate long delays at the sign-in deadline instead of overflowing.
int minimumWait(const QByteArray &header, int remainingMs) {
  if (header.isEmpty())
    return 0;
  int delay = 0;
  for (const auto ch : header) {
    if (ch < '0' || ch > '9') {
      // Qt's RFC parser expects a numeric offset for the HTTP GMT suffix.
      if (!header.endsWith(" GMT"))
        return 0;
      const auto retryAt = QDateTime::fromString(
          QString::fromLatin1(header.chopped(3)) + QStringLiteral("+0000"), Qt::RFC2822Date);
      return retryAt.isValid() ? int(qBound<qint64>(
          qint64(0), QDateTime::currentDateTimeUtc().msecsTo(retryAt), qint64(remainingMs))) : 0;
    }
    delay = qMin(remainingMs, delay * 10 + (ch - '0') * 1000);
  }
  return delay;
}

bool credentialsValid(const QString &loginName, const QString &password) {
  return boundedText(loginName, maximumIdentityLength) &&
         !loginName.contains(QLatin1Char(':')) &&
         boundedText(password, maximumCredentialLength);
}

void clear(QString &text) {
  text.fill(QChar(0));
  text.clear();
}

void clear(QByteArray &bytes) {
  bytes.fill('\0');
  bytes.clear();
}

} // namespace

NextcloudProvider::NextcloudProvider(QObject *parent)
    : NextcloudProvider(nullptr, Options{}, parent) {}

NextcloudProvider::NextcloudProvider(QNetworkAccessManager *network,
                                     Options options, QObject *parent)
    : QObject(parent), network_(network), options_(options) {
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.signInTimeoutMs = qBound(1, options_.signInTimeoutMs, 20 * 60 * 1000);
  options_.pollIntervalMs = qBound(1, options_.pollIntervalMs, 30000);
  requestTimer_.setSingleShot(true);
  signInTimer_.setSingleShot(true);
  pollTimer_.setSingleShot(true);
  signInTimer_.setTimerType(Qt::PreciseTimer);
  pollTimer_.setTimerType(Qt::PreciseTimer);
  connect(&requestTimer_, &QTimer::timeout, this, [this] {
    if (reply_ && newSignIn_ && stage_ != Stage::Begin)
      finish(reply_.data(), generation_, true);
    else
      fail(QStringLiteral("timed-out"));
  });
  connect(&signInTimer_, &QTimer::timeout, this,
          [this] { fail(QStringLiteral("timed-out")); });
  connect(&pollTimer_, &QTimer::timeout, this, [this] {
    if (newSignIn_ && !reply_ && (stage_ == Stage::Poll || stage_ == Stage::Identity))
      request(stage_);
  });
}

NextcloudProvider::~NextcloudProvider() { cancel(); }

QString NextcloudProvider::canonicalServer(const QString &server) {
  if (server.size() > maximumServerLength)
    return {};
  QUrl url(server.trimmed(), QUrl::StrictMode);
  if (!safeHttpsUrl(url) || url.hasQuery())
    return {};
  auto path = url.path();
  if (path.endsWith(QLatin1Char('/')))
    path.chop(1);
  url.setPath(path);
  if (url.port() == 443)
    url.setPort(-1);
  const auto canonical = url.toString(QUrl::FullyEncoded);
  return canonical.size() <= maximumServerLength ? canonical : QString{};
}

bool NextcloudProvider::busy() const { return stage_ != Stage::Idle; }

void NextcloudProvider::begin(const QString &server) {
  cancel();
  server_ = canonicalServer(server);
  if (server_.isEmpty()) {
    emit failed(QStringLiteral("invalid-server"));
    return;
  }
  newSignIn_ = true;
  retryDelayMs_ = options_.pollIntervalMs;
  signInTimer_.start(options_.signInTimeoutMs);
  request(Stage::Begin);
}

void NextcloudProvider::check(const QString &server, const QString &loginName,
                             const QString &appPassword) {
  cancel();
  server_ = canonicalServer(server);
  if (server_.isEmpty()) {
    emit failed(QStringLiteral("invalid-server"));
    return;
  }
  if (!credentialsValid(loginName, appPassword)) {
    server_.clear();
    emit failed(QStringLiteral("invalid-credentials"));
    return;
  }
  loginName_ = loginName;
  password_ = appPassword;
  request(Stage::Identity);
}

void NextcloudProvider::cancel() {
  ++generation_;
  requestTimer_.stop();
  signInTimer_.stop();
  pollTimer_.stop();
  stage_ = Stage::Idle;
  if (reply_) {
    auto *reply = reply_.data();
    reply_.clear();
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  clearSensitive();
  server_.clear();
  newSignIn_ = false;
}

void NextcloudProvider::clearSensitive() {
  clear(body_);
  clear(pollToken_);
  clear(loginName_);
  clear(password_);
  pollEndpoint_.clear();
}

bool NextcloudProvider::sameInstanceEndpoint(const QUrl &url) const {
  const QUrl base(server_);
  return safeHttpsUrl(url) && url.host() == base.host() &&
         url.port(443) == base.port(443) &&
         url.path(QUrl::FullyDecoded)
             .startsWith(base.path(QUrl::FullyDecoded) + QLatin1Char('/'));
}

void NextcloudProvider::waitForRetry(int minimumWaitMs, bool normalPoll) {
  clear(body_);
  if (normalPoll)
    retryDelayMs_ = options_.pollIntervalMs;
  const int waitMs = qMax(retryDelayMs_, minimumWaitMs);
  if (!normalPoll)
    retryDelayMs_ = qMin(30000, retryDelayMs_ * 2);
  // The original sign-in timer remains responsible for the overall limit.
  if (waitMs < signInTimer_.remainingTime())
    pollTimer_.start(waitMs);
}

void NextcloudProvider::request(Stage stage) {
  stage_ = stage;
  if (newSignIn_ && signInTimer_.remainingTime() <= 0) {
    fail(QStringLiteral("timed-out"));
    return;
  }
  if (!network_) {
    fail(QStringLiteral("network"));
    return;
  }
  // Start each browser flow or saved-account check with a fresh connection.
  // Polls and identity retries within a sign-in may reuse that connection.
  if (stage == Stage::Begin || !newSignIn_)
    network_->clearConnectionCache();
  const auto generation = ++generation_;
  const QUrl url(stage == Stage::Begin
                     ? server_ + QStringLiteral("/index.php/login/v2")
                 : stage == Stage::Identity
                     ? server_ + QStringLiteral("/ocs/v1.php/cloud/user?format=json")
                     : pollEndpoint_.toString(QUrl::FullyEncoded));
  QNetworkRequest request(url);
  // An interrupted HTTP/2 session can outlive a network change in Qt.
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                       QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                       QNetworkRequest::AlwaysNetwork);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  request.setTransferTimeout(options_.requestTimeoutMs);
  request.setRawHeader("Accept", "application/json");
  request.setRawHeader("Accept-Encoding", "identity");
  request.setRawHeader("User-Agent", "HyprShelld Online Accounts");
  request.setRawHeader("Cache-Control", "no-store");
  QByteArray payload;
  if (stage == Stage::Identity) {
    auto credentials = loginName_.toUtf8() + ':' + password_.toUtf8();
    auto authorization = QByteArray("Basic ") + credentials.toBase64();
    request.setRawHeader("Authorization", authorization);
    request.setRawHeader("OCS-APIRequest", "true");
    reply_ = network_->get(request);
    clear(credentials);
    clear(authorization);
  } else {
    request.setRawHeader("Content-Type", "application/x-www-form-urlencoded");
    if (stage == Stage::Poll)
      payload = "token=" + QUrl::toPercentEncoding(pollToken_);
    reply_ = network_->post(request, payload);
    clear(payload);
  }
  clear(body_);
  auto *reply = reply_.data();
  reply->setReadBufferSize(maximumResponseBytes + 1);
  connect(reply, &QNetworkReply::readyRead, this,
          [this, reply, generation] { readAvailable(reply, generation); });
  connect(reply, &QNetworkReply::finished, this,
          [this, reply, generation] { finish(reply, generation); });
  connect(reply, &QNetworkReply::sslErrors, this,
          [this, reply, generation] {
            if (generation == generation_ && reply_ == reply)
              fail(QStringLiteral("tls"));
          });
  requestTimer_.start(options_.requestTimeoutMs);
}

void NextcloudProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes)
    fail(QStringLiteral("invalid-response"));
}

void NextcloudProvider::finish(QNetworkReply *reply, quint64 generation, bool timedOut) {
  if (generation != generation_ || reply_ != reply)
    return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply)
    return;
  requestTimer_.stop();
  const auto stage = stage_;
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto error = reply->error();
  const bool retryable = newSignIn_ && (stage == Stage::Poll || stage == Stage::Identity);
  const auto retryAfter = reply->rawHeader("Retry-After").trimmed();
  const bool redirected = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
  reply_.clear();
  reply->disconnect(this);
  if (timedOut)
    reply->abort();
  reply->deleteLater();

  if (newSignIn_ && signInTimer_.remainingTime() <= 0) {
    fail(QStringLiteral("timed-out"));
    return;
  }
  if (redirected || (status >= 300 && status < 400)) {
    fail(QStringLiteral("unsafe-endpoint"));
    return;
  }
  if (status == 401 || status == 403) {
    fail(QStringLiteral("credentials-rejected"));
    return;
  }
  if (retryable) {
    if (error == QNetworkReply::SslHandshakeFailedError) {
      fail(QStringLiteral("tls"));
      return;
    }
    const bool waiting = stage == Stage::Poll && status == 404;
    const bool normalPoll = waiting && !timedOut &&
        (error == QNetworkReply::NoError || error == QNetworkReply::ContentNotFoundError);
    if (normalPoll || status == 429 || (status >= 500 && status < 600) ||
        ((status == 0 || status == 200 || waiting) && (timedOut || temporaryFailure(error)))) {
      waitForRetry(minimumWait(retryAfter, signInTimer_.remainingTime()), normalPoll);
      return;
    }
  }
  if (status == 429 || status >= 500) {
    fail(QStringLiteral("server-unavailable"));
    return;
  }
  if (error != QNetworkReply::NoError) {
    fail(error == QNetworkReply::SslHandshakeFailedError
             ? QStringLiteral("tls")
         : error == QNetworkReply::TimeoutError
             ? QStringLiteral("timed-out")
             : QStringLiteral("network"));
    return;
  }
  if (status != 200) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  QJsonParseError parseError;
  const auto document = QJsonDocument::fromJson(body_, &parseError);
  clear(body_);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto object = document.object();
  if (stage == Stage::Begin) {
    const auto poll = object.value(QStringLiteral("poll")).toObject();
    const auto loginText = object.value(QStringLiteral("login")).toString();
    const auto pollText = poll.value(QStringLiteral("endpoint")).toString();
    const QUrl login(loginText, QUrl::StrictMode);
    const QUrl endpoint(pollText, QUrl::StrictMode);
    const auto token = poll.value(QStringLiteral("token")).toString();
    if (!sameInstanceEndpoint(login) || !sameInstanceEndpoint(endpoint)) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    if (!boundedText(token, maximumCredentialLength)) {
      fail(QStringLiteral("invalid-response"));
      return;
    }
    pollToken_ = token;
    pollEndpoint_ = endpoint;
    stage_ = Stage::Poll;
    emit authorizationRequired(login);
    if (generation == generation_ && stage_ == Stage::Poll)
      pollTimer_.start(0);
    return;
  }
  if (stage == Stage::Poll) {
    const auto returnedServer = canonicalServer(object.value(QStringLiteral("server")).toString());
    if (returnedServer.isEmpty() || returnedServer != server_) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    loginName_ = object.value(QStringLiteral("loginName")).toString();
    password_ = object.value(QStringLiteral("appPassword")).toString();
    clear(pollToken_);
    pollEndpoint_.clear();
    if (!credentialsValid(loginName_, password_)) {
      fail(QStringLiteral("invalid-response"));
      return;
    }
    retryDelayMs_ = options_.pollIntervalMs;
    request(Stage::Identity);
    return;
  }
  const auto ocs = object.value(QStringLiteral("ocs")).toObject();
  const auto meta = ocs.value(QStringLiteral("meta")).toObject();
  const auto data = ocs.value(QStringLiteral("data")).toObject();
  const auto code = meta.value(QStringLiteral("statuscode")).toInt();
  if (code == 997 || code == 401 || code == 403) {
    fail(QStringLiteral("credentials-rejected"));
    return;
  }
  const auto identity = data.value(QStringLiteral("id")).toString();
  auto displayName = data.value(QStringLiteral("display-name")).toString();
  if (displayName.isEmpty())
    displayName = data.value(QStringLiteral("displayname")).toString();
  if ((code != 100 && code != 200) ||
      meta.value(QStringLiteral("status")).toString() != QStringLiteral("ok") ||
      !boundedText(identity, maximumIdentityLength) ||
      (!displayName.isEmpty() && !boundedText(displayName, maximumDisplayNameLength))) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  if (displayName.isEmpty())
    displayName = identity.size() <= maximumDisplayNameLength ? identity : QString{};
  const auto server = server_;
  auto loginName = loginName_;
  auto password = password_;
  const bool newSignIn = newSignIn_;
  cancel();
  if (newSignIn)
    emit authenticated(server, loginName, password, identity, displayName);
  else
    emit checked(identity, displayName);
  clear(loginName);
  clear(password);
}

void NextcloudProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}

} // namespace HyprShelld
