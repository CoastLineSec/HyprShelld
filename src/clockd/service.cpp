#include "service.h"
#include "protocol.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonObject>

namespace HyprShelld::Clock {
Service::Service(QDBusConnection bus, const QString &directory, Authorized authorized)
    : bus_(bus), store_(directory), authorized_(std::move(authorized))
{
    wake_.setSingleShot(true);
    wake_.setTimerType(Qt::PreciseTimer);
    connect(&wake_, &QTimer::timeout, this, &Service::reconcile);
}

void Service::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    if (enabled_)
        reconcile();
    else
        wake_.stop();
    emit Changed();
}

QVariantMap Service::snapshot()
{
    auto state = store_.request({{"action", "read"}});
    state.insert("sampleMs", elapsedMs());
    return state;
}

QByteArray Service::Request(const QByteArray &data)
{
    if (!calledFromDBus() || data.size() > 4096 || !authorized_(message().service(), Peer::Application))
        return {};
    if (!enabled_)
        return encode({{"unavailable", true}});
    const auto request = QJsonDocument::fromJson(data).object().toVariantMap();
    const auto command = request.value("action").toString();
    if (command == "read")
        return encode(snapshot());
    static const QSet<QString> actions{"start", "restart", "pause", "resume", "remove", "dismiss"};
    if (!actions.contains(command))
        return {};
    const auto error = store_.request(request).value("error").toString();
    reconcile();
    auto result = snapshot();
    if (!error.isEmpty())
        result["error"] = error;
    else
        emit Changed();
    return encode(result);
}

void Service::reconcile()
{
    if (!enabled_)
        return;
    wake_.stop();
    if (store_.tick())
        emit Changed();
    const auto state = snapshot();
    const auto timers = state.value("timers").toList();
    qint64 wait = state.value("error").toString().isEmpty() ? -1 : 5000;
    // Recheck at least once per second while running, including after suspend.
    for (const auto &value : timers) {
        const auto timer = value.toMap();
        if (timer.value("status") != "running" ||
            (wait == 5000 && timer.value("remainingMs").toLongLong() == 0))
            continue;
        const auto left = timer.value("remainingMs").toLongLong();
        wait = qMin<qint64>(wait < 0 ? 1000 : wait, qMax<qint64>(50, left));
    }
    if (!sending_) {
        if (retryAt_ <= elapsedMs())
            notify(timers);
        if (retryAt_ > 0) {
            const auto retry = qMax<qint64>(100, retryAt_ - elapsedMs());
            wait = wait < 0 ? retry : qMin(wait, retry);
        }
    }
    if (wait >= 0)
        wake_.start(int(wait));
}

void Service::notify(const QVariantList &timers)
{
    QStringList ids;
    QSet<QString> pending;
    for (const auto &value : timers) {
        const auto timer = value.toMap();
        if (!timer.value("pending").toBool())
            continue;
        const auto id = timer.value("id").toString();
        pending.insert(id);
        if (!acknowledged_.contains(id))
            ids.append(id);
    }
    acknowledged_.intersect(pending);
    retryAt_ = 0;
    if (!acknowledged_.isEmpty()) {
        for (const auto &id : std::as_const(acknowledged_))
            store_.request({{"action", "delivered"}, {"id", id}});
        retryAt_ = elapsedMs() + 5000;
    }
    if (ids.isEmpty())
        return;
    const auto owner = bus_.interface()->serviceOwner(BannerProtocol::shellServer).value();
    if (owner.isEmpty() || !authorized_(owner, Peer::Notifications)) {
        if (owner.isEmpty())
            bus_.asyncCall(BannerProtocol::startShellService());
        retryAt_ = elapsedMs() + 5000;
        return;
    }
    auto call = QDBusMessage::createMethodCall(owner, "/org/freedesktop/Notifications",
                                               BannerProtocol::server, "Notify");
    call.setAutoStartService(false);
    // No user-supplied label is sent to the notification history or lock screen.
    const auto title = ids.size() == 1 ? tr("Timer finished") : tr("%1 timers finished").arg(ids.size());
    call << tr("Clock") << quint32(0) << QStringLiteral("alarm-symbolic") << title
         << tr("Open Clock to restart or dismiss.") << QStringList{}
         << QVariantMap{{"transient", true}, {"urgency", QVariant::fromValue(quint8(2))}} << 15000;
    sending_ = true;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, ids] {
        const QDBusPendingReply<quint32> reply = *watcher;
        watcher->deleteLater();
        receipt(ids, !reply.isError() && reply.value() != 0);
    });
}

void Service::receipt(const QStringList &ids, bool delivered)
{
    sending_ = false;
    if (delivered) {
        for (const auto &id : ids) {
            const auto state = store_.request({{"action", "delivered"}, {"id", id}});
            if (!state.value("error").toString().isEmpty())
                acknowledged_.insert(id);
        }
        emit Changed();
    } else
        retryAt_ = elapsedMs() + 5000;
    reconcile();
}
} // namespace HyprShelld::Clock
