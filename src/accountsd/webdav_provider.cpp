#include "webdav_provider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QXmlStreamReader>

#include <limits>
#include <optional>

namespace HyprShelld {
namespace {

constexpr qsizetype maximumOptionsBytes = 32 * 1024;
constexpr qsizetype maximumPropertiesBytes = 256 * 1024;
constexpr qsizetype maximumHeaderBytes = 8 * 1024;
constexpr auto dav = "DAV:";

bool boundedText(const QString &text, qsizetype maximum, bool empty = false) {
  if (text.size() > maximum || !text.isValidUtf16() ||
      (!empty && text.trimmed().isEmpty()))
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

void erase(QByteArray &value) {
  value.fill('\0');
  value.clear();
}

bool element(const QXmlStreamReader &xml, const char *space,
             const char *name) {
  return xml.namespaceUri() == QLatin1String(space) &&
         xml.name() == QLatin1String(name);
}

bool boundedXml(const QByteArray &body) {
  QXmlStreamReader xml(body);
  int depth = 0;
  int tokens = 0;
  while (!xml.atEnd()) {
    const auto token = xml.readNext();
    if (++tokens > 8192 || token == QXmlStreamReader::DTD ||
        token == QXmlStreamReader::EntityReference)
      return false;
    if (token == QXmlStreamReader::StartElement && ++depth > 32)
      return false;
    if (token == QXmlStreamReader::EndElement)
      --depth;
  }
  return !xml.hasError() && depth == 0;
}

int statusCode(const QString &value) {
  static const QRegularExpression status(
      QStringLiteral("\\AHTTP/1\\.[01] ([1-5][0-9]{2})(?: [^\\r\\n]*)?\\z"));
  const auto match = status.match(value.trimmed());
  return match.hasMatch() ? match.captured(1).toInt() : 0;
}

std::optional<quint64> unsignedDecimal(const QString &raw) {
  const auto value = raw.trimmed();
  if (value.isEmpty() || value.size() > 20)
    return std::nullopt;
  quint64 result = 0;
  for (const auto character : value) {
    if (!character.isDigit() || character.unicode() > '9')
      return std::nullopt;
    const auto digit = quint64(character.unicode() - '0');
    if (result > (std::numeric_limits<quint64>::max() - digit) / 10)
      return std::nullopt;
    result = result * 10 + digit;
  }
  return result;
}

struct RawProperties final {
  QSet<QString> present;
  QString displayName;
  QString quotaAvailable;
  QString quotaUsed;
  bool collection = false;
};

struct Properties final {
  QSet<QString> present;
  QString displayName;
  std::optional<quint64> quotaAvailable;
  std::optional<quint64> quotaUsed;
  bool collection = false;
};

struct Response final {
  QString href;
  Properties properties;
};

bool readProperties(QXmlStreamReader &xml, RawProperties &properties) {
  while (xml.readNextStartElement()) {
    QString key;
    if (element(xml, dav, "resourcetype"))
      key = QStringLiteral("type");
    else if (element(xml, dav, "displayname"))
      key = QStringLiteral("name");
    else if (element(xml, dav, "quota-available-bytes"))
      key = QStringLiteral("quota-available");
    else if (element(xml, dav, "quota-used-bytes"))
      key = QStringLiteral("quota-used");
    else {
      xml.skipCurrentElement();
      continue;
    }
    if (properties.present.contains(key))
      return false;
    properties.present.insert(key);
    if (key == QStringLiteral("type")) {
      while (xml.readNextStartElement()) {
        if (element(xml, dav, "collection")) {
          if (properties.collection ||
              !xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement)
                   .trimmed()
                   .isEmpty())
            return false;
          properties.collection = true;
        } else {
          xml.skipCurrentElement();
        }
      }
    } else {
      const auto value =
          xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement);
      if (key == QStringLiteral("name")) {
        if (!boundedText(value, 256, true))
          return false;
        properties.displayName = value.trimmed();
      } else {
        if (!boundedText(value, 64, true))
          return false;
        if (key == QStringLiteral("quota-available"))
          properties.quotaAvailable = value;
        else
          properties.quotaUsed = value;
      }
    }
  }
  return !xml.hasError();
}

bool merge(Properties &target, const RawProperties &source) {
  for (const auto &key : source.present) {
    if (target.present.contains(key))
      return false;
    target.present.insert(key);
    if (key == QStringLiteral("type")) {
      target.collection = source.collection;
    } else if (key == QStringLiteral("name")) {
      target.displayName = source.displayName;
    } else if (key == QStringLiteral("quota-available")) {
      target.quotaAvailable = unsignedDecimal(source.quotaAvailable);
      if (!target.quotaAvailable)
        return false;
    } else if (key == QStringLiteral("quota-used")) {
      target.quotaUsed = unsignedDecimal(source.quotaUsed);
      if (!target.quotaUsed)
        return false;
    }
  }
  return true;
}

bool propstat(QXmlStreamReader &xml, Properties &properties) {
  RawProperties candidate;
  bool haveProperties = false;
  int status = 0;
  while (xml.readNextStartElement()) {
    if (element(xml, dav, "prop")) {
      if (haveProperties || !readProperties(xml, candidate))
        return false;
      haveProperties = true;
    } else if (element(xml, dav, "status")) {
      if (status != 0)
        return false;
      status = statusCode(
          xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement));
      if (status == 0)
        return false;
    } else {
      xml.skipCurrentElement();
    }
  }
  if (xml.hasError() || !haveProperties || status == 0)
    return false;
  return status != 200 || merge(properties, candidate);
}

std::optional<Response> response(const QByteArray &body) {
  if (!boundedXml(body))
    return std::nullopt;
  QXmlStreamReader xml(body);
  if (!xml.readNextStartElement() || !element(xml, dav, "multistatus"))
    return std::nullopt;
  std::optional<Response> result;
  while (xml.readNextStartElement()) {
    if (!element(xml, dav, "response")) {
      xml.skipCurrentElement();
      continue;
    }
    if (result)
      return std::nullopt;
    Response current;
    int propstats = 0;
    while (xml.readNextStartElement()) {
      if (element(xml, dav, "href")) {
        if (!current.href.isEmpty())
          return std::nullopt;
        current.href =
            xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement)
                .trimmed();
        if (!boundedText(current.href, 4096))
          return std::nullopt;
      } else if (element(xml, dav, "propstat")) {
        if (++propstats > 16 || !propstat(xml, current.properties))
          return std::nullopt;
      } else {
        xml.skipCurrentElement();
      }
    }
    if (xml.hasError() || current.href.isEmpty() || propstats == 0)
      return std::nullopt;
    result = std::move(current);
  }
  while (!xml.atEnd())
    xml.readNext();
  if (xml.hasError() || !result)
    return std::nullopt;
  return result;
}

QUrl resolve(const QUrl &base, const QString &reference) {
  if (!boundedText(reference, 4096))
    return {};
  const QUrl input(reference, QUrl::StrictMode);
  if (!input.isValid() || input.hasQuery() || input.hasFragment() ||
      !input.userInfo().isEmpty())
    return {};
  const auto encodedPath = input.path(QUrl::FullyEncoded).toLower();
  if (encodedPath.contains(QStringLiteral("%2f")) ||
      encodedPath.contains(QStringLiteral("%5c")) ||
      encodedPath.contains(QStringLiteral("%25")))
    return {};
  const auto decodedPath = input.path(QUrl::FullyDecoded);
  if (!boundedText(decodedPath, 4096, true) ||
      decodedPath.contains(QLatin1Char('\\')) ||
      decodedPath.contains(QStringLiteral("//")))
    return {};
  for (const auto &segment : decodedPath.split(QLatin1Char('/'))) {
    if (segment == QStringLiteral(".") || segment == QStringLiteral(".."))
      return {};
  }
  auto url = base.resolved(input);
  if (url.port() == 443)
    url.setPort(-1);
  return url;
}

bool sameCollection(const QUrl &left, const QUrl &right) {
  if (left.scheme() != right.scheme() || left.host() != right.host() ||
      left.port(443) != right.port(443))
    return false;
  auto leftPath = left.path(QUrl::FullyDecoded);
  auto rightPath = right.path(QUrl::FullyDecoded);
  if (!leftPath.endsWith(QLatin1Char('/')))
    leftPath += QLatin1Char('/');
  if (!rightPath.endsWith(QLatin1Char('/')))
    rightPath += QLatin1Char('/');
  return leftPath == rightPath;
}

bool httpToken(const QByteArray &value) {
  if (value.isEmpty())
    return false;
  static const QByteArray punctuation("!#$%&'*+-.^_`|~");
  for (const auto character : value) {
    const auto byte = static_cast<unsigned char>(character);
    if (!((byte >= '0' && byte <= '9') ||
          (byte >= 'A' && byte <= 'Z') ||
          (byte >= 'a' && byte <= 'z') || punctuation.contains(character)))
      return false;
  }
  return true;
}

std::optional<QStringList> davCapabilities(const QByteArray &header) {
  if (header.isEmpty())
    return QStringList{};
  if (header.size() > maximumHeaderBytes)
    return std::nullopt;
  QSet<QString> values;
  const auto parts = header.split(',');
  if (parts.size() > 32)
    return std::nullopt;
  for (auto part : parts) {
    part = part.trimmed();
    if (part.isEmpty() || part.size() > 256)
      return std::nullopt;
    for (const auto character : part) {
      const auto byte = static_cast<unsigned char>(character);
      if (byte < 0x21 || byte > 0x7e)
        return std::nullopt;
    }
    values.insert(QString::fromLatin1(part));
  }
  QStringList result(values.begin(), values.end());
  result.sort();
  return result;
}

std::optional<QStringList> advertisedMethods(const QByteArray &header) {
  if (header.isEmpty())
    return QStringList{};
  if (header.size() > maximumHeaderBytes)
    return std::nullopt;
  static const QSet<QByteArray> retained{
      "COPY",     "DELETE",   "GET",      "HEAD",   "LOCK", "MKCOL",
      "MOVE",     "OPTIONS",  "PROPFIND", "PROPPATCH", "PUT", "UNLOCK"};
  QSet<QString> values;
  const auto parts = header.split(',');
  if (parts.size() > 64)
    return std::nullopt;
  for (auto part : parts) {
    part = part.trimmed();
    if (!httpToken(part) || part.size() > 32)
      return std::nullopt;
    part = part.toUpper();
    if (retained.contains(part))
      values.insert(QString::fromLatin1(part));
  }
  QStringList result(values.begin(), values.end());
  result.sort();
  return result;
}

QString encoded(const QUrl &url) { return url.toString(QUrl::FullyEncoded); }

} // namespace

WebDavProvider::WebDavProvider(QObject *parent)
    : WebDavProvider(nullptr, Options{}, parent) {}

WebDavProvider::WebDavProvider(QNetworkAccessManager *network, Options options,
                               QObject *parent)
    : QObject(parent), network_(network), options_(options) {
  qRegisterMetaType<WebDavDiscovery>();
  if (!network_)
    network_ = new QNetworkAccessManager(this);
  options_.requestTimeoutMs = qBound(1, options_.requestTimeoutMs, 15000);
  options_.operationTimeoutMs = qBound(1, options_.operationTimeoutMs, 60000);
  requestTimer_.setSingleShot(true);
  operationTimer_.setSingleShot(true);
  connect(&requestTimer_, &QTimer::timeout, this,
          [this] { fail(QStringLiteral("timed-out")); });
  connect(&operationTimer_, &QTimer::timeout, this,
          [this] { fail(QStringLiteral("timed-out")); });
}

WebDavProvider::~WebDavProvider() { cancel(); }

QString WebDavProvider::canonicalRoot(const QString &preset,
                                      const QString &server,
                                      const QString &loginName) {
  return canonicalWebDavRoot(preset, server, loginName);
}

bool WebDavProvider::busy() const { return stage_ != Stage::Idle; }

void WebDavProvider::start(const QString &preset, const QString &server,
                           const QString &loginName,
                           const QString &password) {
  cancel();
  discovery_.rootUrl = canonicalRoot(preset, server, loginName);
  if (discovery_.rootUrl.isEmpty()) {
    fail(QStringLiteral("invalid-server"));
    return;
  }
  if (!boundedText(loginName, 1024) || loginName.contains(QLatin1Char(':')) ||
      !boundedText(password, 4096)) {
    fail(QStringLiteral("invalid-credentials"));
    return;
  }
  preset_ = preset;
  loginName_ = loginName.toUtf8();
  password_ = password.toUtf8();
  operationTimer_.start(options_.operationTimeoutMs);
  request(Stage::Options, QUrl(discovery_.rootUrl));
}

void WebDavProvider::cancel() {
  ++generation_;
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
  erase(loginName_);
  erase(password_);
  erase(body_);
  preset_.clear();
  discovery_ = {};
  redirects_.clear();
  redirectCount_ = 0;
}

void WebDavProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}

void WebDavProvider::request(Stage stage, const QUrl &url, bool redirect) {
  if (!webDavEndpointAllowed(preset_, discovery_.rootUrl, url)) {
    fail(QStringLiteral("unsafe-endpoint"));
    return;
  }
  if (!network_) {
    fail(QStringLiteral("network"));
    return;
  }
  if (!redirect)
    redirects_.clear();
  if (redirects_.contains(encoded(url))) {
    fail(QStringLiteral("unsafe-endpoint"));
    return;
  }
  redirects_.insert(encoded(url));
  stage_ = stage;

  QNetworkRequest networkRequest(url);
  auto tls = networkRequest.sslConfiguration();
  tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
  networkRequest.setSslConfiguration(tls);
  networkRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                              QNetworkRequest::ManualRedirectPolicy);
  networkRequest.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                              QNetworkRequest::Manual);
  networkRequest.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                              QNetworkRequest::Manual);
  networkRequest.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                              QNetworkRequest::Manual);
  networkRequest.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                              QNetworkRequest::AlwaysNetwork);
  networkRequest.setAttribute(QNetworkRequest::CacheSaveControlAttribute,
                              false);
  networkRequest.setTransferTimeout(options_.requestTimeoutMs);
  networkRequest.setRawHeader("Accept-Encoding", "identity");
  networkRequest.setRawHeader("User-Agent", "HyprShelld Online Accounts");
  networkRequest.setRawHeader("Cache-Control", "no-store");
  networkRequest.setRawHeader("Pragma", "no-cache");
  auto credentials = loginName_ + ':' + password_;
  auto authorization = QByteArray("Basic ") + credentials.toBase64();
  networkRequest.setRawHeader("Authorization", authorization);

  erase(body_);
  if (stage == Stage::Options) {
    reply_ = network_->sendCustomRequest(networkRequest, "OPTIONS");
  } else {
    static const QByteArray payload(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<d:propfind xmlns:d=\"DAV:\"><d:prop>"
        "<d:resourcetype/><d:displayname/><d:quota-available-bytes/>"
        "<d:quota-used-bytes/></d:prop></d:propfind>");
    networkRequest.setRawHeader("Accept", "application/xml, text/xml");
    networkRequest.setRawHeader("Content-Type",
                                "application/xml; charset=utf-8");
    networkRequest.setRawHeader("Depth", "0");
    reply_ = network_->sendCustomRequest(networkRequest, "PROPFIND", payload);
  }
  erase(credentials);
  erase(authorization);
  if (!reply_) {
    fail(QStringLiteral("network"));
    return;
  }
  auto *reply = reply_.data();
  const auto generation = generation_;
  const auto maximum = stage == Stage::Options ? maximumOptionsBytes
                                                : maximumPropertiesBytes;
  reply->setReadBufferSize(maximum + 1);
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

void WebDavProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  const auto maximum = stage_ == Stage::Options ? maximumOptionsBytes
                                                 : maximumPropertiesBytes;
  body_.append(reply->read(maximum + 1 - body_.size()));
  if (body_.size() > maximum)
    fail(QStringLiteral("invalid-response"));
}

void WebDavProvider::finish(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply)
    return;
  requestTimer_.stop();
  const auto stage = stage_;
  const auto url = reply->request().url();
  const auto status =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto redirect =
      reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
  const auto error = reply->error();
  const auto davHeader = reply->rawHeader("DAV");
  const auto allowHeader = reply->rawHeader("Allow");
  reply_.clear();
  reply->disconnect(this);
  reply->deleteLater();

  if (error == QNetworkReply::SslHandshakeFailedError) {
    fail(QStringLiteral("tls"));
    return;
  }
  if (redirect.isValid() || (status >= 300 && status < 400)) {
    erase(body_);
    if (error != QNetworkReply::NoError) {
      fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out")
                                                 : QStringLiteral("network"));
      return;
    }
    if ((status != 301 && status != 302 && status != 307 && status != 308) ||
        !redirect.isValid() || ++redirectCount_ > 5) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    const auto target =
        resolve(url, redirect.toUrl().toString(QUrl::FullyEncoded));
    if (target.isEmpty() ||
        !webDavEndpointAllowed(preset_, discovery_.rootUrl, target)) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    request(stage, target, true);
    return;
  }
  if (status == 401 || status == 403) {
    fail(status == 401 ? QStringLiteral("credentials-rejected")
                       : QStringLiteral("access-denied"));
    return;
  }
  if (status == 429 || status >= 500) {
    fail(QStringLiteral("server-unavailable"));
    return;
  }
  if (error == QNetworkReply::TimeoutError) {
    fail(QStringLiteral("timed-out"));
    return;
  }

  if (stage == Stage::Options) {
    erase(body_);
    if (status != 405 && (status < 200 || status >= 300)) {
      if (status == 404 || (status >= 400 && status < 500))
        fail(QStringLiteral("discovery-unavailable"));
      else if (error != QNetworkReply::NoError)
        fail(QStringLiteral("network"));
      else
        fail(QStringLiteral("invalid-response"));
      return;
    }
    if (status != 405 && error != QNetworkReply::NoError) {
      fail(QStringLiteral("network"));
      return;
    }
    if (status != 405) {
      const auto compliance = davCapabilities(davHeader);
      const auto methods = advertisedMethods(allowHeader);
      if (!compliance || !methods) {
        fail(QStringLiteral("invalid-response"));
        return;
      }
      discovery_.davCompliance = *compliance;
      discovery_.advertisedMethods = *methods;
    }
    request(Stage::Properties, url);
    return;
  }

  if (status == 404 || status == 405) {
    fail(QStringLiteral("discovery-unavailable"));
    return;
  }
  if (error != QNetworkReply::NoError) {
    fail(QStringLiteral("network"));
    return;
  }
  if (status != 207) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto parsed = response(body_);
  erase(body_);
  if (!parsed) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto target = resolve(url, parsed->href);
  if (target.isEmpty() ||
      !webDavEndpointAllowed(preset_, discovery_.rootUrl, target)) {
    fail(QStringLiteral("unsafe-endpoint"));
    return;
  }
  if (!sameCollection(url, target)) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  if (!parsed->properties.present.contains(QStringLiteral("type")) ||
      !parsed->properties.collection) {
    fail(QStringLiteral("discovery-unavailable"));
    return;
  }
  discovery_.displayName = parsed->properties.displayName;
  discovery_.quotaAvailableBytes = parsed->properties.quotaAvailable;
  discovery_.quotaUsedBytes = parsed->properties.quotaUsed;
  if (!validWebDavDiscovery(preset_, discovery_)) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto result = discovery_;
  cancel();
  emit discovered(result);
}

} // namespace HyprShelld
