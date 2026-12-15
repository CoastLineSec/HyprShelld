#include "keep_awake.h"

#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QWaylandClientExtension>
#include <ctime>
#include <utility>
#include <wayland-client.h>

namespace HyprShelld {
namespace {

const QString loginService = QStringLiteral("org.freedesktop.login1");

qint64 bootTime()
{
    // Unlike the wall clock this ignores manual changes. Unlike the usual
    // monotonic timer it counts time asleep when the machine resumes.
    timespec now{};
    if (clock_gettime(CLOCK_BOOTTIME, &now) != 0)
        return -1;
    return now.tv_sec * 1000LL + now.tv_nsec / 1000000;
}

// Observe the global on Qt's own connection. Quickshell's IdleInhibitor owns
// the binding and the surface, so no second protocol object is necessary.
class IdleProtocol final : public QWaylandClientExtension {
public:
    IdleProtocol() : QWaylandClientExtension(1) {}
    const wl_interface *extensionInterface() const override
    {
        static const wl_interface manager{"zwp_idle_inhibit_manager_v1", 1, 0, nullptr, 0, nullptr};
        return &manager;
    }
    void bind(wl_registry *, int, int) override {}
};

} // namespace

KeepAwake::KeepAwake(QObject *parent)
    : KeepAwake(QDBusConnection::systemBus(), bootTime, false, parent)
{
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app || !app->nativeInterface<QNativeInterface::QWaylandApplication>())
        return;
    auto *protocol = new IdleProtocol;
    protocol->setParent(this);
    connect(protocol, &QWaylandClientExtension::activeChanged, this, [this, protocol] {
        displayAvailable_ = protocol->isActive();
        if (!displayAvailable_ && (displayRequested() || pending_))
            release(tr("Display inhibition is no longer available."));
        else
            emit changed();
    });
    displayAvailable_ = protocol->isActive();
}

KeepAwake::KeepAwake(QDBusConnection system, Clock bootMilliseconds, bool displayAvailable,
                     QObject *parent)
    : QObject(parent), system_(std::move(system)), bootMilliseconds_(std::move(bootMilliseconds)),
      displayAvailable_(displayAvailable)
{
    countdown_.setTimerType(Qt::PreciseTimer);
    countdown_.setSingleShot(true);
    connect(&countdown_, &QTimer::timeout, this, &KeepAwake::tick);
    auto *watcher = new QDBusServiceWatcher(loginService, system_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &previous, const QString &) {
        if (!previous.isEmpty() && (pending_ || idleLock_.isValid()))
            release(tr("The system idle service stopped. Start Keep Awake again."));
    });
}

void KeepAwake::setPermitted(bool permitted)
{
    if (permitted_ == permitted)
        return;
    permitted_ = permitted;
    if (!permitted)
        stop();
    emit permittedChanged();
}

void KeepAwake::start(const QString &duration, const QString &scope)
{
    if (!permitted_ || pending_)
        return;
    if ((duration != u"15" && duration != u"30" && duration != u"60"
         && duration != u"120" && duration != u"indefinite")
        || (scope != u"display" && scope != u"suspend" && scope != u"both")) {
        error_ = tr("Choose a valid duration and activity for Keep Awake.");
        emit changed();
        return;
    }
    if (scope != u"suspend" && !displayAvailable_) {
        error_ = tr("Display inhibition is unavailable. Choose automatic suspend only.");
        emit changed();
        return;
    }
    if (scope == u"display" || idleLock_.isValid()) {
        activate(duration, scope);
        return;
    }

    // Only block the automatic idle action. A sleep or shutdown inhibitor
    // would interfere with an explicit request from the power menu.
    auto message = QDBusMessage::createMethodCall(loginService, QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    message << QStringLiteral("idle") << QStringLiteral("HyprShelld")
            << tr("Keep Awake is active") << QStringLiteral("block");
    const auto request = ++generation_;
    pending_ = true;
    error_.clear();
    auto *watcher = new QDBusPendingCallWatcher(system_.asyncCall(message, 4000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, request, duration, scope](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (generation_ != request)
            return;
        pending_ = false;
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *call;
        if (reply.isError() || !reply.value().isValid()) {
            error_ = tr("Could not prevent automatic suspend. Check the system idle service or choose display only.");
            emit changed();
            return;
        }
        idleLock_ = reply.value();
        activate(duration, scope);
    });
    emit changed();
}

void KeepAwake::activate(const QString &duration, const QString &scope)
{
    if (scope == u"display")
        idleLock_ = {};
    scope_ = scope;
    duration_ = duration;
    error_.clear();
    countdown_.stop();
    if (duration == u"indefinite") {
        deadline_ = 0;
        setRemaining(-1);
    } else {
        const auto now = bootMilliseconds_();
        if (now < 0) {
            release(tr("The Keep Awake timer is unavailable."));
            return;
        }
        deadline_ = now + duration.toInt() * 60000LL;
        tick();
    }
    emit changed();
}

void KeepAwake::setRemaining(int seconds)
{
    if (remainingSeconds_ != seconds) {
        remainingSeconds_ = seconds;
        emit remainingSecondsChanged();
    }
}

void KeepAwake::tick()
{
    const auto now = bootMilliseconds_();
    if (now < 0 || now >= deadline_) {
        release();
        return;
    }
    const auto left = deadline_ - now;
    setRemaining(static_cast<int>((left + 999) / 1000));
    countdown_.start(static_cast<int>((left - 1) % 1000 + 1));
}

void KeepAwake::release(const QString &error)
{
    ++generation_; // A late reply must never revive a cancelled session.
    countdown_.stop();
    pending_ = false;
    idleLock_ = {};
    deadline_ = 0;
    scope_.clear();
    duration_.clear();
    error_ = error;
    setRemaining(0);
    emit changed();
}

void KeepAwake::stop()
{
    release();
}

} // namespace HyprShelld
