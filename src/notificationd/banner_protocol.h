#pragma once

#include <QDBusMessage>
#include <QString>

namespace HyprShelld::BannerProtocol {

// Start only the fixed unit, which requires an already running shell.
inline QDBusMessage startShellService()
{
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),
        QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"),
        QStringLiteral("StartUnit"));
    call.setAutoStartService(false);
    call << QStringLiteral("hyprshelld-notificationd.service") << QStringLiteral("fail");
    return call;
}

inline const QString shellServer = QStringLiteral("org.hyprshelld.Notifications1");
inline const QString server = QStringLiteral("org.freedesktop.Notifications");
inline const QString renderer = QStringLiteral("org.hyprshelld.NotificationRenderer1");
inline const QString path = QStringLiteral("/org/hyprshelld/NotificationRenderer1");
inline const QString delivery = QStringLiteral("BannerDelivery");
inline const QString releaseBanner = QStringLiteral("ReleaseBanner");
inline const QString dismissVersion = QStringLiteral("DismissVersion");
inline const QString changed = QStringLiteral("BannerChanged");

inline const QString itemChanged = QStringLiteral("ActiveItemChanged");
inline const QString actionableItem = QStringLiteral("ActionableItemChanged");
inline const QString invokeAction = QStringLiteral("InvokeAction");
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
