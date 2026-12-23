#pragma once
#include <QDateTime>
#include <QVariantMap>

namespace HyprShelld::Weather
{
QDateTime httpDate(QByteArray header);
QVariantMap readFile(const QString &path, int size);
bool saveFile(const QString &path, const QVariantMap &data);
} // namespace HyprShelld::Weather
