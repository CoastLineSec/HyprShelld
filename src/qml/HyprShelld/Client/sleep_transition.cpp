#include "sleep_transition.h"
#include "lock_login/lock_request.h"
#include "session_lock_state.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QPointer>
#include <utility>

namespace HyprShelld {
namespace {
// A bar on another output may receive a second click while the locker is starting.
QPointer<SleepTransition> pendingSleep;
}

SleepTransition::SleepTransition(QDBusConnection system, QDBusConnection session, QObject *parent)
    : QObject(parent), system_(std::move(system)), session_(std::move(session))
{
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        finish(tr("Sleep cancelled because Hyprland did not confirm the session was locked."));
    });
}

bool SleepTransition::reserve()
{
    if (done_)
        return false;
    if (pendingSleep && pendingSleep != this) {
        finish(tr("A sleep request is already in progress."));
        return false;
    }
    pendingSleep = this;
    return true;
}

void SleepTransition::start(bool hibernate, bool lockBeforeSleep)
{
    if (!reserve() || observer_ || submitting_)
        return;
    hibernate_ = hibernate;
    if (!lockBeforeSleep) {
        submit();
        return;
    }

    observer_ = new SessionLockState(this);
    connect(observer_, &SessionLockState::stateChanged, this, &SleepTransition::observeLock);
    deadline_.start(3000);
    observeLock();
}

void SleepTransition::observeLock()
{
    if (submitting_ || done_)
        return;
    switch (observer_->state()) {
    case SessionLockState::State::Unknown:
        if (lockRequested_)
            finish(tr("Sleep cancelled because the connection to the session lock was lost."));
        return;
    case SessionLockState::State::Locked:
        submit();
        return;
    case SessionLockState::State::Unlocked:
        if (lockRequested_)
            return;
        lockRequested_ = true;
        // Wallpaper preparation and the first frame on every output can take several seconds.
        deadline_.start(25000);
        auto *locker = new LockRequest(session_, this);
        connect(locker, &LockRequest::requestFinished, this, [this, locker](bool accepted) {
            if (!accepted && !submitting_)
                finish(locker->errorText());
        });
        locker->requestLock();
    }
}

void SleepTransition::submit()
{
    submitting_ = true;
    deadline_.stop();
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
        hibernate_ ? QStringLiteral("HibernateWithFlags") : QStringLiteral("SuspendWithFlags"));
    // Respect weak as well as regular inhibitors. A locked session cannot answer a polkit dialog.
    call.setArguments({QVariant::fromValue(qulonglong{1})});
    call.setInteractiveAuthorizationAllowed(observer_ == nullptr);
    auto *watcher = new QDBusPendingCallWatcher(system_.asyncCall(call, 120000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<> reply = *watcher;
        finish(reply.isError() ? tr("The sleep request was declined or could not be confirmed.") : QString{});
    });
}

void SleepTransition::finish(const QString &error)
{
    if (done_)
        return;
    done_ = true;
    deadline_.stop();
    if (pendingSleep == this)
        pendingSleep.clear();
    deleteLater();
    emit finished(error);
}

} // namespace HyprShelld
