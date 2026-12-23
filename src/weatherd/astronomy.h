#pragma once
#include <QDateTime>
#include <QVariantMap>

namespace HyprShelld::Weather {
QVariantMap skyForDay(QDate date, const QTimeZone &zone, double lat, double lon);
}
