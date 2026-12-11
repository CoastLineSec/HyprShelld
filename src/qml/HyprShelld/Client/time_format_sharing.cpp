#include "time_format_sharing.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

#include <utility>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Config1");
const QString path = QStringLiteral("/org/hyprshelld/Config1");

QDBusMessage message(const QString &method)
{
    auto call = QDBusMessage::createMethodCall(service, path, service, method);
    call.setAutoStartService(false);
    return call;
}

bool valid(const QVariantMap &data)
{
    const auto enabled = data.value("enabled");
    const auto status = data.value("status");
    if (enabled.metaType().id() != QMetaType::Bool || status.metaType().id() != QMetaType::QString) return false;
    const auto text = status.toString();
    if (text == "unavailable" || text == "read-only") return true;
    if (!enabled.toBool()) return text == "off";
    return text == "sharing" || text == "shared" || text == "different" || text == "failed";
}
} // namespace

TimeFormatSharing::TimeFormatSharing(QObject *parent)
    : TimeFormatSharing(QDBusConnection::sessionBus(), parent)
{
}

TimeFormatSharing::TimeFormatSharing(QDBusConnection bus, QObject *parent)
    : QObject(parent), bus_(std::move(bus))
{
    bus_.connect(service, path, service, QStringLiteral("TimeFormatSharingStatusChanged"), this, SLOT(invalidate()));
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &TimeFormatSharing::reset);
}

void TimeFormatSharing::setActive(bool active)
{
    if (active_ == active) return;
    active_ = active;
    reset();
}

void TimeFormatSharing::reset()
{
    ++generation_;
    busy_ = enabled_ = invalidated_ = false;
    status_ = QStringLiteral("loading");
    error_.clear();
    if (active_) read();
    emit changed();
}

void TimeFormatSharing::invalidate()
{
    if (!active_) return;
    if (busy_) {
        invalidated_ = true;
        return;
    }
    read();
    emit changed();
}

void TimeFormatSharing::refresh()
{
    if (!active_ || busy_) return;
    error_.clear();
    invalidate();
}

void TimeFormatSharing::read()
{
    busy_ = true;
    invalidated_ = false;
    const auto generation = ++generation_;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message("GetTimeFormatSharingStatus"), 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
        const QDBusPendingReply<QVariantMap> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        if (invalidated_) {
            read();
            return;
        }
        busy_ = false;
        const auto data = reply.isError() ? QVariantMap{} : reply.value();
        if (valid(data)) {
            enabled_ = data.value("enabled").toBool();
            status_ = data.value("status").toString();
        } else {
            enabled_ = false;
            status_ = QStringLiteral("disconnected");
        }
        emit changed();
    });
}

void TimeFormatSharing::setEnabled(bool enabled)
{
    if (enabled == enabled_ || (enabled && status_ != "off")) return;
    request(QStringLiteral("SetTimeFormatSharing"), {enabled});
}

void TimeFormatSharing::retry()
{
    if (enabled_ && (status_ == "different" || status_ == "failed"))
        request(QStringLiteral("RetryTimeFormatSharing"), {});
}

void TimeFormatSharing::request(const QString &method, const QVariantList &arguments)
{
    if (!active_ || busy_) return;
    busy_ = true;
    error_.clear();
    const auto generation = ++generation_;
    auto request = message(method);
    request.setArguments(arguments);
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(request, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
        const QDBusPendingReply<qulonglong> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        if (reply.isError())
            error_ = tr("Couldn’t confirm the sharing change. Refresh to check the current setting.");
        // The revision confirms only the local save. Read the publisher's result
        // even on a lost reply, without resending the request.
        read();
    });
    emit changed();
}

} // namespace HyprShelld
