#include "caldav_types.h"

#include <QRegularExpression>
#include <QSet>

namespace HyprShelld {
namespace {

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

bool safeEndpoint(const QUrl &url) {
  if (!url.isValid() || url.isRelative() || url.scheme() != QStringLiteral("https") ||
      url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() ||
      url.hasFragment() || url.port(443) <= 0 || url.port(443) > 65535 ||
      url.toEncoded().size() > 4096)
    return false;
  const auto encoded = url.path(QUrl::FullyEncoded).toLower();
  if (encoded.contains(QStringLiteral("%2f")) ||
      encoded.contains(QStringLiteral("%5c")) ||
      encoded.contains(QStringLiteral("%25")))
    return false;
  const auto path = url.path(QUrl::FullyDecoded);
  if (!boundedText(path, 4096, true) || path.contains(QLatin1Char('\\')) ||
      path.contains(QStringLiteral("//")))
    return false;
  for (const auto &segment : path.split(QLatin1Char('/'))) {
    if (segment == QStringLiteral(".") || segment == QStringLiteral(".."))
      return false;
  }
  return true;
}

QString fixedServer(const QString &preset) {
  if (preset == QStringLiteral("icloud"))
    return QStringLiteral("https://caldav.icloud.com");
  if (preset == QStringLiteral("yahoo"))
    return QStringLiteral("https://caldav.calendar.yahoo.com");
  if (preset == QStringLiteral("fastmail"))
    return QStringLiteral("https://caldav.fastmail.com");
  return {};
}

} // namespace

QString canonicalCalDavServer(const QString &preset, const QString &server) {
  const auto fixed = fixedServer(preset);
  if (fixed.isEmpty() && preset != QStringLiteral("caldav") &&
      preset != QStringLiteral("nextcloud"))
    return {};
  if (!fixed.isEmpty() && server.trimmed().isEmpty())
    return fixed;
  if (server.size() > 2048)
    return {};
  QUrl url(server.trimmed(), QUrl::StrictMode);
  if (!safeEndpoint(url))
    return {};
  auto path = url.path();
  if (path.endsWith(QLatin1Char('/')))
    path.chop(1);
  url.setPath(path);
  if (url.port() == 443)
    url.setPort(-1);
  const auto canonical = url.toString(QUrl::FullyEncoded);
  if (canonical.size() > 2048 || (!fixed.isEmpty() && canonical != fixed))
    return {};
  return canonical;
}

bool calDavEndpointAllowed(const QString &preset, const QString &server,
                          const QUrl &endpoint) {
  if (server.isEmpty() || canonicalCalDavServer(preset, server) != server ||
      !safeEndpoint(endpoint))
    return false;
  const QUrl base(server);
  if (preset == QStringLiteral("icloud")) {
    static const QRegularExpression pool(QStringLiteral("\\Ap[0-9]+-caldav\\.icloud\\.com\\z"));
    return endpoint.port(443) == 443 &&
           (endpoint.host() == base.host() || pool.match(endpoint.host()).hasMatch());
  }
  if (endpoint.host() != base.host() || endpoint.port(443) != base.port(443))
    return false;
  if (preset == QStringLiteral("nextcloud")) {
    const auto path = base.path(QUrl::FullyDecoded);
    return endpoint.path(QUrl::FullyDecoded) == path ||
           endpoint.path(QUrl::FullyDecoded).startsWith(path + QLatin1Char('/'));
  }
  return true;
}

bool validCalDavDiscovery(const QString &preset, const CalDavDiscovery &discovery) {
  if (discovery.server.isEmpty() ||
      canonicalCalDavServer(preset, discovery.server) != discovery.server ||
      discovery.calendars.size() > 256)
    return false;
  auto validUrl = [&](const QString &value) {
    const QUrl url(value, QUrl::StrictMode);
    return !value.isEmpty() && value == url.toString(QUrl::FullyEncoded) &&
           calDavEndpointAllowed(preset, discovery.server, url);
  };
  if (!validUrl(discovery.principalUrl) || !validUrl(discovery.calendarHomeUrl))
    return false;
  QSet<QString> seen;
  const QUrl home(discovery.calendarHomeUrl);
  auto homePath = home.path(QUrl::FullyDecoded);
  if (!homePath.endsWith(QLatin1Char('/')))
    homePath += QLatin1Char('/');
  for (const auto &calendar : discovery.calendars) {
    const QUrl url(calendar.url);
    if (!validUrl(calendar.url) || !boundedText(calendar.displayName, 256, true) ||
        seen.contains(calendar.url) || url.host() != home.host() ||
        url.port(443) != home.port(443) ||
        (calendar.url != discovery.calendarHomeUrl &&
         !url.path(QUrl::FullyDecoded).startsWith(homePath)))
      return false;
    seen.insert(calendar.url);
  }
  return true;
}

} // namespace HyprShelld
