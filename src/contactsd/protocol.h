#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

namespace HyprShelld::Contacts {
inline constexpr auto engineName = "org.hyprshelld.Contacts1";
inline constexpr auto enginePath = "/org/hyprshelld/Contacts1";
inline constexpr qsizetype requestLimit = 128 * 1024;
inline constexpr qsizetype responseLimit = 768 * 1024;

inline QByteArray encode(const QVariantMap &data)
{
    return QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact);
}

inline QVariantMap failure(const QString &message)
{
    return {{"ok", false}, {"error", message}};
}
} // namespace HyprShelld::Contacts
