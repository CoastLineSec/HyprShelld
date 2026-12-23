#include "service.h"
#include "protocol.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QUrl>
#include <utility>

namespace HyprShelld::Clock {
namespace {
constexpr auto notificationsPath = "/org/freedesktop/Notifications";
const QVariantMap readOp{{"action", "read"}};

bool barCommand(const QVariantMap &op, const QString &name)
{
    if (name == "read" || name == "focusPause" || name == "focusResume" || name == "focusDismiss")
        return op.size() == 1;
    if (name == "start") {
        const auto ms = QJsonValue::fromVariant(op.value("durationMs")).toInteger();
        return op.size() == 3 && op.contains("label") && op.value("label").toString().isEmpty() &&
               (ms == 60000 || ms == 300000 || ms == 900000);
    }
    if (op.value("id").toString().isEmpty())
        return false;
    if (name == "pause" || name == "resume" || name == "dismiss")
        return op.size() == 2;
    if (!op.contains("occurrence"))
        return false;
    if (name == "alarmDismiss")
        return op.size() == 3;
    return name == "alarmSnooze" && op.size() == 4 && !op.value("occurrence").toString().isEmpty() &&
           QJsonValue::fromVariant(op.value("minutes")).toInt() == 9;
}

QVariantMap selectFields(const QVariantMap &row, const QStringList &names)
{
    QVariantMap fields;
    for (const auto &name : names)
        fields.insert(name, row.value(name));
    return fields;
}

QVariantList selectRows(const QVariantList &rows, const QStringList &names)
{
    QVariantList result;
    for (const auto &row : rows)
        result.append(selectFields(row.toMap(), names));
    return result;
}
} // namespace

Service::Service(QDBusConnection bus, const QString &directory, Authorized authorized)
    : bus_(bus), store_(directory), alarms_(directory), sound_(directory), stopwatch_(directory),
      focus_(directory), authorized_(std::move(authorized))
{
    connect(&sound_, &Sound::changed, this, &Service::Changed);
    wake_.setSingleShot(true);
    wake_.setTimerType(Qt::PreciseTimer);
    connect(&wake_, &QTimer::timeout, this, &Service::reconcile);
    auto *watcher = new QDBusServiceWatcher(BannerProtocol::shellServer, bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &before, const QString &after) {
                if (!before.isEmpty())
                    banners_.clear();
                if (!after.isEmpty()) {
                    retryAt_ = 0;
                    reconcile();
                }
            });
    bus_.connect(BannerProtocol::shellServer, notificationsPath, BannerProtocol::server, "NotificationClosed",
                 this, SLOT(bannerClosed(uint, uint, QDBusMessage)));
    bus_.connect(BannerProtocol::shellServer, notificationsPath, BannerProtocol::server, "ActionInvoked",
                 this, SLOT(actionInvoked(uint, QString, QDBusMessage)));
}

void Service::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    if (enabled_)
        reconcile();
    else {
        wake_.stop();
        retireBanners({});
        sound_.setRinging({});
        sound_.stop();
    }
    emit Changed();
}

QVariantMap Service::snapshot(bool bar)
{
    auto state = store_.request(readOp);
    state.insert(alarms_.request(readOp));
    if (!bar) {
        state.insert(sound_.request(readOp));
        state.insert(stopwatch_.request(readOp));
    }
    state.insert(focus_.request(readOp));
    if (bar) {
        state["timers"] = selectRows(state.value("timers").toList(), {"id", "status", "remainingMs"});
        state["alarms"] = selectRows(state.value("alarms").toList(),
                                     {"id", "enabled", "ringing", "snoozed", "nextMs", "occurrence"});
        state["focus"] = selectFields(state.value("focus").toMap(), {"status", "phase", "remainingMs"});
    }
    // A warning from a different page must never make a successful save look like a failed command.
    if (state.contains("error"))
        state["warning"] = state.take("error");
    state.insert("sampleMs", elapsedMs());
    return state;
}

QByteArray Service::Request(const QByteArray &data)
{
    if (!calledFromDBus() || data.size() > 4096)
        return {};
    auto request = QJsonDocument::fromJson(data).object().toVariantMap();
    const auto command = request.value("action").toString();
    const auto sender = message().service();
    if (command == "quiet") {
        if (request.size() != 1 || !authorized_(sender, Peer::Notifications))
            return {};
        const auto plan = focus_.request(readOp);
        const auto session = plan.value("focus").toMap();
        const bool quiet = enabled_ && !plan.contains("error") && session.value("quiet").toBool() &&
                           session.value("status") == "running" && session.value("phase") == "work" &&
                           session.value("remainingMs").toLongLong() > 0;
        return encode({{"quiet", quiet}});
    }
    const bool bar = !authorized_(sender, Peer::Application);
    if (bar && (!authorized_(sender, Peer::Bar) || !barCommand(request, command)))
        return {};
    if (!enabled_)
        return encode({{"unavailable", true}});
    if (command == "read")
        return encode(snapshot(bar));
    static const QSet<QString> timers{"start", "restart", "pause", "resume", "remove", "dismiss"};
    static const QSet<QString> alarms{"alarmSave", "alarmEnable", "alarmRemove", "alarmDismiss",
                                      "alarmSnooze"};
    static const QSet<QString> focus{"focusStart", "focusPause", "focusResume",
                                     "focusSkip",  "focusStop",  "focusDismiss"};
    QVariantMap update;
    if (timers.contains(command))
        update = store_.request(request);
    else if (alarms.contains(command))
        update = alarms_.request(request);
    else if (focus.contains(command))
        update = focus_.request(request);
    else if (command.startsWith("stopwatch"))
        update = stopwatch_.request(request);
    else if (command == "soundSave" || command == "soundPreview" || command == "soundStop") {
        const auto path = request.value("path").toString();
        if (!path.isEmpty()) {
            const QUrl url(path, QUrl::TolerantMode);
            if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty() || url.hasQuery() ||
                url.hasFragment()) {
                auto result = snapshot(bar);
                result["error"] = tr("Choose a local WAV file.");
                return encode(result);
            }
            request["path"] = url.toLocalFile();
        }
        update = sound_.request(request);
    } else
        return {};
    reconcile();
    auto result = snapshot(bar);
    if (update.contains("error"))
        result["error"] = update.value("error");
    else
        emit Changed();
    return encode(result);
}

void Service::reconcile()
{
    if (!enabled_)
        return;
    wake_.stop();
    const bool timersChanged = store_.tick();
    const bool alarmsChanged = alarms_.tick();
    const bool focusChanged = focus_.tick();
    if (timersChanged || alarmsChanged || focusChanged)
        emit Changed();
    const auto timers = store_.request(readOp);
    const auto alarms = alarms_.request(readOp);
    auto state = timers;
    state.insert(alarms);
    const auto plan = focus_.request(readOp);
    state.insert(plan);
    qint64 wait = -1;
    const auto schedule = [&wait](qint64 delay) { wait = wait < 0 ? delay : qMin(wait, delay); };
    // A one-second ceiling catches wake and civil clock changes without polling while idle.
    for (const auto &value : timers.value("timers").toList()) {
        const auto timer = value.toMap();
        if (timer.value("status") == "running")
            schedule(timers.contains("error")
                         ? 5000
                         : qBound(50LL, timer.value("remainingMs").toLongLong(), 1000LL));
    }
    const auto session = plan.value("focus").toMap();
    if (session.value("status") == "running")
        schedule(plan.contains("error") ? 5000
                                        : qBound(50LL, session.value("remainingMs").toLongLong(), 1000LL));
    QSet<QString> active;
    for (const auto &value : alarms.value("alarms").toList()) {
        const auto alarm = value.toMap();
        if (alarm.value("ringing").toBool())
            active.insert(alarm.value("occurrence").toString());
        if (alarm.value("nextMs").toLongLong() > 0)
            schedule(alarms.contains("error") ? 5000 : 1000);
    }
    sound_.setRinging(active.values());
    retireBanners(active);
    if (!sending_) {
        if (retryAt_ <= elapsedMs())
            notify(state);
        if (retryAt_ > 0)
            schedule(qMax<qint64>(100, retryAt_ - elapsedMs()));
    }
    if (wait >= 0)
        wake_.start(int(wait));
}

void Service::notify(const QVariantMap &state)
{
    retryAt_ = 0;
    Notice next;
    QSet<QString> pending;
    auto collect = [&](const QVariantMap &ack) {
        const auto token = ack.value("occurrence", ack.value("id")).toString();
        pending.insert(token);
        if (acknowledged_.contains(token)) {
            receipt(ack);
            retryAt_ = elapsedMs() + 5000;
            return false;
        }
        return true;
    };
    for (const auto &item : state.value("alarms").toList()) {
        const auto alarm = item.toMap();
        // Notification actions are bound to both bus owners. Renew a lost binding only for
        // the unexpired part of the original banner, never for a dismissed or historical alert.
        const bool first = alarm.value("pending").toBool();
        const int timeout = first ? 60000 : alarm.value("bannerMs").toInt();
        if (!timeout || (!first && banners_.contains(alarm.value("occurrence").toString())))
            continue;
        QVariantMap ack{{"action", "alarmDelivered"},
                        {"id", alarm.value("id")},
                        {"occurrence", alarm.value("occurrence")}};
        if (collect(ack) && next.receipts.isEmpty())
            next = {tr("Alarm"), tr("Your scheduled alarm is ringing."), {ack}, timeout};
    }
    for (const auto &item : state.value("timers").toList()) {
        const auto timer = item.toMap();
        if (!timer.value("pending").toBool())
            continue;
        QVariantMap ack{{"action", "delivered"}, {"id", timer.value("id")}};
        if (collect(ack) && !next.alarmMs)
            next.receipts.append(ack);
    }
    const auto session = state.value("focus").toMap();
    if (session.value("pending").toBool()) {
        QVariantMap ack{{"action", "focusDelivered"}, {"occurrence", session.value("occurrence")}};
        if (collect(ack) && next.receipts.isEmpty()) {
            if (session.value("status") == "finished")
                next = {tr("Focus complete"), tr("All rounds are finished."), {ack}};
            else if (session.value("phase") == "break")
                next = {
                    tr("Time for a break"), tr("Your next focus interval will start automatically."), {ack}};
            else
                next = {tr("Back to focus"), tr("Your break is over."), {ack}};
        }
    }
    acknowledged_.intersect(pending);
    if (next.receipts.isEmpty())
        return;
    if (next.title.isEmpty()) {
        const auto count = next.receipts.size();
        next.title = count == 1 ? tr("Timer finished") : tr("%1 timers finished").arg(count);
        next.body = tr("Open Clock to restart or dismiss.");
    }
    send(next);
}

void Service::send(const Notice &notice)
{
    const auto owner = bus_.interface()->serviceOwner(BannerProtocol::shellServer).value();
    if (owner.isEmpty() || !authorized_(owner, Peer::Notifications)) {
        if (owner.isEmpty())
            bus_.asyncCall(BannerProtocol::startShellService());
        retryAt_ = elapsedMs() + 5000;
        return;
    }
    auto call = QDBusMessage::createMethodCall(owner, notificationsPath, BannerProtocol::server, "Notify");
    call.setAutoStartService(false);
    // Keep labels private even when the desktop allows lock screen previews.
    QStringList actions;
    if (notice.alarmMs)
        actions = {"snooze", tr("Snooze 9 min"), "dismiss", tr("Dismiss")};
    call << tr("Clock") << quint32(0) << QStringLiteral("alarm-symbolic") << notice.title << notice.body
         << actions << QVariantMap{{"transient", true}, {"urgency", QVariant::fromValue(quint8(2))}}
         << (notice.alarmMs ? notice.alarmMs : 15000);
    sending_ = true;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, notice, owner] {
        const QDBusPendingReply<quint32> reply = *watcher;
        watcher->deleteLater();
        sending_ = false;
        if (reply.isError() || !reply.value() ||
            (notice.alarmMs && bus_.interface()->serviceOwner(BannerProtocol::shellServer).value() != owner))
            retryAt_ = elapsedMs() + 5000;
        else {
            if (notice.alarmMs) {
                const auto &ack = notice.receipts.first();
                banners_.insert(ack.value("occurrence").toString(), {owner, reply.value(), ack});
            }
            for (const auto &ack : notice.receipts)
                receipt(ack);
            emit Changed();
        }
        if (!enabled_)
            retireBanners({});
        else
            reconcile();
    });
}

void Service::receipt(const QVariantMap &ack)
{
    QVariantMap result;
    if (ack.value("action") == "alarmDelivered")
        result = alarms_.request(ack);
    else if (ack.value("action") == "focusDelivered")
        result = focus_.request(ack);
    else
        result = store_.request(ack);
    if (result.contains("error"))
        acknowledged_.insert(ack.value("occurrence", ack.value("id")).toString());
}

void Service::retireBanners(const QSet<QString> &active)
{
    for (auto it = banners_.begin(); it != banners_.end();) {
        if (active.contains(it.key())) {
            ++it;
            continue;
        }
        auto close = QDBusMessage::createMethodCall(it->owner, notificationsPath, BannerProtocol::server,
                                                    "CloseNotification");
        close << it->id;
        bus_.asyncCall(close);
        it = banners_.erase(it);
    }
}

void Service::bannerClosed(uint id, uint reason, const QDBusMessage &message)
{
    if (!enabled_ || (reason != 1 && reason != 2))
        return;
    for (auto it = banners_.begin(); it != banners_.end(); ++it) {
        if (it->owner != message.service() || it->id != id)
            continue;
        auto op = it->receipt;
        op["action"] = "alarmBannerClosed";
        if (!alarms_.request(op).contains("error"))
            banners_.erase(it);
        return;
    }
}

void Service::actionInvoked(uint id, const QString &action, const QDBusMessage &message)
{
    if (!enabled_ || (action != "snooze" && action != "dismiss"))
        return;
    for (auto it = banners_.begin(); it != banners_.end(); ++it) {
        if (it->owner != message.service() || it->id != id)
            continue;
        auto op = it->receipt;
        op["action"] = action == "snooze" ? "alarmSnooze" : "alarmDismiss";
        banners_.erase(it);
        alarms_.request(op);
        reconcile();
        emit Changed();
        return;
    }
}
} // namespace HyprShelld::Clock
