#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

namespace HyprShelld::Contacts {
inline constexpr qsizetype maximumEmailCandidates = 1000;
inline bool validEmailProfile(const QString &profile)
{
    if (profile.size() != 64)
        return false;
    for (const auto c : profile)
        if ((c < u'0' || c > u'9') && (c < u'a' || c > u'f'))
            return false;
    return true;
}
inline constexpr auto engineName = "org.hyprshelld.Contacts1";
inline constexpr auto enginePath = "/org/hyprshelld/Contacts1";
inline constexpr qsizetype requestLimit = 16 * 1024 * 1024 + 128 * 1024;
inline constexpr qsizetype responseLimit = requestLimit;

inline QByteArray encode(const QVariantMap &data)
{
    return QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact);
}

inline QVariantMap failure(const QString &message)
{
    return {{"ok", false}, {"error", message}};
}
} // namespace HyprShelld::Contacts
