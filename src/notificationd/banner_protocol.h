#pragma once

#include <QString>

namespace HyprShelld::BannerProtocol {

inline const QString server = QStringLiteral("org.freedesktop.Notifications");
inline const QString renderer = QStringLiteral("org.hyprshelld.NotificationRenderer1");
inline const QString path = QStringLiteral("/org/hyprshelld/NotificationRenderer1");
inline const QString changed = QStringLiteral("BannerChanged");

inline const QString itemChanged = QStringLiteral("ActiveItemChanged");
inline const QString itemRemoved = QStringLiteral("ActiveItemRemoved");
inline const QString requestSnapshot = QStringLiteral("RequestSnapshot");
inline const QString snapshotStarted = QStringLiteral("ActiveSnapshotStarted");
inline const QString snapshotReady = QStringLiteral("ActiveSnapshotReady");
inline const QString historyPolicy = QStringLiteral("HistoryEnabledChanged");
inline const QString historyAdded = QStringLiteral("HistoryItemAdded");
inline const QString historyRemoved = QStringLiteral("HistoryItemRemoved");
inline const QString historyCleared = QStringLiteral("HistoryCleared");
inline const QString clearHistory = QStringLiteral("ClearHistory");
inline const QString control = QStringLiteral("org.hyprshelld.NotificationCenter1");
inline const QString controlPath = QStringLiteral("/org/hyprshelld/NotificationCenter1");
inline const QString lockPreview = QStringLiteral("GetLockPreview");
inline const QString dismiss = QStringLiteral("Dismiss");

} // namespace HyprShelld::BannerProtocol
