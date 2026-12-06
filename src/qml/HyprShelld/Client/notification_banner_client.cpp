#include "notification_banner_client.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QUuid>

namespace HyprShelld {

NotificationBannerClient::NotificationBannerClient(QObject *parent) : QObject(parent)
{
    const auto address = qEnvironmentVariable("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
    if (address.isEmpty())
        return;
    bus_ = QDBusConnection::connectToBus(address, QUuid::createUuid().toString());
    if (!bus_.isConnected())
        return;

    auto *watcher = new QDBusServiceWatcher(BannerProtocol::server, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                if (owner_ != owner) {
                    owner_ = owner;
                    clear();
                }
            });
    owner_ = bus_.interface()->serviceOwner(BannerProtocol::server).value();

    // Subscribe before acquiring the renderer name so its first snapshot cannot be missed.
    subscribed_ = bus_.connect(BannerProtocol::server, BannerProtocol::path, BannerProtocol::renderer,
                      BannerProtocol::changed, this, SLOT(receive(uint,QString,QString,QString,QDBusMessage)))
        && bus_.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
                         QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"),
                         this, SLOT(clear()));
}

void NotificationBannerClient::setEnabled(bool enabled)
{
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (enabled && subscribed_ && bus_.isConnected()) {
        const auto reply = bus_.interface()->registerService(BannerProtocol::renderer,
            QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
        ownsRenderer_ = reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered;
    } else if (!enabled) {
        if (ownsRenderer_ && bus_.isConnected())
            bus_.unregisterService(BannerProtocol::renderer);
        ownsRenderer_ = false;
        clear();
    }
    emit enabledChanged();
}

NotificationBannerClient::~NotificationBannerClient()
{
    if (ownsRenderer_ && bus_.isConnected())
        bus_.unregisterService(BannerProtocol::renderer);
    if (!bus_.name().isEmpty())
        QDBusConnection::disconnectFromBus(bus_.name());
}

void NotificationBannerClient::receive(quint32 id, const QString &app, const QString &summary,
                                       const QString &body, const QDBusMessage &message)
{
    if (ownsRenderer_ && !owner_.isEmpty() && message.service() == owner_)
        update(id, app, summary, body);
}

void NotificationBannerClient::clear()
{
    update(0, {}, {}, {});
}

void NotificationBannerClient::update(quint32 id, const QString &app, const QString &summary, const QString &body)
{
    if (id_ == id && app_ == app && summary_ == summary && body_ == body)
        return;
    id_ = id;
    app_ = app;
    summary_ = summary;
    body_ = body;
    emit changed();
}

} // namespace HyprShelld
