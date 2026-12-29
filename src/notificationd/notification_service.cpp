#include "notification_service.h"
#include "banner_protocol.h"
#include "application/session_bus_peer.h"
#include "clockd/protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
constexpr qsizetype maxActive = 256;
constexpr qsizetype maxHistory = 50;
constexpr qsizetype maxTextUnits = 32 * 1024;
constexpr int defaultTimeoutMs = 5000;

bool validActions(const QStringList &values)
{
    if (values.size() > 6 || values.size() % 2 != 0)
        return false;
    for (qsizetype i = 0; i < values.size(); ++i) {
        const auto &value = values.at(i);
        if (value.size() > (i % 2 ? 64 : 128) || value.trimmed().isEmpty()
            || std::ranges::any_of(value, [](QChar c) {
                return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
                    || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph;
            }))
            return false;
        if (i % 2 == 0) {
            for (qsizetype k = 0; k < i; k += 2) {
                if (values.at(k) == value)
                    return false;
            }
        }
    }
    return true;
}
}

NotificationService::NotificationService(const QDBusConnection &bus, const QDBusConnection &configBus, bool shellOnly)
    : bus_(bus), configBus_(configBus), shellOnly_(shellOnly)
{
    // Wait until notificationd has registered its bus name before asking Clock for focus state.
    QTimer::singleShot(0, this, &NotificationService::watchFocus);
    actionSenders_.setConnection(bus_);
    actionSenders_.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&actionSenders_, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &sender) {
        const auto ids = creationOrder_;
        for (const auto id : ids) {
            const auto entry = active_.constFind(id);
            if (entry != active_.cend() && entry->sender == sender && !entry->actions.isEmpty())
                close(id, CloseReason::ClosedByRequest);
        }
    });
}

void NotificationService::watchFocus()
{
    if (!bus_.connect(Clock::busName, Clock::busPath, Clock::busName, "Changed",
                      this, SLOT(focusChanged(QDBusMessage))))
        return;
    auto *watcher = new QDBusServiceWatcher(Clock::busName, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setClockOwner(owner); });
    setClockOwner(bus_.interface()->serviceOwner(Clock::busName).value());
}

void NotificationService::setClockOwner(const QString &owner)
{
    ++focusGeneration_;
    setQuiet(false);
    clockOwner_ = {};
    if (owner.isEmpty() || !isSessionBusPeer(bus_, owner, "hyprshelld-clockd.service", HYPRSHELLD_CLOCKD_EXECUTABLE))
        return;
    clockOwner_ = owner;
    readFocus();
}

void NotificationService::focusChanged(const QDBusMessage &message)
{
    if (!clockOwner_.isEmpty() && message.service() == clockOwner_)
        readFocus();
}

void NotificationService::readFocus()
{
    // Ask only for the suppression flag. Never start Clock or request session contents.
    auto request = QDBusMessage::createMethodCall(clockOwner_, Clock::busPath, Clock::busName, "Request");
    request.setAutoStartService(false);
    request << Clock::encode({{"action", "quiet"}});
    const auto generation = ++focusGeneration_;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(request, 500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const QDBusPendingReply<QByteArray> reply = *watcher;
        watcher->deleteLater();
        if (generation != focusGeneration_)
            return;
        const auto data = reply.isValid() ? reply.value() : QByteArray{};
        setQuiet(!data.isEmpty() && data.size() <= 256 &&
                 QJsonDocument::fromJson(data).object().value("quiet").toBool() &&
                 bus_.interface()->serviceOwner(Clock::busName).value() == clockOwner_);
    });
}

void NotificationService::setQuiet(bool enabled)
{
    quiet_ = enabled;
    if (quiet_ && bannerId_ && !bannerExempt_) {
        bannerId_ = 0;
        sendItem(BannerProtocol::changed, 0);
    }
}

void NotificationService::watchActionSenders()
{
    QStringList senders;
    for (const auto &record : std::as_const(active_)) {
        if (!record.actions.isEmpty())
            senders.append(record.sender);
    }
    senders.removeDuplicates();
    actionSenders_.setWatchedServices(senders);
}

bool NotificationService::isRenderer(const QString &sender) const
{
    return !sender.isEmpty() && sender == bus_.interface()->serviceOwner(BannerProtocol::renderer).value()
        && isSessionBusPeer(bus_, sender, "hyprshelld-bard.service", HYPRSHELLD_BARD_EXECUTABLE);
}

void NotificationService::setRenderer(const QString &owner)
{
    if (owner != rendererOwner_)
        bannerId_ = 0;
    rendererOwner_ = isRenderer(owner) ? owner : QString{};
}

void NotificationService::watchRenderer()
{
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::renderer, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setRenderer(owner); });
    setRenderer(bus_.interface()->serviceOwner(BannerProtocol::renderer).value());
}

void NotificationService::sendSnapshot(const QString &subscription, const QString &renderer)
{
    bannerId_ = 0;
    rendererOwner_ = renderer;
    // The ordered snapshot restores center entries. Only a subsequent Notify can present a banner.
    sendToRenderer(BannerProtocol::snapshotStarted, {subscription});
    for (const auto id : std::as_const(creationOrder_)) {
        auto &record = active_[id];
        if (!record.actions.isEmpty())
            record.token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        sendItem(BannerProtocol::itemChanged, id);
    }
    sendToRenderer(BannerProtocol::historyPolicy, {historyEnabled_});
    for (const auto &item : std::as_const(history_))
        sendHistoryItem(item);
    sendToRenderer(BannerProtocol::snapshotReady, {subscription});
}

void NotificationService::sendToRenderer(const QString &member, const QVariantList &arguments) const
{
    if (rendererOwner_.isEmpty())
        return;
    // Never allow a role handoff to redirect a pending preview.
    auto update = QDBusMessage::createTargetedSignal(rendererOwner_, BannerProtocol::path,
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
    else if (member == BannerProtocol::itemChanged && !item->actions.isEmpty()) {
        QStringList labels;
        for (qsizetype i = 1; i < item->actions.size(); i += 2)
            labels.append(item->actions.at(i));
        sendToRenderer(BannerProtocol::actionableItem, {id, item->text.appName, item->text.summary,
            item->text.body, item->token, labels});
    } else
        sendToRenderer(member, {id, item->text.appName, item->text.summary, item->text.body});
}

bool NotificationCenterControl::authorizedRenderer()
{
    // Check the sender against the broker at call time, including a renderer handoff still in our event queue.
    if (!service_.isRenderer(message().service())) {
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
    if (!isSessionBusPeer(connection(), message().service(), "hyprshelld-lock.service",
                          HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE)) {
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
    if (owner.isEmpty() || (shellOnly_ && !isSessionBusPeer(configBus_, owner,
            "hyprshelld-configd.service", HYPRSHELLD_CONFIGD_EXECUTABLE))) {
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

void NotificationCenterControl::InvokeAction(quint32 id, const QString &token, quint32 index)
{
    if (!authorizedRenderer())
        return;
    if (!service_.invokeAction(id, token, index))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("This action is no longer available."));
}

bool NotificationService::invokeAction(quint32 id, const QString &token, quint32 index)
{
    const auto item = active_.constFind(id);
    if (item == active_.cend() || token.isEmpty() || item->token != token
        || index >= quint32(item->actions.size() / 2))
        return false;
    auto invocation = QDBusMessage::createTargetedSignal(item->sender,
        QStringLiteral("/org/freedesktop/Notifications"), BannerProtocol::server, QStringLiteral("ActionInvoked"));
    invocation.setAutoStartService(false);
    invocation << id << item->actions.at(index * 2);
    return bus_.send(invocation) && close(id, CloseReason::Dismissed);
}

void NotificationCenterControl::Dismiss(quint32 id)
{
    if (!authorizedRenderer())
        return;
    if (!service_.dismiss(id))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown notification ID."));
}

void NotificationCenterControl::DismissVersion(quint32 id, const QString &version)
{
    if (authorizedRenderer() && !service_.finishBanner(id, version, true))
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("The notification changed."));
}

void NotificationCenterControl::ReleaseBanner(quint32 id, const QString &version)
{
    if (authorizedRenderer())
        service_.finishBanner(id, version, false);
}

bool NotificationService::finishBanner(quint32 id, const QString &version, bool dismissNotice)
{
    const auto item = active_.constFind(id);
    if (item == active_.cend() || bannerId_ != id || version != item->version)
        return false;
    if (dismissNotice)
        return dismiss(id);
    // The surface was withdrawn (e.g. fullscreen). Only relinquish the banner slot.
    bannerId_ = 0;
    return true;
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
        return {QStringLiteral("body"), QStringLiteral("actions")};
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
                                    const QString &summary, const QString &body, const QStringList &actions,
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

    const auto sender = message().service();
    if (!validActions(actions)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Expected up to three notification actions."));
        return 0;
    }
    if (shellOnly_
        && !isSessionBusPeer(bus_, sender, "hyprshelld-emaild.service", HYPRSHELLD_EMAILD_EXECUTABLE)
        && !isSessionBusPeer(bus_, sender, "hyprshelld-clockd.service", HYPRSHELLD_CLOCKD_EXECUTABLE)
        && !isSessionBusPeer(bus_, sender, "hyprshelld-weatherd.service", HYPRSHELLD_WEATHERD_EXECUTABLE)) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Untrusted notification sender."));
        return 0;
    }
    quint32 id = replaces_id;
    auto record = active_.find(id);
    const bool fresh = id == 0;
    if (fresh) {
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

    // Explicit private brokers allow notify-send replacements from another
    // invocation for plain notices. Actionable deliveries always bind to a peer.
    if (!record->sender.isEmpty() && record->sender != sender
        && (shellOnly_ || !record->actions.isEmpty() || !actions.isEmpty())) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Wrong notification owner."));
        return 0;
    }
    const bool watchChanged = record->actions.isEmpty() != actions.isEmpty();
    record->sender = sender;
    record->actions = actions;
    record->version = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record->token = actions.isEmpty() ? QString{} : record->version;
    if (watchChanged)
        watchActionSenders();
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
    sendItem(BannerProtocol::itemChanged, id);
    const auto urgency = hints.value("urgency");
    record->critical = urgency.typeId() == QMetaType::UChar && urgency.toUInt() == 2;
    const bool exempt = record->critical || (!clockOwner_.isEmpty() && sender == clockOwner_);
    // A replacement can change its own visible card, but never reopen a withdrawn
    // one or take the slot back from a newer notice.
    const auto current = active_.constFind(bannerId_);
    if (!rendererOwner_.isEmpty() && (!quiet_ || exempt) &&
        (bannerId_ == id || (fresh && (record->critical || current == active_.cend() || !current->critical)))) {
        bannerId_ = id;
        bannerExempt_ = exempt;
        // Old renderers keep receiving BannerChanged with its original signature.
        sendToRenderer(BannerProtocol::delivery, {id, record->version, record->critical, fresh});
        sendItem(BannerProtocol::changed, id);
    } else if (bannerId_ == id) {
        // A replacement may lower the urgency of an existing banner.
        bannerId_ = 0;
        sendItem(BannerProtocol::changed, 0);
    }
    return id;
}

void NotificationService::CloseNotification(quint32 id)
{
    const auto item = active_.constFind(id);
    if (item != active_.cend() && (shellOnly_ || !item->actions.isEmpty()) && item->sender != message().service()) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Wrong notification owner."));
        return;
    }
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
    const auto sender = record->sender;
    const bool watched = !record->actions.isEmpty();
    active_.erase(record);
    if (watched)
        watchActionSenders();
    creationOrder_.removeOne(id);
    sendToRenderer(BannerProtocol::itemRemoved, {id});
    if (bannerId_ == id) {
        bannerId_ = 0;
        sendItem(BannerProtocol::changed, 0);
    }
    if (shellOnly_) {
        auto closed = QDBusMessage::createTargetedSignal(sender,
            QStringLiteral("/org/freedesktop/Notifications"), BannerProtocol::server, QStringLiteral("NotificationClosed"));
        closed.setAutoStartService(false);
        closed << id << static_cast<quint32>(reason);
        bus_.send(closed);
    } else {
        Q_EMIT NotificationClosed(id, static_cast<quint32>(reason));
    }
    return true;
}

} // namespace HyprShelld
