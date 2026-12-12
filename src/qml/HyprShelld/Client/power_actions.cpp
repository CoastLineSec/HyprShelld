#include "power_actions.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include <sys/stat.h>
#include <utility>

namespace HyprShelld {
namespace {
const QString login = QStringLiteral("org.freedesktop.login1");
const QString loginPath = QStringLiteral("/org/freedesktop/login1");
const QString manager = QStringLiteral("org.freedesktop.login1.Manager");
const QStringList actions{"lock", "suspend", "logout", "reboot", "poweroff"};

bool executable(const QString &path)
{
    const QFileInfo file(path);
    return file.isFile() && file.isExecutable();
}

bool isSocket(const QString &path)
{
    struct stat statbuf{};
    return ::stat(QFile::encodeName(path).constData(), &statbuf) == 0 && S_ISSOCK(statbuf.st_mode);
}

bool hasCompositor()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    const QString display = qEnvironmentVariable("WAYLAND_DISPLAY");
    static const QRegularExpression validInstance(QStringLiteral("^[a-zA-Z0-9_-]{1,128}$"));
    return runtime.startsWith(u'/') && validInstance.match(instance).hasMatch() && !display.isEmpty()
        && isSocket(runtime + "/hypr/" + instance + "/.socket.sock")
        && isSocket(display.startsWith(u'/') ? display : runtime + '/' + display);
}

QDBusMessage query(const QDBusConnection &bus, const QString &name, const QString &path,
    const QString &interface, const QString &method, const QVariantList &args = {})
{
    auto message = QDBusMessage::createMethodCall(name, path, interface, method);
    message.setArguments(args);
    message.setAutoStartService(false);
    return bus.call(message, QDBus::Block, 1000);
}

QVariantMap inspectActions(const QDBusConnection &system, const QDBusConnection &session,
    const QString &shutdown, const QString &runner, const QString &selected)
{
    QVariantMap result;
    const auto wanted = [&](const QString &action) { return selected.isEmpty() || selected == action; };
    if (wanted("lock")) {
        const QDBusReply<QString> state = query(session, "org.freedesktop.systemd1", "/org/freedesktop/systemd1",
            "org.freedesktop.systemd1.Manager", "GetUnitFileState", {"hyprshelld-lock.service"});
        const bool available = state.isValid() && QStringList{"enabled", "enabled-runtime", "static",
            "disabled", "linked", "linked-runtime", "indirect", "generated"}.contains(state.value());
        result["lock"] = available ? QString{} : PowerActions::tr("The HyprShelld lock service is unavailable.");
    }
    QString transitionError;
    if (!executable(shutdown))
        transitionError = PowerActions::tr("Install hyprshutdown to use this action.");
    else if (!hasCompositor())
        transitionError = PowerActions::tr("This action requires a running Hyprland session.");
    else if (!executable(runner) || !session.isConnected())
        transitionError = PowerActions::tr("The systemd user service manager is unavailable.");
    if (wanted("logout"))
        result["logout"] = transitionError;
    if (selected == "lock" || selected == "logout")
        return result;

    // The final operations honor weak inhibitors too, even when they are held
    // by the calling user. Mirror that policy before asking any windows to close.
    QStringList blocked;
    bool inhibitorsKnown = true;
    for (const QString &property : {QStringLiteral("BlockInhibited"), QStringLiteral("BlockWeakInhibited")}) {
        const QDBusReply<QDBusVariant> reply = query(system, login, loginPath,
            "org.freedesktop.DBus.Properties", "Get", {manager, property});
        if (!reply.isValid() || reply.value().variant().metaType() != QMetaType::fromType<QString>()) {
            inhibitorsKnown = false;
            break;
        }
        blocked.append(reply.value().variant().toString().split(':', Qt::SkipEmptyParts));
    }
    const auto inspect = [&](const QString &id, const QString &method, bool sleep) {
        if (!wanted(id))
            return;
        QString reason = sleep ? QString() : transitionError;
        if (reason.isEmpty()) {
            if (!inhibitorsKnown) {
                reason = PowerActions::tr("Could not check system power inhibitors.");
            } else if (blocked.contains(sleep ? "sleep" : "shutdown")) {
                reason = PowerActions::tr("Another application is blocking this action.");
            } else {
                const QDBusReply<QString> can = query(system, login, loginPath, manager, method);
                const QString value = can.value();
                if (!can.isValid())
                    reason = PowerActions::tr("The system power service is unavailable.");
                else if (value.contains("inhibit"))
                    reason = PowerActions::tr("Another application is blocking this action.");
                else if (value == "challenge" && !sleep)
                    reason = PowerActions::tr("Authorization is required. Use the login screen for this action.");
                else if (value != "yes" && !(sleep && value == "challenge"))
                    reason = PowerActions::tr("This action is unavailable under the current system policy.");
            }
        }
        result[id] = reason;
    };
    inspect("suspend", "CanSuspend", true);
    inspect("reboot", "CanReboot", false);
    inspect("poweroff", "CanPowerOff", false);
    return result;
}
}

PowerActions::PowerActions(QObject *parent)
    : PowerActions(QDBusConnection::systemBus(), QDBusConnection::sessionBus(),
          QStringLiteral("/usr/bin/hyprshutdown"), QStringLiteral("/usr/bin/systemd-run"), parent)
{
}

PowerActions::PowerActions(QDBusConnection system, QDBusConnection session, QString hyprshutdown,
    QString systemdRun, QObject *parent)
    : QObject(parent), system_(std::move(system)), session_(std::move(session)), lock_(session_),
      hyprshutdown_(std::move(hyprshutdown)), systemdRun_(std::move(systemdRun))
{
    poll_.setInterval(5000);
    connect(&poll_, &QTimer::timeout, this, &PowerActions::refresh);
    connect(&lock_, &LockRequest::requestFinished, this, [this](bool accepted) {
        complete(accepted ? QString{} : lock_.errorText());
    });
}

void PowerActions::setActive(bool value)
{
    if (value == active_)
        return;
    active_ = value;
    if (active_) {
        poll_.start();
        refresh();
    } else {
        poll_.stop();
        ++generation_;
        if (!dispatched_)
            pendingAction_.clear();
        inspecting_ = false;
        reasons_.clear();
        error_.clear();
    }
    emit changed();
}

void PowerActions::refresh()
{
    if (active_ && !busy() && !inspecting_)
        inspect({});
}

void PowerActions::request(const QString &action)
{
    if (!active_ || busy() || !actions.contains(action))
        return;
    pendingAction_ = action;
    error_.clear();
    emit changed();
    inspect(action);
}

void PowerActions::inspect(const QString &action)
{
    inspecting_ = true;
    const auto token = ++generation_;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, token, action] {
        watcher->deleteLater();
        if (token != generation_)
            return;
        inspecting_ = false;
        const auto values = watcher->result();
        reasons_.insert(values);
        emit changed();
        if (action.isEmpty() || token != generation_ || !active_)
            return;
        const QString reason = values.value(action).toString();
        if (!reason.isEmpty())
            complete(reason);
        else
            dispatch(action);
    });
    watcher->setFuture(QtConcurrent::run(inspectActions, system_, session_, hyprshutdown_, systemdRun_, action));
}

void PowerActions::dispatch(const QString &action)
{
    dispatched_ = true;
    if (action == "lock") {
        lock_.requestLock();
        return;
    }
    if (action == "suspend") {
        auto call = QDBusMessage::createMethodCall(login, loginPath, manager, "SuspendWithFlags");
        // Honor blocking inhibitors, including those held by the calling user.
        call.setArguments({QVariant::fromValue(qulonglong{1})});
        call.setInteractiveAuthorizationAllowed(true);
        auto *watcher = new QDBusPendingCallWatcher(system_.asyncCall(call, 120000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            const QDBusPendingReply<> reply = *watcher;
            watcher->deleteLater();
            complete(reply.isError() ? tr("The sleep request was declined or could not be confirmed.") : QString{});
        });
        return;
    }

    // This unit must outlive bard and keep the post-command alive when hyprshutdown exits.
    // The fixed unit name also serializes transitions from multiple outputs.
    QStringList args{"--user", "--quiet", "--collect", "--service-type=exec", "--property=ExitType=cgroup",
        "--unit=hyprshelld-power-transition.service", "--slice=app.slice", "--expand-environment=no",
        "--setenv=WAYLAND_DISPLAY", "--setenv=HYPRLAND_INSTANCE_SIGNATURE", "--setenv=XDG_RUNTIME_DIR",
        "--", hyprshutdown_, "--no-fork", "--top-label"};
    if (action == "logout") {
        args << tr("Logging out…");
    } else if (action == "reboot") {
        args << tr("Restarting…") << "--post-cmd" << "/usr/bin/systemctl --no-ask-password --check-inhibitors=yes reboot";
    } else {
        args << tr("Shutting down…") << "--post-cmd" << "/usr/bin/systemctl --no-ask-password --check-inhibitors=yes poweroff";
    }
    // Destroying the widget after dispatch must not kill an accepted launcher.
    auto *process = new QProcess(QCoreApplication::instance());
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            complete(tr("Could not launch the systemd user service manager."));
    });
    connect(process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        complete(code == 0 && status == QProcess::NormalExit ? QString{} :
            tr("Could not start hyprshutdown. Check whether a power transition is already running."));
    });
    process->start(systemdRun_, args);
}

void PowerActions::complete(const QString &error)
{
    const QString action = std::exchange(pendingAction_, {});
    dispatched_ = false;
    error_ = active_ ? error : QString{};
    emit changed();
    emit finished(action, error.isEmpty());
}

} // namespace HyprShelld
