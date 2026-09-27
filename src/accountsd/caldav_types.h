#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QUrl>

namespace HyprShelld {

struct CalDavCalendar final {
  QString url;
  QString displayName;
  bool operator==(const CalDavCalendar &) const = default;
};

struct CalDavDiscovery final {
  QString server;
  QString principalUrl;
  QString calendarHomeUrl;
  QList<CalDavCalendar> calendars;
  bool operator==(const CalDavDiscovery &) const = default;
};

[[nodiscard]] QString canonicalCalDavServer(const QString &preset,
                                          const QString &server);
[[nodiscard]] bool calDavEndpointAllowed(const QString &preset,
                                       const QString &server,
                                       const QUrl &endpoint);
[[nodiscard]] bool validCalDavDiscovery(const QString &preset,
                                      const CalDavDiscovery &discovery);

} // namespace HyprShelld

Q_DECLARE_METATYPE(HyprShelld::CalDavCalendar)
Q_DECLARE_METATYPE(HyprShelld::CalDavDiscovery)
