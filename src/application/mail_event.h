#pragma once

#include <QVariantMap>

class QDBusConnection;

namespace HyprShelld {

// Only projected event fields cross the application boundary. Opening a
// proposal never authorizes an EDS mutation or an invitation response.
bool validMailEvent(const QVariantMap &event);
QByteArray personalCalendarFile(const QVariantMap &event);
bool launchMailEvent(const QDBusConnection &bus, const QVariantMap &event, QString &error);
QString reviewMailEvent(const QDBusConnection &bus, const QVariantMap &event, bool external);

} // namespace HyprShelld
