#include "webdav_types.h"

#include <QSet>

namespace HyprShelld {
namespace {

constexpr qsizetype maximumUrlBytes = 4096;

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
  if (!url.isValid() || url.isRelative() ||
      url.scheme() != QStringLiteral("https") || url.host().isEmpty() ||
      !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
      url.port(443) <= 0 || url.port(443) > 65535 ||
      url.toEncoded().size() > maximumUrlBytes)
    return false;
  const auto encoded = url.path(QUrl::FullyEncoded).toLower();
  if (encoded.contains(QStringLiteral("%2f")) ||
      encoded.contains(QStringLiteral("%5c")) ||
      encoded.contains(QStringLiteral("%25")))
    return false;
  const auto path = url.path(QUrl::FullyDecoded);
  if (!boundedText(path, maximumUrlBytes, true) ||
      path.contains(QLatin1Char('\\')) || path.contains(QStringLiteral("//")))
    return false;
  for (const auto &segment : path.split(QLatin1Char('/'))) {
    if (segment == QStringLiteral(".") || segment == QStringLiteral(".."))
      return false;
  }
  return true;
}

QString canonicalCollection(const QString &input) {
  if (input.size() > maximumUrlBytes)
    return {};
  QUrl url(input.trimmed(), QUrl::StrictMode);
  if (!safeEndpoint(url))
    return {};
  auto path = url.path(QUrl::FullyDecoded);
  if (path.isEmpty())
    path = QStringLiteral("/");
  else if (!path.endsWith(QLatin1Char('/')))
    path += QLatin1Char('/');
  url.setPath(path);
  if (url.port() == 443)
    url.setPort(-1);
  const auto result = url.toString(QUrl::FullyEncoded);
  if (result.size() > maximumUrlBytes || !safeEndpoint(url))
    return {};
  return result;
}

QString fixedRoot(const QString &preset) {
  if (preset == QStringLiteral("fastmail"))
    return QStringLiteral("https://myfiles.fastmail.com/");
  if (preset == QStringLiteral("mailbox"))
    return QStringLiteral(
        "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
  return {};
}

bool nextcloudRoot(const QUrl &url) {
  const auto marker = QStringLiteral("/remote.php/dav/files/");
  const auto path = url.path(QUrl::FullyDecoded);
  if (!path.endsWith(QLatin1Char('/')))
    return false;
  const auto position = path.lastIndexOf(marker);
  if (position < 0)
    return false;
  const auto login = path.mid(position + marker.size());
  return login.size() > 1 && login.endsWith(QLatin1Char('/')) &&
         !login.left(login.size() - 1).contains(QLatin1Char('/'));
}

bool capabilityToken(const QString &value, qsizetype maximum) {
  if (value.isEmpty() || value.size() > maximum || !value.isValidUtf16())
    return false;
  for (const auto character : value) {
    const auto code = character.unicode();
    if (code < 0x21 || code > 0x7e || character == QLatin1Char(','))
      return false;
  }
  return true;
}

bool sortedUniqueCapabilities(const QStringList &values, qsizetype maximumCount,
                              qsizetype maximumLength) {
  if (values.size() > maximumCount)
    return false;
  QString previous;
  for (const auto &value : values) {
    if (!capabilityToken(value, maximumLength) ||
        (!previous.isEmpty() && previous >= value))
      return false;
    previous = value;
  }
  return true;
}

} // namespace

QString canonicalWebDavRoot(const QString &preset, const QString &server,
                            const QString &loginName) {
  const auto fixed = fixedRoot(preset);
  if (!fixed.isEmpty()) {
    if (server.trimmed().isEmpty())
      return fixed;
    const auto candidate = canonicalCollection(server);
    return candidate == fixed ? fixed : QString{};
  }
  if (preset != QStringLiteral("nextcloud") &&
      preset != QStringLiteral("synology") &&
      preset != QStringLiteral("webdav"))
    return {};

  if (preset != QStringLiteral("nextcloud"))
    return canonicalCollection(server);

  if (!boundedText(loginName, 1024) || loginName.contains(QLatin1Char(':')) ||
      loginName.contains(QLatin1Char('/')) ||
      loginName.contains(QLatin1Char('\\')) ||
      loginName.contains(QLatin1Char('%')) ||
      loginName == QStringLiteral(".") || loginName == QStringLiteral(".."))
    return {};
  const auto baseText = canonicalCollection(server);
  if (baseText.isEmpty())
    return {};
  QUrl root(baseText, QUrl::StrictMode);
  auto path = root.path(QUrl::FullyDecoded);
  if (path.endsWith(QLatin1Char('/')))
    path.chop(1);
  path += QStringLiteral("/remote.php/dav/files/") + loginName +
          QLatin1Char('/');
  root.setPath(path);
  const auto result = canonicalCollection(root.toString(QUrl::FullyEncoded));
  return result.size() <= maximumUrlBytes ? result : QString{};
}

bool validWebDavRoot(const QString &preset, const QString &rootUrl) {
  if (rootUrl.isEmpty() || canonicalCollection(rootUrl) != rootUrl)
    return false;
  const auto fixed = fixedRoot(preset);
  if (!fixed.isEmpty())
    return rootUrl == fixed;
  if (preset == QStringLiteral("nextcloud"))
    return nextcloudRoot(QUrl(rootUrl, QUrl::StrictMode));
  return preset == QStringLiteral("synology") ||
         preset == QStringLiteral("webdav");
}

bool webDavEndpointAllowed(const QString &preset, const QString &rootUrl,
                           const QUrl &endpoint) {
  if (!validWebDavRoot(preset, rootUrl) || !safeEndpoint(endpoint))
    return false;
  const QUrl root(rootUrl, QUrl::StrictMode);
  if (endpoint.scheme() != root.scheme() || endpoint.host() != root.host() ||
      endpoint.port(443) != root.port(443))
    return false;
  auto rootPath = root.path(QUrl::FullyDecoded);
  auto endpointPath = endpoint.path(QUrl::FullyDecoded);
  if (!rootPath.endsWith(QLatin1Char('/')))
    rootPath += QLatin1Char('/');
  if (endpointPath == rootPath.left(rootPath.size() - 1))
    return true;
  return endpointPath.startsWith(rootPath);
}

bool validWebDavDiscovery(const QString &preset,
                          const WebDavDiscovery &discovery) {
  static const QSet<QString> methods{
      QStringLiteral("COPY"),      QStringLiteral("DELETE"),
      QStringLiteral("GET"),       QStringLiteral("HEAD"),
      QStringLiteral("LOCK"),      QStringLiteral("MKCOL"),
      QStringLiteral("MOVE"),      QStringLiteral("OPTIONS"),
      QStringLiteral("PROPFIND"),  QStringLiteral("PROPPATCH"),
      QStringLiteral("PUT"),       QStringLiteral("UNLOCK")};
  if (!validWebDavRoot(preset, discovery.rootUrl) ||
      !boundedText(discovery.displayName, 256, true) ||
      !sortedUniqueCapabilities(discovery.davCompliance, 32, 256) ||
      !sortedUniqueCapabilities(discovery.advertisedMethods, 32, 32))
    return false;
  for (const auto &method : discovery.advertisedMethods) {
    if (!methods.contains(method))
      return false;
  }
  return true;
}

} // namespace HyprShelld
