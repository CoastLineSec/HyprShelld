#pragma once

#include <QMap>
#include <QString>

namespace HyprShelld {

struct CalendarAppPreference {
    QString desktopId;
    QMap<QString, QString> handlers;
};

CalendarAppPreference resolveCalendarApp(bool calendardEnabled);
bool calendardIsDefault();
QString saveCalendarAppPreference(const QString &id);

} // namespace HyprShelld
