#include "notification_service.h"
#include "banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>

namespace HyprShelld {
namespace {
constexpr qsizetype maxActive = 256;
constexpr qsizetype maxTextUnits = 32 * 1024;
constexpr int defaultTimeoutMs = 5000;
}

void NotificationService::watchRenderer(const QDBusConnection &bus)
{
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::renderer, bus,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                rendererOwner_ = owner;
                if (!owner.isEmpty())
                    Q_EMIT bannerChanged();
            });
    connect(this, &NotificationService::bannerChanged, this, [this, bus] {
        if (rendererOwner_.isEmpty())
            return;
        // Address the bus name so a renderer that has given it up cannot receive updates.
        auto update = QDBusMessage::createTargetedSignal(BannerProtocol::renderer, BannerProtocol::path,
                                                         BannerProtocol::renderer, BannerProtocol::changed);
        update.setAutoStartService(false);
        const auto item = active_.constFind(bannerId_);
        if (item == active_.cend())
            update << quint32(0) << QString() << QString() << QString();
        else
            update << bannerId_ << item->appName << item->summary << item->body;
        bus.send(update);
    });
    rendererOwner_ = bus.interface()->serviceOwner(BannerProtocol::renderer).value();
}

QStringList NotificationService::GetCapabilities() const
{
    return rendererOwner_.isEmpty() ? QStringList{} : QStringList{QStringLiteral("body")};
}

void NotificationService::GetServerInformation(QString &name, QString &vendor, QString &version,
                                                QString &spec_version) const
{
    name = QStringLiteral("HyprShelld");
    vendor = QStringLiteral("CoastLineSec");
    version = QStringLiteral("0.0.0.dev");
    spec_version = QStringLiteral("1.3");
}

quint32 NotificationService::Notify(const QString &app_name, quint32 replaces_id, const QString &,
                                    const QString &summary, const QString &body, const QStringList &,
                                    const QVariantMap &, int expire_timeout)
{
    if (expire_timeout < -1) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Invalid notification timeout."));
        return 0;
    }
    if (app_name.size() + summary.size() + body.size() > maxTextUnits) {
        sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Notification text is too long."));
        return 0;
    }

    quint32 id = replaces_id;
    auto record = active_.find(id);
    if (id == 0) {
        if (active_.size() >= maxActive) {
            sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many active notifications."));
            return 0;
        }
        do {
            id = ++lastId_;
        } while (id == 0 || active_.contains(id));
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
        connect(timer, &QTimer::timeout, this, [this, id] { close(id, CloseReason::Expired); });
        record = active_.insert(id, Notification{{}, {}, {}, timer});
    } else if (record == active_.end()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown notification ID."));
        return 0;
    }

    record->appName = app_name;
    record->summary = summary;
    record->body = body;
    if (expire_timeout == 0)
        record->timer->stop();
    else
        record->timer->start(expire_timeout == -1 ? defaultTimeoutMs : expire_timeout);
    bannerId_ = id;
    Q_EMIT bannerChanged();
    return id;
}

void NotificationService::CloseNotification(quint32 id)
{
    if (!close(id, CloseReason::ClosedByRequest))
        sendErrorReply(QDBusError::InvalidArgs, {});
}

bool NotificationService::close(quint32 id, CloseReason reason)
{
    auto record = active_.find(id);
    if (record == active_.end())
        return false;
    record->timer->stop();
    record->timer->deleteLater();
    active_.erase(record);
    if (bannerId_ == id) {
        bannerId_ = 0;
        Q_EMIT bannerChanged();
    }
    Q_EMIT NotificationClosed(id, static_cast<quint32>(reason));
    return true;
}

} // namespace HyprShelld
