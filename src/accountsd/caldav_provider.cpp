#include "caldav_provider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <optional>

namespace HyprShelld {
namespace {

constexpr qsizetype maximumResponseBytes = 1024 * 1024;
constexpr int maximumResponses = 512;
constexpr auto dav = "DAV:";
constexpr auto caldav = "urn:ietf:params:xml:ns:caldav";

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

void erase(QString &value) {
  value.fill(QChar::Null);
  value.clear();
}

void erase(QByteArray &value) {
  value.fill('\0');
  value.clear();
}

bool element(const QXmlStreamReader &xml, const char *space, const char *name) {
  return xml.namespaceUri() == QLatin1String(space) &&
         xml.name() == QLatin1String(name);
}

bool boundedXml(const QByteArray &body) {
  QXmlStreamReader xml(body);
  int depth = 0;
  int tokens = 0;
  while (!xml.atEnd()) {
    const auto token = xml.readNext();
    if (++tokens > 32768 || token == QXmlStreamReader::DTD ||
        token == QXmlStreamReader::EntityReference)
      return false;
    if (token == QXmlStreamReader::StartElement && ++depth > 32)
      return false;
    if (token == QXmlStreamReader::EndElement)
      --depth;
  }
  return !xml.hasError() && depth == 0;
}

struct Properties final {
  QSet<QString> present;
  QStringList principals;
  QStringList homes;
  QStringList components;
  QString displayName;
  bool unauthenticated = false;
  bool collection = false;
  bool calendar = false;
  bool schedulingCollection = false;
};

struct Response final {
  QString href;
  Properties properties;
};

bool hrefs(QXmlStreamReader &xml, QStringList &values, bool *unauthenticated = nullptr) {
  while (xml.readNextStartElement()) {
    if (element(xml, dav, "href")) {
      auto value = xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement).trimmed();
      if (!boundedText(value, 4096) || values.size() >= 16)
        return false;
      values.push_back(std::move(value));
    } else if (unauthenticated && element(xml, dav, "unauthenticated")) {
      if (*unauthenticated ||
          !xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement).trimmed().isEmpty())
        return false;
      *unauthenticated = true;
    } else {
      return false;
    }
  }
  return !xml.hasError();
}

bool readProperties(QXmlStreamReader &xml, Properties &properties) {
  while (xml.readNextStartElement()) {
    QString key;
    if (element(xml, dav, "current-user-principal"))
      key = QStringLiteral("principal");
    else if (element(xml, caldav, "calendar-home-set"))
      key = QStringLiteral("home");
    else if (element(xml, dav, "resourcetype"))
      key = QStringLiteral("type");
    else if (element(xml, dav, "displayname"))
      key = QStringLiteral("name");
    else if (element(xml, caldav, "supported-calendar-component-set"))
      key = QStringLiteral("components");
    else {
      xml.skipCurrentElement();
      continue;
    }
    if (properties.present.contains(key))
      return false;
    properties.present.insert(key);
    if (key == QStringLiteral("principal")) {
      if (!hrefs(xml, properties.principals, &properties.unauthenticated))
        return false;
    } else if (key == QStringLiteral("home")) {
      if (!hrefs(xml, properties.homes))
        return false;
    } else if (key == QStringLiteral("name")) {
      properties.displayName = xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement);
      if (!boundedText(properties.displayName, 256, true))
        return false;
    } else if (key == QStringLiteral("type")) {
      while (xml.readNextStartElement()) {
        bool known = false;
        if (element(xml, dav, "collection")) {
          if (properties.collection)
            return false;
          properties.collection = true;
          known = true;
        } else if (element(xml, caldav, "calendar")) {
          if (properties.calendar)
            return false;
          properties.calendar = true;
          known = true;
        } else if (element(xml, caldav, "schedule-inbox") || element(xml, caldav, "schedule-outbox")) {
          if (properties.schedulingCollection)
            return false;
          properties.schedulingCollection = true;
          known = true;
        }
        if (known) {
          if (!xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement).trimmed().isEmpty())
            return false;
        } else {
          xml.skipCurrentElement();
        }
      }
    } else {
      while (xml.readNextStartElement()) {
        if (!element(xml, caldav, "comp"))
          return false;
        const auto name = xml.attributes().value(QStringLiteral("name")).toString();
        if (!boundedText(name, 64) || properties.components.size() >= 32 ||
            properties.components.contains(name) ||
            !xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement).trimmed().isEmpty())
          return false;
        properties.components.push_back(name);
      }
      if (properties.components.isEmpty())
        return false;
    }
  }
  return !xml.hasError();
}

bool merge(Properties &target, const Properties &source) {
  for (const auto &key : source.present) {
    if (target.present.contains(key))
      return false;
    target.present.insert(key);
    if (key == QStringLiteral("principal")) {
      target.principals = source.principals;
      target.unauthenticated = source.unauthenticated;
    } else if (key == QStringLiteral("home")) {
      target.homes = source.homes;
    } else if (key == QStringLiteral("type")) {
      target.collection = source.collection;
      target.calendar = source.calendar;
      target.schedulingCollection = source.schedulingCollection;
    } else if (key == QStringLiteral("name")) {
      target.displayName = source.displayName;
    } else if (key == QStringLiteral("components")) {
      target.components = source.components;
    }
  }
  return true;
}

int statusCode(const QString &value) {
  static const QRegularExpression status(QStringLiteral("\\AHTTP/1\\.[01] ([1-5][0-9]{2})(?: [^\\r\\n]*)?\\z"));
  const auto match = status.match(value.trimmed());
  return match.hasMatch() ? match.captured(1).toInt() : 0;
}

std::optional<QByteArray> propertyEnvelope(QXmlStreamReader &xml) {
  // A propstat's status may follow its prop. Defer semantic validation until
  // that status is known: missing optional properties normally have empty
  // elements in a 404 propstat. Copy one bounded subtree, never a DOM.
  QByteArray body;
  QXmlStreamWriter writer(&body);
  int depth = 0;
  do {
    if (xml.isStartElement()) {
      ++depth;
      writer.writeStartElement(xml.namespaceUri().toString(), xml.name().toString());
      for (const auto &attribute : xml.attributes())
        writer.writeAttribute(attribute.namespaceUri().toString(), attribute.name().toString(), attribute.value().toString());
    } else if (xml.isEndElement()) {
      --depth;
      writer.writeEndElement();
    } else if (xml.isCharacters()) {
      writer.writeCharacters(xml.text().toString());
    }
    if (body.size() > maximumResponseBytes || writer.hasError())
      return std::nullopt;
    if (depth == 0)
      return body;
    xml.readNext();
  } while (!xml.atEnd());
  return std::nullopt;
}

bool propstat(QXmlStreamReader &xml, Properties &properties) {
  std::optional<QByteArray> envelope;
  int status = 0;
  while (xml.readNextStartElement()) {
    if (element(xml, dav, "prop")) {
      if (envelope)
        return false;
      envelope = propertyEnvelope(xml);
      if (!envelope)
        return false;
    } else if (element(xml, dav, "status")) {
      if (status != 0)
        return false;
      status = statusCode(xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement));
      if (status == 0)
        return false;
    } else {
      xml.skipCurrentElement();
    }
  }
  if (xml.hasError() || !envelope || status == 0)
    return false;
  if (status != 200)
    return true;
  QXmlStreamReader successful(*envelope);
  Properties candidate;
  return successful.readNextStartElement() && element(successful, dav, "prop") &&
         readProperties(successful, candidate) && merge(properties, candidate);
}

std::optional<QList<Response>> responses(const QByteArray &body) {
  if (!boundedXml(body))
    return std::nullopt;
  QXmlStreamReader xml(body);
  if (!xml.readNextStartElement() || !element(xml, dav, "multistatus"))
    return std::nullopt;
  QList<Response> result;
  while (xml.readNextStartElement()) {
    if (!element(xml, dav, "response")) {
      xml.skipCurrentElement();
      continue;
    }
    if (result.size() >= maximumResponses)
      return std::nullopt;
    Response response;
    bool haveProperties = false;
    bool haveStatus = false;
    while (xml.readNextStartElement()) {
      if (element(xml, dav, "href")) {
        if (!response.href.isEmpty())
          return std::nullopt;
        response.href = xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement).trimmed();
        if (!boundedText(response.href, 4096))
          return std::nullopt;
      } else if (element(xml, dav, "propstat")) {
        if (haveStatus || !propstat(xml, response.properties))
          return std::nullopt;
        haveProperties = true;
      } else if (element(xml, dav, "status")) {
        if (haveProperties || haveStatus ||
            statusCode(xml.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement)) == 0)
          return std::nullopt;
        haveStatus = true;
      } else {
        xml.skipCurrentElement();
      }
    }
    if (response.href.isEmpty() || (!haveProperties && !haveStatus))
      return std::nullopt;
    result.push_back(std::move(response));
  }
  while (!xml.atEnd())
    xml.readNext();
  if (xml.hasError())
    return std::nullopt;
  return result;
}

QUrl resolve(const QUrl &base, const QString &href) {
  // Validate before resolution: QUrl::resolved would otherwise erase traversal.
  const QUrl input(href, QUrl::StrictMode);
  if (!input.isValid() || input.hasQuery() || input.hasFragment() ||
      !input.userInfo().isEmpty())
    return {};
  const auto path = input.path(QUrl::FullyEncoded).toLower();
  if (path.contains(QStringLiteral("%2f")) || path.contains(QStringLiteral("%5c")) ||
      path.contains(QStringLiteral("%25")))
    return {};
  for (const auto &segment : input.path(QUrl::FullyDecoded).split(QLatin1Char('/'))) {
    if (segment == QStringLiteral(".") || segment == QStringLiteral(".."))
      return {};
  }
  auto url = base.resolved(input);
  if (url.port() == 443)
    url.setPort(-1);
  return url;
}

QString encoded(const QUrl &url) { return url.toString(QUrl::FullyEncoded); }

} // namespace

CalDavProvider::CalDavProvider(QObject *parent)
    : CalDavProvider(nullptr, Options{}, parent) {}

CalDavProvider::CalDavProvider(QNetworkAccessManager *network, Options options,
                             QObject *parent)
    : QObject(parent), network_(network), options_(options) {
  qRegisterMetaType<CalDavDiscovery>();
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

CalDavProvider::~CalDavProvider() { cancel(); }

QString CalDavProvider::canonicalServer(const QString &preset, const QString &server) {
  return canonicalCalDavServer(preset, server);
}

bool CalDavProvider::busy() const { return stage_ != Stage::Idle; }

void CalDavProvider::start(const QString &preset, const QString &server,
                         const QString &loginName, const QString &appPassword) {
  cancel();
  discovery_.server = canonicalServer(preset, server);
  if (discovery_.server.isEmpty()) {
    fail(QStringLiteral("invalid-server"));
    return;
  }
  if (!boundedText(loginName, 1024) || loginName.contains(QLatin1Char(':')) ||
      !boundedText(appPassword, 4096)) {
    fail(QStringLiteral("invalid-credentials"));
    return;
  }
  preset_ = preset;
  loginName_ = loginName;
  password_ = appPassword;
  operationTimer_.start(options_.operationTimeoutMs);
  QUrl url(discovery_.server);
  if (preset == QStringLiteral("nextcloud"))
    url.setPath(url.path() + QStringLiteral("/remote.php/dav/"));
  else if (url.path().isEmpty())
    url.setPath(QStringLiteral("/"));
  request(Stage::Principal, url);
}

void CalDavProvider::cancel() {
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
  triedWellKnown_ = false;
}

void CalDavProvider::fail(const QString &code) {
  cancel();
  emit failed(code);
}

void CalDavProvider::request(Stage stage, const QUrl &url, bool redirect) {
  if (!calDavEndpointAllowed(preset_, discovery_.server, url)) {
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
  QNetworkRequest request(url);
  auto tls = request.sslConfiguration();
  tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
  request.setSslConfiguration(tls);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  request.setTransferTimeout(options_.requestTimeoutMs);
  request.setRawHeader("Accept", "application/xml, text/xml");
  request.setRawHeader("Content-Type", "application/xml; charset=utf-8");
  request.setRawHeader("Accept-Encoding", "identity");
  request.setRawHeader("User-Agent", "HyprShelld Online Accounts");
  request.setRawHeader("Cache-Control", "no-store");
  request.setRawHeader("Depth", stage == Stage::Calendars ? "1" : "0");
  auto credentials = loginName_.toUtf8() + ':' + password_.toUtf8();
  auto authorization = QByteArray("Basic ") + credentials.toBase64();
  request.setRawHeader("Authorization", authorization);
  const QByteArray properties = stage == Stage::Principal ? QByteArray("<d:current-user-principal/>")
      : stage == Stage::Home ? QByteArray("<c:calendar-home-set/>")
      : QByteArray("<d:resourcetype/><d:displayname/><c:supported-calendar-component-set/>");
  const auto payload = QByteArray("<?xml version=\"1.0\" encoding=\"utf-8\"?><d:propfind xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\"><d:prop>") +
                       properties + "</d:prop></d:propfind>";
  erase(body_);
  reply_ = network_->sendCustomRequest(request, "PROPFIND", payload);
  erase(credentials);
  erase(authorization);
  auto *reply = reply_.data();
  const auto generation = generation_;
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

void CalDavProvider::readAvailable(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  body_.append(reply->read(maximumResponseBytes + 1 - body_.size()));
  if (body_.size() > maximumResponseBytes)
    fail(QStringLiteral("invalid-response"));
}

void CalDavProvider::finish(QNetworkReply *reply, quint64 generation) {
  if (generation != generation_ || reply_ != reply)
    return;
  readAvailable(reply, generation);
  if (generation != generation_ || reply_ != reply)
    return;
  requestTimer_.stop();
  const auto stage = stage_;
  const auto url = reply->request().url();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto redirect = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
  const auto error = reply->error();
  reply_.clear();
  reply->disconnect(this);
  reply->deleteLater();
  if (error == QNetworkReply::SslHandshakeFailedError) {
    fail(QStringLiteral("tls"));
    return;
  }
  if (redirect.isValid() || (status >= 300 && status < 400)) {
    if (error != QNetworkReply::NoError) {
      fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out") : QStringLiteral("network"));
      return;
    }
    if ((status != 301 && status != 302 && status != 307 && status != 308) ||
        !redirect.isValid() || ++redirectCount_ > 5) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    const auto target = resolve(url, redirect.toUrl().toString(QUrl::FullyEncoded));
    request(stage, target, true);
    return;
  }
  if (status == 401 || status == 403) {
    fail(status == 401 ? QStringLiteral("credentials-rejected") : QStringLiteral("access-denied"));
    return;
  }
  if ((status == 404 || status == 405) && stage == Stage::Principal &&
      preset_ == QStringLiteral("caldav") && !triedWellKnown_ &&
      QUrl(discovery_.server).path().isEmpty()) {
    triedWellKnown_ = true;
    QUrl target(discovery_.server);
    target.setPath(QStringLiteral("/.well-known/caldav"));
    request(stage, target);
    return;
  }
  if (status == 429 || status >= 500) {
    fail(QStringLiteral("server-unavailable"));
    return;
  }
  if (status == 404 || status == 405) {
    fail(QStringLiteral("discovery-unavailable"));
    return;
  }
  if (error != QNetworkReply::NoError) {
    fail(error == QNetworkReply::TimeoutError ? QStringLiteral("timed-out") : QStringLiteral("network"));
    return;
  }
  if (status != 207) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  const auto parsed = responses(body_);
  erase(body_);
  if (!parsed) {
    fail(QStringLiteral("invalid-response"));
    return;
  }
  if (stage == Stage::Principal || stage == Stage::Home) {
    // Depth 0 has one unambiguous response for the actual request target.
    if (parsed->size() != 1 || resolve(url, parsed->front().href) != url) {
      fail(QStringLiteral("invalid-response"));
      return;
    }
    const auto &properties = parsed->front().properties;
    if (stage == Stage::Principal && properties.unauthenticated) {
      fail(QStringLiteral("credentials-rejected"));
      return;
    }
    const auto &hrefs = stage == Stage::Principal ? properties.principals : properties.homes;
    if (hrefs.size() != 1) {
      fail(QStringLiteral("discovery-unavailable"));
      return;
    }
    const auto target = resolve(url, hrefs.front());
    if (!calDavEndpointAllowed(preset_, discovery_.server, target)) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    if (stage == Stage::Principal) {
      discovery_.principalUrl = encoded(target);
      request(Stage::Home, target);
    } else {
      // A redirect may select a canonical principal URL.
      discovery_.principalUrl = encoded(url);
      discovery_.calendarHomeUrl = encoded(target);
      request(Stage::Calendars, target);
    }
    return;
  }
  discovery_.calendarHomeUrl = encoded(url);
  bool verifiedHome = false;
  QSet<QString> seen;
  for (const auto &response : *parsed) {
    const auto target = resolve(url, response.href);
    if (!calDavEndpointAllowed(preset_, discovery_.server, target) ||
        seen.contains(encoded(target))) {
      fail(QStringLiteral("unsafe-endpoint"));
      return;
    }
    seen.insert(encoded(target));
    const auto &properties = response.properties;
    if (target == url) {
      if (!properties.present.contains(QStringLiteral("type")) || !properties.collection) {
        fail(QStringLiteral("discovery-unavailable"));
        return;
      }
      verifiedHome = true;
    }
    if (target != url && properties.collection && !properties.calendar && !properties.schedulingCollection) {
      // Calendar homes may contain nested ordinary collections. This narrow
      // Depth-1 connector cannot claim a complete empty/partial inventory for
      // that layout. Standard scheduling inbox/outbox collections are not
      // calendar containers and can be excluded without recursing into them.
      fail(QStringLiteral("discovery-unavailable"));
      return;
    }
    if (properties.calendar && properties.collection &&
        (!properties.present.contains(QStringLiteral("components")) ||
         properties.components.contains(QStringLiteral("VEVENT")))) {
      discovery_.calendars.push_back({encoded(target), properties.displayName});
    }
  }
  if (!verifiedHome || !validCalDavDiscovery(preset_, discovery_)) {
    fail(QStringLiteral("discovery-unavailable"));
    return;
  }
  const auto result = discovery_;
  cancel();
  emit discovered(result);
}

} // namespace HyprShelld
