#pragma once

#include <QDateTime>
#include <QTimeZone>
#include <QUrl>
#include <QVariantMap>

namespace HyprShelld::Weather {

QUrl forecastUrl(const QString &provider, double latitude, double longitude);

// Instants are UTC epoch seconds. A period's precipitation is in millimetres
// over [time, time + interval hours). Missing measurements are absent.
// Temperatures are degrees C, wind speeds km/h, pressure hPa, snowfall cm.
QVariantMap parseForecast(const QString &provider, const QByteArray &json,
                          const QTimeZone &zone, const QDateTime &now);

} // namespace HyprShelld::Weather
