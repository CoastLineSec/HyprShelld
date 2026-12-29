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
#include <QRandomGenerator>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
#ifndef HYPRSHELLD_NOTIFICATION_RECHECK_MS
#define HYPRSHELLD_NOTIFICATION_RECHECK_MS 45000
#endif

constexpr qsizetype maxActive = 256;
constexpr qsizetype maxHistory = 50;
constexpr qsizetype maxTextUnits = 32 * 1024;

// Application display strings are bounded and rendered as plain text. Action
// keys are opaque provider data and never go to the renderer.
QString displayText(QStringView source, qsizetype limit)
{
    QString result;
    for (const char32_t c : source.left(limit).toUcs4()) {
        const auto kind = QChar::category(c);
        if (kind == QChar::Other_Format && c != 0x200c && c != 0x200d)
            continue;
        if (kind == QChar::Other_Control || kind == QChar::Separator_Line || kind == QChar::Separator_Paragraph)
            result += u' ';
        else
            result += QChar::fromUcs4(c);
    }
    return result.trimmed();
}

QString applicationName(const QString &name)
{
    auto text = displayText(name, 128);
    // A public sender's display label must not select first-party artwork.
    if (text.startsWith(u"io.github.CoastLineSec.HyprShelld."))
        return NotificationService::tr("%1 (app)").arg(text);
    constexpr QStringView prefix = u"HyprShelld ";
    const auto id = text.startsWith(prefix) ? QStringView(text).sliced(prefix.size()) : QStringView(text);
    for (const auto reserved : {u"Files", u"Emaild", u"Contactsd", u"Calendard", u"Notepadd",
                                u"Weather", u"Clock", u"Calculator", u"Settings"}) {
        if (id == reserved)
            return NotificationService::tr("%1 (app)").arg(text);
    }
    return text;
}

QStringList applicationActions(const QStringList &values)
{
    QStringList actions;
    for (qsizetype i = 0; i < values.size(); i += 2) {
        const auto &key = values.at(i);
        const bool primary = key == u"default";
        if (key.trimmed().isEmpty() || (actions.size() == 6 && !primary))
            continue;
        bool duplicate = false;
        for (qsizetype k = 0; k < actions.size(); k += 2)
            duplicate |= actions.at(k) == key;
        if (duplicate)
            continue;
        auto label = displayText(values.value(i + 1), 64);
        if (label.isEmpty() && !primary)
            continue;
        if (actions.size() == 6)
            actions.remove(4, 2);
        actions << key << (label.isEmpty() ? NotificationService::tr("Open") : label);
    }
    return actions;
}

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
    : bus_(bus), configBus_(configBus), appBus_(shellOnly ? QDBusConnection(QString{}) : bus), shellOnly_(shellOnly)
{
    // notify-send also parses IDs as signed integers. Keep generated IDs in
    // that range, with an independent starting point for each daemon lifetime.
    lastId_ = QRandomGenerator::system()->generate() & 0x7fffffffU;
    // Wait until notificationd has registered its bus name before asking Clock for focus state.
    QTimer::singleShot(0, this, &NotificationService::watchFocus);
    actionSenders_.setConnection(bus_);
    actionSenders_.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&actionSenders_, &QDBusServiceWatcher::serviceUnregistered, this, &NotificationService::senderExited);
}

void NotificationService::senderExited(const QString &sender)
{
    const auto ids = creationOrder_;
    for (const auto id : ids) {
        auto entry = active_.find(id);
        if (entry == active_.end() || entry->sender != sender || entry->actions.isEmpty())
            continue;
        if (!entry->application) {
            close(id, CloseReason::ClosedByRequest);
            continue;
        }
        entry->actions.clear();
        entry->token.clear();
        sendItem(BannerProtocol::itemChanged, id);
        if (bannerId_ == id) {
            sendToRenderer(BannerProtocol::delivery, {id, entry->version, entry->critical, false});
            sendItem(BannerProtocol::changed, id);
        }
    }
    watchActionSenders();
}

void NotificationService::watchApplicationProvider()
{
    // A second connection separates the public application endpoint from
    // trusted shell traffic, even for calls to a unique name.
    appBus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                             QStringLiteral("notification-applications"));
    if (!appBus_.isConnected())
        return;
    claimDelay_ = new QTimer(this);
    claimDelay_->setSingleShot(true);
    claimDelay_->setTimerType(Qt::PreciseTimer);
    claimDelay_->setInterval(5000);
    connect(claimDelay_, &QTimer::timeout, this, &NotificationService::claimApplicationName);
    // Some brokers silently refresh their activation list. Recheck only
    // while an installed, stopped provider is keeping the name reserved.
    activationRecheck_ = new QTimer(this);
    activationRecheck_->setSingleShot(true);
    activationRecheck_->setInterval(HYPRSHELLD_NOTIFICATION_RECHECK_MS);
    connect(activationRecheck_, &QTimer::timeout, this, &NotificationService::claimApplicationName);
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::server, appBus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        activationRecheck_->stop();
        if (owner.isEmpty())
            claimDelay_->start();
        else
            claimDelay_->stop();
    });
    appBus_.connect("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "ActivatableServicesChanged", this, SLOT(claimApplicationName()));
    claimApplicationName();
}

void NotificationService::claimApplicationName()
{
    if (claimDelay_->isActive() || !appBus_.isConnected())
        return;
    activationRecheck_->stop();
    auto *broker = appBus_.interface();
    const auto owned = broker->isServiceRegistered(BannerProtocol::server);
    if (!owned.isValid() || owned.value())
        return;
    const auto available = broker->activatableServiceNames();
    if (!available.isValid() || available.value().contains(BannerProtocol::server)) {
        activationRecheck_->start();
        return;
    }
    const auto path = QStringLiteral("/org/freedesktop/Notifications");
    if (!appBus_.registerObject(path, this, QDBusConnection::ExportScriptableSlots |
                                          QDBusConnection::ExportScriptableSignals))
        return;
    const auto reply = broker->registerService(BannerProtocol::server,
        QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    if (!reply.isValid() || reply.value() != QDBusConnectionInterface::ServiceRegistered)
        appBus_.unregisterObject(path);
}

bool NotificationService::applicationCall() const
{
    return !shellOnly_ || connection().name() == appBus_.name();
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

void NotificationService::watchActionSenders(const QString &newApplication)
{
    QSet<QString> added;
    for (const auto &record : std::as_const(active_)) {
        if (!record.actions.isEmpty())
            added.insert(record.sender);
    }
    // Replacing the whole list briefly unsubscribes unchanged senders
    // and can miss an exit while another notice arrives or closes.
    for (const auto &sender : actionSenders_.watchedServices()) {
        if (!added.remove(sender))
            actionSenders_.removeWatchedService(sender);
    }
    for (const auto &sender : std::as_const(added))
        actionSenders_.addWatchedService(sender);
    if (!added.contains(newApplication))
        return;
    // A fire-and-forget sender can disconnect before the broker sees our
    // subscription. Check once after subscribing, without blocking delivery.
    auto check = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                "org.freedesktop.DBus", "NameHasOwner");
    check << newApplication;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(check, 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, newApplication] {
        const QDBusPendingReply<bool> present = *watcher;
        watcher->deleteLater();
        if (present.isValid() && !present.value())
            senderExited(newApplication);
    });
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
    return (item->application ? appBus_ : bus_).send(invocation) && close(id, CloseReason::Dismissed);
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
    if (applicationCall() || !rendererOwner_.isEmpty())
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

bool NotificationService::makeRoom(bool application)
{
    // Public traffic cannot evict shell alarms or consume their capacity.
    qsizetype count = 0;
    quint32 oldest = 0;
    quint32 routine = 0;
    for (const auto id : std::as_const(creationOrder_)) {
        const auto item = active_.constFind(id);
        if (item->application != application)
            continue;
        ++count;
        if (!oldest)
            oldest = id;
        if (!routine && !item->critical)
            routine = id;
    }
    return count < maxActive || (application && close(routine ? routine : oldest, CloseReason::Expired));
}

quint32 NotificationService::Notify(const QString &app_name, quint32 replaces_id, const QString &,
                                    const QString &summary, const QString &body, const QStringList &actions,
                                    const QVariantMap &hints, int expire_timeout)
{
    const bool app = applicationCall();
    const auto sender = message().service();
    if (!app) {
        if (!isSessionBusPeer(bus_, sender, "hyprshelld-emaild.service", HYPRSHELLD_EMAILD_EXECUTABLE)
            && !isSessionBusPeer(bus_, sender, "hyprshelld-clockd.service", HYPRSHELLD_CLOCKD_EXECUTABLE)
            && !isSessionBusPeer(bus_, sender, "hyprshelld-weatherd.service", HYPRSHELLD_WEATHERD_EXECUTABLE)
            && !isSessionBusPeer(bus_, sender, "hyprshelld-configd.service", HYPRSHELLD_CONFIGD_EXECUTABLE)) {
            sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Untrusted notification sender."));
            return 0;
        }
        if (expire_timeout < -1 || !validActions(actions)) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Invalid notification timeout or actions."));
            return 0;
        }
        if (app_name.size() + summary.size() + body.size() > maxTextUnits) {
            sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Notification text is too long."));
            return 0;
        }
    }

    quint32 id = replaces_id;
    auto record = active_.find(id);
    if (record != active_.end() && (record->application != app
        || (record->sender != sender && (!app || !record->actions.isEmpty())))) {
        if (!app) {
            sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Wrong notification owner."));
            return 0;
        }
        id = 0;
        record = active_.end();
    }
    const bool fresh = record == active_.end();
    if (fresh) {
        if (id && !app) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Unknown notification ID."));
            return 0;
        }
        if (!makeRoom(app)) {
            sendErrorReply(QDBusError::LimitsExceeded, QStringLiteral("Too many active notifications."));
            return 0;
        }
        if (!id) {
            do {
                lastId_ = (lastId_ + 1) & 0x7fffffffU;
                id = lastId_;
            } while (!id || active_.contains(id) || std::ranges::any_of(history_,
                     [id](const auto &item) { return item.id == id; }));
        } else if (history_.removeIf([id](const auto &item) { return item.id == id; })) {
            sendToRenderer(BannerProtocol::historyRemoved, {id});
        }
        auto *timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
        connect(timer, &QTimer::timeout, this, [this, id] { close(id, CloseReason::Expired); });
        creationOrder_.append(id);
        record = active_.insert(id, Notification{{}, timer});
        record->application = app;
    }

    const bool watched = !record->actions.isEmpty();
    record->sender = sender;
    record->actions = app ? applicationActions(actions) : actions;
    record->version = QUuid::createUuid().toString(QUuid::WithoutBraces);
    record->token = record->actions.isEmpty() ? QString{} : record->version;
    if (watched != !record->actions.isEmpty())
        watchActionSenders(app && !watched ? sender : QString{});
    record->text = app ? Text{applicationName(app_name), displayText(summary, 512), displayText(body, 4096)}
                       : Text{app_name, summary, body};
    record->delivery = ++delivery_;
    const auto transient = hints.constFind(QStringLiteral("transient"));
    // A malformed transient hint cannot opt a notification into retention.
    record->eligibleForHistory = historyEnabled_ && (transient == hints.cend()
        || (transient->metaType().id() == QMetaType::Bool && !transient->toBool()));
    const auto urgency = hints.value("urgency");
    record->critical = urgency.typeId() == QMetaType::UChar && urgency.toUInt() == 2;
    if (expire_timeout == 0 || (expire_timeout < 0 && app && record->critical))
        record->timer->stop();
    else
        record->timer->start(expire_timeout < 0 ? defaultTimeoutMs : expire_timeout);
    sendItem(BannerProtocol::itemChanged, id);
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
    if (item != active_.cend() && (item->application != applicationCall()
        || ((!item->application || !item->actions.isEmpty()) && item->sender != message().service()))) {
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
    const bool application = record->application;
    active_.erase(record);
    if (watched)
        watchActionSenders();
    creationOrder_.removeOne(id);
    sendToRenderer(BannerProtocol::itemRemoved, {id});
    if (bannerId_ == id) {
        bannerId_ = 0;
        sendItem(BannerProtocol::changed, 0);
    }
    if (!application) {
        auto closed = QDBusMessage::createTargetedSignal(sender,
            QStringLiteral("/org/freedesktop/Notifications"), BannerProtocol::server, QStringLiteral("NotificationClosed"));
        closed.setAutoStartService(false);
        closed << id << static_cast<quint32>(reason);
        bus_.send(closed);
    } else {
        auto closed = QDBusMessage::createSignal(QStringLiteral("/org/freedesktop/Notifications"),
                                                  BannerProtocol::server, QStringLiteral("NotificationClosed"));
        closed << id << static_cast<quint32>(reason);
        appBus_.send(closed);
    }
    return true;
}

} // namespace HyprShelld
