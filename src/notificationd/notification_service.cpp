#include "notification_service.h"
#include "banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <utility>
#include <cstdlib>
#include <systemd/sd-login.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maxActive = 256;
constexpr qsizetype maxHistory = 50;
constexpr qsizetype maxTextUnits = 32 * 1024;
constexpr int defaultTimeoutMs = 5000;
}

void NotificationService::watchRenderer()
{
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::renderer, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { rendererOwner_ = owner; });
    rendererOwner_ = bus_.interface()->serviceOwner(BannerProtocol::renderer).value();
}

void NotificationService::sendSnapshot(const QString &subscription, const QString &renderer)
{
    rendererOwner_ = renderer;
    // The ordered snapshot restores center entries. Only a subsequent Notify can present a banner.
    sendToRenderer(BannerProtocol::snapshotStarted, {subscription});
    for (const auto id : std::as_const(creationOrder_))
        sendItem(BannerProtocol::itemChanged, id);
    sendToRenderer(BannerProtocol::historyPolicy, {historyEnabled_});
    for (const auto &item : std::as_const(history_))
        sendHistoryItem(item);
    sendToRenderer(BannerProtocol::snapshotReady, {subscription});
}

void NotificationService::sendToRenderer(const QString &member, const QVariantList &arguments) const
{
    if (rendererOwner_.isEmpty())
        return;
    // Address the role so a renderer that has released it cannot receive notification text.
    auto update = QDBusMessage::createTargetedSignal(BannerProtocol::renderer, BannerProtocol::path,
                                                     BannerProtocol::renderer, member);
    update.setAutoStartService(false);
    update.setArguments(arguments);
    bus_.send(update);
}

void NotificationService::sendItem(const QString &member, quint32 id) const
{
    if (rendererOwner_.isEmpty())
        return;
    const auto item = active_.constFind(id);
    if (item == active_.cend())
        sendToRenderer(member, {0U, QString(), QString(), QString()});
    else
        sendToRenderer(member, {id, item->text.appName, item->text.summary, item->text.body});
}

bool NotificationCenterControl::authorizedRenderer()
{
    // Check the sender against the broker at call time, including a renderer handoff still in our event queue.
    const auto renderer = connection().interface()->serviceOwner(BannerProtocol::renderer);
    if (!renderer.isValid() || renderer.value() != message().service()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the active renderer can manage notifications."));
        return false;
    }
    return true;
}

void NotificationCenterControl::RequestSnapshot(const QString &subscription)
{
    if (!authorizedRenderer())
        return;
    if (subscription.size() != 36 || QUuid::fromString(subscription).isNull()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Expected a subscription UUID."));
        return;
    }
    service_.sendSnapshot(subscription, message().service());
}

QStringList NotificationService::lockPreview() const
{
    const auto record = std::max_element(active_.cbegin(), active_.cend(), [](const Notification &a, const Notification &b) {
        return a.delivery < b.delivery;
    });
    if (record == active_.cend())
        return {};
    return {QString::number(active_.size()), record->text.appName, record->text.summary, record->text.body};
}

QStringList NotificationCenterControl::GetLockPreview()
{
    const auto sender = connection().interface()->servicePid(message().service());
    char *unit = nullptr;
    const bool locker = sender.isValid() && sender.value() > 0
        && sd_pid_get_user_unit(sender.value(), &unit) >= 0 && qstrcmp(unit, "hyprshelld-lock.service") == 0;
    std::free(unit);
    if (!locker) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the managed lock screen may read a preview."));
        return {};
    }
    setDelayedReply(true);
    service_.answerLockQuery(message(), NotificationService::LockQuery::Preview);
    return {};
}

void NotificationService::answerLockQuery(const QDBusMessage &call, LockQuery query)
{
    if (!configBus_.isConnected()) {
        bus_.send(call.createReply(QVariant::fromValue(QStringList{})));
        return;
    }
    // Read current consent for each refresh, including when the locker uses a cached layout.
    const auto config = QStringLiteral("org.hyprshelld.Config1");
    const auto owner = configBus_.interface()->serviceOwner(config).value();
    if (owner.isEmpty()) {
        bus_.send(call.createReply(QVariant::fromValue(QStringList{})));
        return;
    }
    auto request = QDBusMessage::createMethodCall(owner, QStringLiteral("/org/hyprshelld/Config1"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    request.setAutoStartService(false);
    request << config << QStringLiteral("HideLockScreenNotifications");
    auto *watcher = new QDBusPendingCallWatcher(configBus_.asyncCall(request, 200), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, call, config, owner, query] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        const QVariant preference = reply.isValid() ? reply.value().variant() : QVariant{};
        QStringList result;
        if (preference.metaType().id() == QMetaType::Bool && !preference.toBool()
            && configBus_.interface()->serviceOwner(config).value() == owner)
            result = query == LockQuery::Capabilities ? QStringList{QStringLiteral("body")} : lockPreview();
        bus_.send(call.createReply(QVariant::fromValue(result)));
    });
}

void NotificationCenterControl::ClearHistory()
{
    if (authorizedRenderer())
        service_.clearHistory();
}

void NotificationCenterControl::Dismiss(quint32 id)
{
    if (!authorizedRenderer())
        return;
    if (!service_.dismiss(id))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown notification ID."));
}

bool NotificationService::dismiss(quint32 id)
{
    return close(id, CloseReason::Dismissed);
}

void NotificationService::setHistoryEnabled(bool enabled)
{
    if (historyEnabled_ == enabled)
        return;
    historyEnabled_ = enabled;
    if (!enabled) {
        history_.clear();
        // Active notifications stay visible, but an old opt-in cannot authorize future retention.
        for (auto &record : active_)
            record.eligibleForHistory = false;
    }
    sendToRenderer(BannerProtocol::historyPolicy, {enabled});
}

void NotificationService::clearHistory()
{
    history_.clear();
    sendToRenderer(BannerProtocol::historyCleared, {});
}

void NotificationService::sendHistoryItem(const ExpiredNotification &item) const
{
    sendToRenderer(BannerProtocol::historyAdded, {item.id, item.text.appName, item.text.summary, item.text.body});
}

void NotificationService::retainExpired(quint32 id, const Text &text)
{
    if (history_.size() == maxHistory) {
        const auto oldest = history_.takeFirst();
        sendToRenderer(BannerProtocol::historyRemoved, {oldest.id});
    }
    history_.append({id, text});
    sendHistoryItem(history_.last());
}

QStringList NotificationService::GetCapabilities()
{
    if (!rendererOwner_.isEmpty())
        return {QStringLiteral("body")};
    setDelayedReply(true);
    answerLockQuery(message(), LockQuery::Capabilities);
    return {};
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
                                    const QVariantMap &hints, int expire_timeout)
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
        } while (id == 0 || active_.contains(id) || std::ranges::any_of(history_,
                 [id](const auto &item) { return item.id == id; }));
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
        connect(timer, &QTimer::timeout, this, [this, id] { close(id, CloseReason::Expired); });
        creationOrder_.append(id);
        record = active_.insert(id, Notification{{}, timer});
    } else if (record == active_.end()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown notification ID."));
        return 0;
    }

    record->text = {app_name, summary, body};
    record->delivery = ++delivery_;
    const auto transient = hints.constFind(QStringLiteral("transient"));
    // A malformed transient hint cannot opt a notification into retention.
    record->eligibleForHistory = historyEnabled_ && (transient == hints.cend()
        || (transient->metaType().id() == QMetaType::Bool && !transient->toBool()));
    if (expire_timeout == 0)
        record->timer->stop();
    else
        record->timer->start(expire_timeout == -1 ? defaultTimeoutMs : expire_timeout);
    bannerId_ = id;
    sendItem(BannerProtocol::itemChanged, id);
    sendItem(BannerProtocol::changed, id);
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
    if (reason == CloseReason::Expired && record->eligibleForHistory)
        retainExpired(id, record->text);
    active_.erase(record);
    creationOrder_.removeOne(id);
    sendToRenderer(BannerProtocol::itemRemoved, {id});
    if (bannerId_ == id) {
        bannerId_ = 0;
        sendItem(BannerProtocol::changed, 0);
    }
    Q_EMIT NotificationClosed(id, static_cast<quint32>(reason));
    return true;
}

} // namespace HyprShelld
