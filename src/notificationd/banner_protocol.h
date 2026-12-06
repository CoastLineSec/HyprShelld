#pragma once

#include <QString>

namespace HyprShelld::BannerProtocol {

inline const QString server = QStringLiteral("org.freedesktop.Notifications");
inline const QString renderer = QStringLiteral("org.hyprshelld.NotificationRenderer1");
inline const QString path = QStringLiteral("/org/hyprshelld/NotificationRenderer1");
inline const QString changed = QStringLiteral("BannerChanged");

} // namespace HyprShelld::BannerProtocol
