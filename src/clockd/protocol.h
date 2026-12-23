#pragma once

#include <QJsonDocument>
#include <QVariantMap>
#include <time.h>

namespace HyprShelld::Clock {
inline constexpr auto busName = "org.hyprshelld.Clock1";
inline constexpr auto busPath = "/org/hyprshelld/Clock1";

inline QByteArray encode(const QVariantMap &data)
{
    return QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact);
}

// Both peers use the same timeline, including sleep, regardless of wall-clock edits.
inline qint64 elapsedMs()
{
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
} // namespace HyprShelld::Clock
