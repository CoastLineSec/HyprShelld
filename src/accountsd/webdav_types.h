#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace HyprShelld {

struct WebDavDiscovery final {
  // The canonical configured collection root. Redirects never change it.
  QString rootUrl;
  QString displayName;
  QStringList davCompliance;
  QStringList advertisedMethods;
  std::optional<quint64> quotaAvailableBytes;
  std::optional<quint64> quotaUsedBytes;
  bool operator==(const WebDavDiscovery &) const = default;
};

// Presets are: nextcloud, fastmail, mailbox, synology and webdav.
// The returned root is an HTTPS collection URL with a trailing slash and is
// suitable as the exact credential issuer. An empty result is invalid.
[[nodiscard]] QString canonicalWebDavRoot(const QString &preset,
                                          const QString &server,
                                          const QString &loginName);
[[nodiscard]] bool validWebDavRoot(const QString &preset,
                                   const QString &rootUrl);
[[nodiscard]] bool webDavEndpointAllowed(const QString &preset,
                                         const QString &rootUrl,
                                         const QUrl &endpoint);
[[nodiscard]] bool validWebDavDiscovery(
    const QString &preset, const WebDavDiscovery &discovery);

} // namespace HyprShelld

Q_DECLARE_METATYPE(HyprShelld::WebDavDiscovery)
