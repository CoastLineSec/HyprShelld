#include "notice.h"

#include "application/session_bus_peer.h"
#include "notificationd/banner_protocol.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace HyprShelld::Weather {
namespace {
bool trustedNotificationPeer(const QDBusConnection &bus, const QString &owner)
{
    return isSessionBusPeer(bus, owner, "hyprshelld-notificationd.service", WEATHER_NOTIFICATIOND_EXECUTABLE);
}

} // namespace

// Only the managed notification service enforces Hyprlock's preview
// preference. Keep private place names, instructions and coordinates out.
Notifier shellNotifier(QDBusConnection bus, NotificationPeer trusted)
{
    return [bus, trusted](QObject *context, const Notice &notice, Receipt done) {
        const auto owner = bus.interface() ? bus.interface()->serviceOwner(BannerProtocol::shellServer).value() : QString{};
        if (owner.isEmpty() || !trusted || !trusted(bus, owner)) {
            done(false);
            return;
        }
        auto call = QDBusMessage::createMethodCall(owner, "/org/freedesktop/Notifications", BannerProtocol::server, "Notify");
        call.setAutoStartService(false);
        const QVariantMap hints{{"transient", true}, {"urgency", QVariant::fromValue(quint8(notice.urgent ? 2 : 1))}};
        call << QCoreApplication::translate("Weather", "Weather") << quint32(0) << notice.icon
             << notice.title << notice.body << QStringList{} << hints << notice.seconds * 1000;
        auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(call, 5000), context);
        QObject::connect(pending, &QDBusPendingCallWatcher::finished, context, [pending, done] {
            const QDBusPendingReply<quint32> reply = *pending;
            pending->deleteLater();
            done(!reply.isError() && reply.value() != 0);
        });
    };
}

Notifier shellNotifier()
{
    return shellNotifier(QDBusConnection::sessionBus(), trustedNotificationPeer);
}

} // namespace HyprShelld::Weather
