#pragma once

#include <QByteArray>
#include <QNetworkRequest>
#include <QString>

namespace HyprShelld::OAuthProviderUtils {

inline void clear(QByteArray &value) { value.fill('\0'); value.clear(); }
inline void clear(QString &value) { value.fill(QChar(0)); value.clear(); }

inline bool printable(const QByteArray &value, qsizetype maximum) {
  if (value.isEmpty() || value.size() > maximum)
    return false;
  for (const auto character : value) {
    const auto byte = static_cast<unsigned char>(character);
    if (byte < 0x21 || byte > 0x7e)
      return false;
  }
  return true;
}

inline bool identityText(const QString &value, qsizetype maximum) {
  if (value.isEmpty() || value.size() > maximum || !value.isValidUtf16() ||
      value.trimmed() != value)
    return false;
  for (auto character : value)
    if (character.isSpace() || character.category() == QChar::Other_Control ||
        character.category() == QChar::Other_Format)
      return false;
  return true;
}

inline qint64 cacheLifetime(const QByteArray &cacheControl, const QByteArray &ageHeader) {
  // No heuristic freshness and no disk cache for provider keys.
  qint64 lifetime = 0;
  bool seen = false;
  for (auto directive : cacheControl.toLower().split(',')) {
    directive = directive.trimmed();
    if (directive == "no-store" || directive == "no-cache")
      return 0;
    if (directive.startsWith("max-age=")) {
      if (seen)
        return 0;
      seen = true;
      bool valid = false;
      lifetime = directive.mid(8).toLongLong(&valid);
      if (!valid || lifetime < 0)
        return 0;
    }
  }
  bool validAge = ageHeader.isEmpty();
  const auto age = ageHeader.isEmpty() ? 0 : ageHeader.toLongLong(&validAge);
  if (!validAge || age < 0)
    return 0;
  return qMax<qint64>(0, qMin<qint64>(lifetime, 86400) - age) * 1000;
}

inline QNetworkRequest request(const QUrl &url, int timeoutMs) {
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
  request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
  request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
  request.setTransferTimeout(timeoutMs);
  request.setRawHeader("Accept", "application/json");
  request.setRawHeader("Accept-Encoding", "identity");
  request.setRawHeader("Cache-Control", "no-store");
  request.setRawHeader("User-Agent", "HyprShelld Online Accounts");
  return request;
}

} // namespace HyprShelld::OAuthProviderUtils
