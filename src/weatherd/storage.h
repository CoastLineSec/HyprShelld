#pragma once
#include <QDateTime>
#include <QVariantMap>

namespace HyprShelld::Weather
{
QDateTime httpDate(QByteArray header);
QVariantMap readFile(const QString &path, int size, bool *damaged = nullptr);
bool saveFile(const QString &path, const QVariantMap &data);
bool writeSettings(const QString &directory, const QVariantMap &data, bool preserve, bool removeCopy);
bool clearForecastFiles(const QString &directory);
} // namespace HyprShelld::Weather
