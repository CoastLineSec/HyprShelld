#include "power_actions.h"
#include "sleep_transition.h"
#include "lock_login/idle_process.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QRegularExpression>
#include <QUuid>
#include <QtConcurrentRun>

#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld {
namespace {
const QString login = QStringLiteral("org.freedesktop.login1");
const QString loginPath = QStringLiteral("/org/freedesktop/login1");
const QString manager = QStringLiteral("org.freedesktop.login1.Manager");
const QStringList actions{"lock", "suspend", "hibernate", "logout", "reboot", "poweroff"};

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

struct Inspection {
    QVariantMap reasons;
    std::optional<bool> hibernateSupported;
    bool lockBeforeSleep = false;
    QString permission;
    bool multipleSessions = false;
};

enum class LoginScope { Ordinary, Multiple, Unknown };

LoginScope sleepLoginScope(const QDBusConnection &system)
{
    const auto reply = query(system, login, loginPath, manager, "ListSessionsEx");
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != "a(sussussbto)")
        return LoginScope::Unknown;
    const auto rows = reply.arguments().first().value<QDBusArgument>();
    bool ownSession = false;
    bool multiple = false;
    bool ambiguous = false;
    const QStringList nonLogin{"user-incomplete", "greeter", "lock-screen", "background",
        "background-light", "manager", "manager-early", "none"};
    rows.beginArray();
    while (!rows.atEnd()) {
        QString id, name, seat, sessionClass, tty;
        uint uid, leader;
        bool idle;
        quint64 since;
        QDBusObjectPath path;
        rows.beginStructure();
        rows >> id >> uid >> name >> seat >> leader >> sessionClass >> tty >> idle >> since >> path;
        rows.endStructure();
        if (uid == geteuid())
            ownSession = true;
        else if (sessionClass == "user" || sessionClass == "user-early")
            multiple = true;
        else if (!nonLogin.contains(sessionClass))
            // logind 257 and 262 differ on light login classes. A future
            // unrecognized class must not select a broader permission either.
            ambiguous = true;
    }
    rows.endArray();
    if (!ownSession) return LoginScope::Unknown;
    if (multiple) return LoginScope::Multiple;
    return ambiguous ? LoginScope::Unknown : LoginScope::Ordinary;
}

QDBusMessage policyRequest(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"),
        QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
        QStringLiteral("org.freedesktop.PolicyKit1.Authority"), method);
}

QDBusMessage checkAuthorization(const QDBusConnection &system, const QString &permission, const QString &token = {})
{
    qDBusRegisterMetaType<QMap<QString, QString>>();
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name") << QVariantMap{{"name", system.baseService()}};
    subject.endStructure();
    auto message = policyRequest(QStringLiteral("CheckAuthorization"));
    const bool interactive = !token.isEmpty();
    message.setInteractiveAuthorizationAllowed(interactive);
    message << QVariant::fromValue(subject) << permission << QVariant::fromValue(QMap<QString, QString>{})
            << uint(interactive) << token;
    return message;
}

enum class PermissionState { Granted, Challenge, Unavailable };

PermissionState permissionState(const QDBusMessage &reply)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != "(bba{ss})")
        return PermissionState::Unavailable;
    bool allowed, challenge;
    QMap<QString, QString> details;
    const auto result = reply.arguments().first().value<QDBusArgument>();
    result.beginStructure();
    result >> allowed >> challenge >> details;
    result.endStructure();
    if (allowed == challenge) return PermissionState::Unavailable;
    return allowed ? PermissionState::Granted : PermissionState::Challenge;
}

QString selectSleepPermission(Inspection &inspection, const QDBusConnection &system,
    const QString &action, const QString &capabilityMethod)
{
    const auto scope = sleepLoginScope(system);
    if (scope == LoginScope::Unknown)
        return PowerActions::tr("Cannot verify which logins require sleep authentication. Check the active login sessions and try again.");
    const QString ordinary = QStringLiteral("org.freedesktop.login1.") + action;
    if (scope == LoginScope::Ordinary) {
        inspection.permission = ordinary;
        return {};
    }
    inspection.multipleSessions = true;
    const QString multiple = ordinary + QStringLiteral("-multiple-sessions");
    const auto probe = [&](const QString &permission) {
        return permissionState(system.call(checkAuthorization(system, permission), QDBus::Block, 1000));
    };
    const auto multiGrant = probe(multiple);
    if (multiGrant == PermissionState::Challenge) {
        inspection.permission = multiple;
        return {};
    }
    if (multiGrant == PermissionState::Granted) {
        // Older logind needs only the multi-user grant. Ask for the ordinary
        // one only if the running provider still challenges after that grant.
        const QDBusReply<QString> stillNeeded = query(system, login, loginPath, manager, capabilityMethod);
        if (stillNeeded.isValid() && stillNeeded.value() == "yes")
            return {};
        if (stillNeeded.isValid() && stillNeeded.value() == "challenge"
            && probe(ordinary) == PermissionState::Challenge) {
            inspection.permission = ordinary;
            return {};
        }
    }
    return PowerActions::tr("Could not confirm the required multi-user sleep permission. Your session is still open.");
}

QString checkSleepPolicy(const QDBusConnection &session, bool &lockBeforeSleep)
{
    const QString configService = QStringLiteral("org.hyprshelld.Config1");
    const QDBusReply<QDBusVariant> saved = query(session, configService, "/org/hyprshelld/Config1",
        "org.freedesktop.DBus.Properties", "Get", {configService, "IdleLockSettingsJson"});
    QString parseError;
    const auto config = saved.isValid() && saved.value().variant().metaType().id() == QMetaType::QString
        ? idleLockConfigFromJson(saved.value().variant().toString(), parseError) : std::nullopt;
    if (!config)
        return PowerActions::tr("Cannot read the saved sleep lock policy. Check Lock & Login.");
    lockBeforeSleep = config->enabled && config->lockBeforeSleep;
    if (lockBeforeSleep)
        return {};

    // A previous managed worker can keep requesting a lock until the coordinator
    // finishes applying the saved change. Inspect our own unit only.
    const QString systemd = QStringLiteral("org.freedesktop.systemd1");
    const QDBusReply<QDBusObjectPath> unit = query(session, systemd, "/org/freedesktop/systemd1",
        "org.freedesktop.systemd1.Manager", "GetUnit", {"hyprshelld-hypridle.service"});
    if (unit.error().name() == QStringLiteral("org.freedesktop.systemd1.NoSuchUnit"))
        return {};
    if (unit.isValid()) {
        const QDBusReply<QDBusVariant> pid = query(session, systemd, unit.value().path(),
            "org.freedesktop.DBus.Properties", "Get", {"org.freedesktop.systemd1.Service", "MainPID"});
        if (pid.isValid() && pid.value().variant().metaType().id() == QMetaType::UInt) {
            const uint mainPid = pid.value().variant().toUInt();
            if (mainPid == 0)
                return {};
            auto withoutSleepLock = *config;
            withoutSleepLock.enabled = true;
            withoutSleepLock.lockBeforeSleep = false;
            if (idleReceiptMatches(qEnvironmentVariable("XDG_RUNTIME_DIR"), mainPid, withoutSleepLock))
                return {};
        }
    }
    return PowerActions::tr("The saved sleep lock policy is not yet confirmed. Check Lock & Login.");
}

Inspection inspectActions(const QDBusConnection &system, const QDBusConnection &session,
    const QString &shutdown, const QString &runner, const QString &selected)
{
    Inspection result;
    auto &reasons = result.reasons;
    const auto wanted = [&](const QString &action) { return selected.isEmpty() || selected == action; };
    if (wanted("lock")) {
        const QDBusReply<QString> state = query(session, "org.freedesktop.systemd1", "/org/freedesktop/systemd1",
            "org.freedesktop.systemd1.Manager", "GetUnitFileState", {"hyprshelld-lock.service"});
        const bool available = state.isValid() && QStringList{"enabled", "enabled-runtime", "static",
            "disabled", "linked", "linked-runtime", "indirect", "generated"}.contains(state.value());
        reasons["lock"] = available ? QString{} : PowerActions::tr("The HyprShelld lock service is unavailable.");
    }
    QString transitionError;
    if (!executable(shutdown))
        transitionError = PowerActions::tr("Install hyprshutdown to use this action.");
    else if (!hasCompositor())
        transitionError = PowerActions::tr("This action requires a running Hyprland session.");
    else if (!executable(runner) || !session.isConnected())
        transitionError = PowerActions::tr("The systemd user service manager is unavailable.");
    if (wanted("logout"))
        reasons["logout"] = transitionError;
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
    const QString sleepPolicy = wanted("suspend") || wanted("hibernate")
        ? checkSleepPolicy(session, result.lockBeforeSleep) : QString{};
    const auto inspect = [&](const QString &id, const QString &method, bool sleep) {
        if (!wanted(id))
            return;
        const QDBusReply<QString> can = query(system, login, loginPath, manager, method);
        const QString value = can.value();
        const bool inhibited = value == "inhibited" || value == "inhibitor-blocked"
            || value == "challenge-inhibitor-blocked";
        if (id == "hibernate")
            result.hibernateSupported = can.isValid()
                && (value == "yes" || value == "no" || value == "challenge" || inhibited);
        QString reason = sleep ? sleepPolicy : transitionError;
        if (reason.isEmpty()) {
            if (!can.isValid())
                reason = PowerActions::tr("The system power service is unavailable.");
            else if (!inhibitorsKnown)
                reason = PowerActions::tr("Could not check system power inhibitors.");
            else if (inhibited || blocked.contains(sleep ? "sleep" : "shutdown"))
                reason = PowerActions::tr("Another application is blocking this action.");
            else if (value == "challenge" && sleep && result.lockBeforeSleep && !selected.isEmpty())
                reason = selectSleepPermission(result, system, id, method);
            else if (value == "challenge" && !sleep)
                reason = PowerActions::tr("Authorization is required. Use the login screen for this action.");
            else if (value != "yes" && !(sleep && value == "challenge"))
                reason = PowerActions::tr("This action is unavailable under the current system policy.");
        }
        reasons[id] = reason;
    };
    inspect("suspend", "CanSuspend", true);
    inspect("hibernate", "CanHibernate", true);
    inspect("reboot", "CanReboot", false);
    inspect("poweroff", "CanPowerOff", false);
    return result;
}

void authorizeSleep(SleepTransition *transition, const QDBusConnection &system,
    const QDBusConnection &session, const QString &action, const QString &permission)
{
    if (!transition->reserve())
        return;
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cancellation = QObject::connect(transition, &QObject::destroyed, [system, token] {
        auto message = policyRequest(QStringLiteral("CancelCheckAuthorization"));
        message.setAutoStartService(false);
        message << token;
        system.send(message);
    });
    auto *prompt = new QDBusPendingCallWatcher(system.asyncCall(checkAuthorization(system, permission, token), 120000), transition);
    QObject::connect(prompt, &QDBusPendingCallWatcher::finished, transition, [=] {
        const auto reply = prompt->reply();
        prompt->deleteLater();
        if (reply.type() != QDBusMessage::ErrorMessage)
            QObject::disconnect(cancellation);
        if (permissionState(reply) != PermissionState::Granted) {
            transition->finish(PowerActions::tr("Sleep authentication was cancelled or denied. Your session is still open."));
            return;
        }
        // PolicyKit may grant one-time authorization that logind cannot reuse.
        // Also re-read inhibitors and the saved policy after the user returns.
        auto *recheck = new QFutureWatcher<Inspection>(transition);
        QObject::connect(recheck, &QFutureWatcherBase::finished, transition, [=] {
            const auto checked = recheck->result();
            recheck->deleteLater();
            QString error = checked.reasons.value(action).toString();
            if (error.isEmpty() && !checked.lockBeforeSleep)
                error = PowerActions::tr("The sleep lock policy changed during authentication. Try again.");
            if (error.isEmpty() && !checked.permission.isEmpty()) {
                const QString ordinary = QStringLiteral("org.freedesktop.login1.") + action;
                if (checked.multipleSessions && permission == ordinary + QStringLiteral("-multiple-sessions")
                    && checked.permission == ordinary) {
                    authorizeSleep(transition, system, session, action, ordinary);
                    return;
                }
                error = PowerActions::tr("System policy did not retain sleep authorization or the active logins changed. Your session is still open.");
            }
            if (error.isEmpty())
                transition->start(action == "hibernate", true);
            else
                transition->finish(error);
        });
        recheck->setFuture(QtConcurrent::run(inspectActions, system, session, QString{}, QString{}, action));
    });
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
        hibernateSupported_ = false;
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
    auto *watcher = new QFutureWatcher<Inspection>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, token, action] {
        watcher->deleteLater();
        if (token != generation_)
            return;
        inspecting_ = false;
        const auto values = watcher->result();
        reasons_.insert(values.reasons);
        if (values.hibernateSupported.has_value())
            hibernateSupported_ = *values.hibernateSupported;
        emit changed();
        if (action.isEmpty() || token != generation_ || !active_)
            return;
        const QString reason = values.reasons.value(action).toString();
        if (!reason.isEmpty())
            complete(reason);
        else
            dispatch(action, values.lockBeforeSleep, values.permission);
    });
    watcher->setFuture(QtConcurrent::run(inspectActions, system_, session_, hyprshutdown_, systemdRun_, action));
}

void PowerActions::dispatch(const QString &action, bool lockBeforeSleep, const QString &permission)
{
    dispatched_ = true;
    if (action == "lock") {
        lock_.requestLock();
        return;
    }
    if (action == "suspend" || action == "hibernate") {
        auto *transition = new SleepTransition(system_, session_, QCoreApplication::instance());
        connect(transition, &SleepTransition::finished, this, &PowerActions::complete);
        if (!permission.isEmpty())
            authorizeSleep(transition, system_, session_, action, permission);
        else
            transition->start(action == "hibernate", lockBeforeSleep);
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
