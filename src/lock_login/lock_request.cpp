#include "lock_request.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
constexpr auto bus = "org.freedesktop.systemd1";
constexpr auto managerPath = "/org/freedesktop/systemd1";
constexpr auto managerInterface = "org.freedesktop.systemd1.Manager";
constexpr auto unit = "hyprshelld-lock.service";
constexpr int timeoutMs = 1500;

QDBusMessage managerCall(const QString &method)
{
    auto call = QDBusMessage::createMethodCall(QString::fromLatin1(bus),
        QString::fromLatin1(managerPath), QString::fromLatin1(managerInterface), method);
    call.setAutoStartService(false);
    return call;
}
}

LockRequest::LockRequest(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection))
{
    poll_.setInterval(2000);
    connect(&poll_, &QTimer::timeout, this, &LockRequest::refresh);
    auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(bus), connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &) {
            ++generation_;
            refreshing_ = false;
            if (pending_) {
                pending_ = false;
                error_ = tr("The lock request could not be confirmed. Check your desktop before trying again.");
                emit requestFinished(false);
            }
            unavailable();
            if (active_)
                refresh();
        });
}

void LockRequest::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (active_) {
        poll_.start();
        refresh();
    } else {
        poll_.stop();
    }
    emit changed();
}

QString LockRequest::statusText() const
{
    if (pending_)
        return tr("Requesting the lock screen…");
    if (status_ == u"running")
        return tr("The HyprShelld lock process is running. This does not confirm that the session is locked.");
    if (status_ == u"starting")
        return tr("The lock screen is starting. Locking is not yet confirmed.");
    if (status_ == u"failed")
        return tr("The lock process failed. Do not assume your session is locked.");
    if (status_ == u"idle")
        return tr("HyprShelld's lock process is not running. Another lock screen may still be active.");
    return tr("Lock runtime status is unavailable. You can still request the lock screen.");
}

void LockRequest::unavailable()
{
    status_ = QStringLiteral("unavailable");
    emit changed();
}

void LockRequest::requestLock()
{
    if (pending_)
        return;
    ++generation_;
    refreshing_ = false;
    pending_ = true;
    error_.clear();
    emit changed();
    const auto generation = generation_;
    auto call = managerCall(QStringLiteral("StartUnit"));
    // Starting an already active unit is a no-op. Never restart an active lock
    // or replace a conflicting stop job to apply appearance changes.
    call.setArguments({QString::fromLatin1(unit), QStringLiteral("fail")});
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, generation](QDBusPendingCallWatcher *finished) {
            QDBusPendingReply<QDBusObjectPath> reply = *finished;
            finished->deleteLater();
            if (generation != generation_)
                return;
            pending_ = false;
            const bool accepted = !reply.isError()
                && reply.value().path().startsWith(u"/org/freedesktop/systemd1/job/");
            if (accepted) {
                status_ = QStringLiteral("starting");
            } else {
                error_ = tr("Could not confirm the lock request. Check that Hyprlock and the HyprShelld lock unit are installed, and check your desktop before retrying.");
            }
            emit changed();
            emit requestFinished(accepted);
            refresh();
        });
}

void LockRequest::refresh()
{
    if (refreshing_)
        return;
    refreshing_ = true;
    const auto generation = generation_;
    auto call = managerCall(QStringLiteral("LoadUnit"));
    call.setArguments({QString::fromLatin1(unit)});
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, generation](QDBusPendingCallWatcher *finished) {
            QDBusPendingReply<QDBusObjectPath> reply = *finished;
            finished->deleteLater();
            if (generation != generation_)
                return;
            if (reply.isError() || !reply.value().path().startsWith(u"/org/freedesktop/systemd1/unit/")) {
                refreshing_ = false;
                unavailable();
                return;
            }
            auto properties = QDBusMessage::createMethodCall(QString::fromLatin1(bus),
                reply.value().path(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
            properties.setAutoStartService(false);
            properties.setArguments({QStringLiteral("org.freedesktop.systemd1.Unit")});
            auto *propertyWatcher = new QDBusPendingCallWatcher(connection_.asyncCall(properties, timeoutMs), this);
            connect(propertyWatcher, &QDBusPendingCallWatcher::finished, this,
                [this, generation](QDBusPendingCallWatcher *finishedProperties) {
                    QDBusPendingReply<QVariantMap> snapshot = *finishedProperties;
                    finishedProperties->deleteLater();
                    if (generation != generation_)
                        return;
                    refreshing_ = false;
                    const auto values = snapshot.value();
                    if (snapshot.isError() || values.value(QStringLiteral("Id")) != QString::fromLatin1(unit)
                        || values.value(QStringLiteral("LoadState")) != QStringLiteral("loaded")) {
                        unavailable();
                        return;
                    }
                    const auto state = values.value(QStringLiteral("ActiveState")).toString();
                    if (state == u"active") status_ = QStringLiteral("running");
                    else if (state == u"activating") status_ = QStringLiteral("starting");
                    else if (state == u"failed") status_ = QStringLiteral("failed");
                    else if (state == u"inactive") status_ = QStringLiteral("idle");
                    else status_ = QStringLiteral("unavailable");
                    emit changed();
                });
        });
}

} // namespace HyprShelld
