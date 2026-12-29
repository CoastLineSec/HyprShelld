#include "notification_receiver_info.h"
#include "application/session_bus_peer.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>

namespace HyprShelld {

NotificationReceiverInfo::NotificationReceiverInfo(QObject *parent) : QObject(parent)
{
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::server, QDBusConnection::sessionBus(),
                                           QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &NotificationReceiverInfo::refresh);
    refresh();
}

void NotificationReceiverInfo::refresh()
{
    const auto bus = QDBusConnection::sessionBus();
    const auto owner = bus.interface() ? bus.interface()->serviceOwner(BannerProtocol::server).value() : QString{};
    const Provider current = owner.isEmpty() ? Unavailable :
        isSessionBusPeer(bus, owner, "hyprshelld-notificationd.service", HYPRSHELLD_NOTIFICATIOND_PATH) ? Shell : Other;
    if (current != provider_) {
        provider_ = current;
        emit providerChanged();
    }
}

} // namespace HyprShelld
