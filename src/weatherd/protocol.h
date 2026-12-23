#pragma once

#include <QJsonDocument>
#include <QVariantMap>

namespace HyprShelld::Weather {
inline constexpr auto busName = "org.hyprshelld.Weather1";
inline constexpr auto busPath = "/org/hyprshelld/Weather1";
inline QByteArray encode(const QVariantMap &data) {
    return QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact);
}
} // namespace HyprShelld::Weather
