#pragma once
#include <QVariantMap>

namespace HyprShelld {

bool validMailKey(const QString &key);
bool knownMailEvent(const QString &key);
bool savedMailEvent(const QString &key);
bool staleMailChange(const QVariantMap &event);
bool recordMailEvent(const QVariantMap &event, bool removed);
void rememberMailSource(const QString &key, const QString &scope, const QString &folder,
                        const QString &message, qint64 date);
QVariantMap originalMailSource(const QString &key);

} // namespace HyprShelld
