#include "idle_controller.h"

#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QJsonDocument>
#include <QJsonObject>
#include <utility>

namespace HyprShelld {
namespace {
const QString systemd = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString managerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");
const QString unitInterface = QStringLiteral("org.freedesktop.systemd1.Unit");
const QString serviceInterface = QStringLiteral("org.freedesktop.systemd1.Service");
const QString unit = QStringLiteral("hyprshelld-hypridle.service");
const QString configService = QStringLiteral("org.hyprshelld.Config1");

QDBusMessage method(const QString &service, const QString &path, const QString &interface,
    const QString &name, const QVariantList &arguments = {})
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, name);
    message.setArguments(arguments);
    message.setAutoStartService(false);
    return message;
}

QDBusMessage properties(const QString &path, const QString &interface)
{
    return method(systemd, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"), {interface});
}
}

IdleLockController::IdleLockController(QDBusConnection connection, QObject *parent,
    const QString &runtimeRoot, const QString &procRoot)
    : QObject(parent), connection_(std::move(connection)),
      runtimeRoot_(runtimeRoot.isEmpty() ? qEnvironmentVariable("XDG_RUNTIME_DIR") : runtimeRoot), procRoot_(procRoot)
{
    timer_.setInterval(2000);
    connect(&timer_, &QTimer::timeout, this, &IdleLockController::refresh);
}

void IdleLockController::start()
{
    if (started_)
        return;
    started_ = true;
    timer_.start();
    refresh();
}

QString IdleLockController::snapshotJson() const
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
        {QStringLiteral("status"), status_}, {QStringLiteral("message"), message_}}).toJson(QJsonDocument::Compact));
}

void IdleLockController::Retry()
{
    if (!started_)
        return;
    retryRequested_ = true;
    refresh();
}

void IdleLockController::request(const QDBusMessage &message, Reply done)
{
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(message, 1500), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done = std::move(done)] {
        const auto reply = watcher->reply();
        watcher->deleteLater();
        done(reply);
    });
}

void IdleLockController::finish(const QString &status, const QString &message)
{
    busy_ = false;
    if (status_ != status || message_ != message) {
        status_ = status;
        message_ = message;
        emit SnapshotChanged(snapshotJson());
    }
    if (retryRequested_)
        QTimer::singleShot(0, this, &IdleLockController::refresh);
}

void IdleLockController::refresh()
{
    if (!started_ || busy_)
        return;
    busy_ = true;
    retryThisCycle_ = std::exchange(retryRequested_, false);
    request(method(configService, QStringLiteral("/org/hyprshelld/Config1"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
        {configService, QStringLiteral("IdleLockSettingsJson")}), [this](const QDBusMessage &reply) {
        const QDBusReply<QDBusVariant> value(reply);
        QString error;
        const auto config = value.isValid() && value.value().variant().metaType().id() == QMetaType::QString
            ? idleLockConfigFromJson(value.value().variant().toString(), error) : std::nullopt;
        if (!config) {
            finish(QStringLiteral("unavailable"), tr("Automatic-locking settings are unavailable. An already running idle service is left unchanged."));
            return;
        }
        config_ = *config;
        desiredJson_ = idleLockConfigToJson(config_);
        request(properties(QStringLiteral("/org/freedesktop/systemd1/unit/hyprshelld_2etarget"), unitInterface),
            [this](const QDBusMessage &targetReply) {
            const QDBusReply<QVariantMap> values(targetReply);
            if (!values.isValid() || values.value().value(QStringLiteral("Id")) != QStringLiteral("hyprshelld.target")
                || values.value().value(QStringLiteral("LoadState")) != QStringLiteral("loaded")) {
                finish(QStringLiteral("unavailable"), tr("The shell's running state could not be checked. Automatic locking was not changed."));
                return;
            }
            targetActive_ = values.value().value(QStringLiteral("ActiveState")) == QStringLiteral("active");
            inspectUnit();
        });
    });
}

void IdleLockController::inspectUnit()
{
    request(method(systemd, managerPath, managerInterface, QStringLiteral("LoadUnit"), {unit}),
        [this](const QDBusMessage &reply) {
        const QDBusReply<QDBusObjectPath> path(reply);
        if (!path.isValid() || !path.value().path().startsWith(u"/org/freedesktop/systemd1/unit/")) {
            finish(QStringLiteral("unavailable"), tr("The HyprShelld Hypridle unit is unavailable. Check the installed dependencies."));
            return;
        }
        unitPath_ = path.value().path();
        request(properties(unitPath_, unitInterface), [this](const QDBusMessage &unitReply) {
            const QDBusReply<QVariantMap> values(unitReply);
            if (!values.isValid() || values.value().value(QStringLiteral("Id")) != unit
                || values.value().value(QStringLiteral("LoadState")) != QStringLiteral("loaded")) {
                finish(QStringLiteral("unavailable"), tr("The HyprShelld Hypridle unit is not loaded. No other idle service was changed."));
                return;
            }
            unitState_ = values.value().value(QStringLiteral("ActiveState")).toString();
            request(properties(unitPath_, serviceInterface), [this](const QDBusMessage &serviceReply) {
                const QDBusReply<QVariantMap> values(serviceReply);
                const auto pid = values.value().value(QStringLiteral("MainPID"));
                if (!values.isValid() || pid.metaType().id() != QMetaType::UInt) {
                    finish(QStringLiteral("unavailable"), tr("The automatic-locking process could not be inspected."));
                    return;
                }
                mainPid_ = pid.toUInt();
                if (!targetActive_ || !config_.enabled) {
                    if (unitState_ == u"active" || unitState_ == u"activating") {
                        control(QStringLiteral("StopUnit"));
                    } else {
                        attemptedJson_.clear();
                        finish(targetActive_ ? QStringLiteral("off") : QStringLiteral("shell-stopped"),
                            targetActive_ ? tr("Automatic locking is off. Manual locking remains available; an existing lock is not unlocked.")
                                : config_.enabled ? tr("The shell is stopped. Saved automatic locking will start with the shell.")
                                                  : tr("The shell is stopped and automatic locking is off. Manual locking remains available."));
                    }
                    return;
                }
                if (unitState_ == u"activating" || unitState_ == u"deactivating" || unitState_ == u"reloading") {
                    finish(QStringLiteral("starting"), tr("The automatic-locking service is changing state. Locking is not confirmed."));
                    return;
                }
                inspectOwner();
            });
        });
    });
}

void IdleLockController::inspectOwner()
{
    request(method(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionUnixProcessID"),
        {QStringLiteral("org.freedesktop.ScreenSaver")}), [this](const QDBusMessage &reply) {
        const QDBusReply<uint> owner(reply);
        if (!owner.isValid() && reply.errorName() != QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
            finish(QStringLiteral("unavailable"), tr("Idle/screensaver ownership could not be checked. Nothing was replaced."));
            return;
        }
        foreignOwner_ = owner.isValid() && (mainPid_ <= 0 || owner.value() != mainPid_);
        const auto observation = observeIdleProcesses(procRoot_, mainPid_);
        if (observation == IdleOwnerObservation::Unknown) {
            finish(QStringLiteral("unavailable"), tr("Other idle processes could not be checked. Nothing was replaced."));
            return;
        }
        foreignOwner_ = foreignOwner_ || observation == IdleOwnerObservation::Conflict;
        reconcile();
    });
}

void IdleLockController::reconcile()
{
    if (foreignOwner_) {
        // Only our fixed companion may be stopped. Never kill, reconfigure or
        // adopt the competing process, even when preferences say enabled.
        if (unitState_ == u"active") {
            control(QStringLiteral("StopUnit"));
        } else {
            finish(QStringLiteral("external-owner"), tr("Another idle/screensaver service is running. Disable it yourself before retrying; HyprShelld does not replace it."));
        }
        return;
    }
    if (unitState_ == u"active" && mainPid_ > 0 && idleReceiptMatches(runtimeRoot_, mainPid_, config_)) {
        attemptedJson_ = desiredJson_;
        finish(QStringLiteral("running"), config_.lockBeforeSleep
            ? tr("Hypridle is running with the saved timeout and lock-before-sleep request. Lock acquisition and the finite sleep inhibitor are not independently confirmed.")
            : tr("Hypridle is running with the saved timeout. Lock-before-sleep is off; this status does not confirm that the session is locked."));
        return;
    }
    if (!QStringList{QStringLiteral("active"), QStringLiteral("inactive"), QStringLiteral("failed")}.contains(unitState_)) {
        finish(QStringLiteral("unavailable"), tr("Automatic-locking runtime status is unavailable."));
        return;
    }
    if (attemptedJson_ == desiredJson_ && !retryThisCycle_) {
        finish(QStringLiteral("failed"), tr("Automatic locking did not reach the saved configuration. Check the Hypridle service, then Retry. Do not assume the session is locked."));
        return;
    }
    attemptedJson_ = desiredJson_;
    if (unitState_ == u"failed") {
        request(method(systemd, managerPath, managerInterface, QStringLiteral("ResetFailedUnit"), {unit}),
            [this](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage) {
                finish(QStringLiteral("failed"), tr("The failed automatic-locking service could not be reset. No lock or power action was requested."));
                return;
            }
            control(QStringLiteral("StartUnit"));
        });
    } else {
        control(unitState_ == u"active" ? QStringLiteral("RestartUnit") : QStringLiteral("StartUnit"));
    }
}

void IdleLockController::control(const QString &operation)
{
    request(method(systemd, managerPath, managerInterface, operation, {unit, QStringLiteral("fail")}),
        [this, operation](const QDBusMessage &reply) {
        const QDBusReply<QDBusObjectPath> job(reply);
        if (!job.isValid() || !job.value().path().startsWith(u"/org/freedesktop/systemd1/job/")) {
            finish(QStringLiteral("failed"), tr("The automatic-locking service request could not be confirmed. Saved preferences are unchanged; check the service before retrying."));
            return;
        }
        finish(QStringLiteral("starting"), operation == u"StopUnit"
            ? tr("Stopping HyprShelld's idle service. An existing lock screen is left running.")
            : tr("Starting automatic locking. This is not confirmation of a lock or sleep inhibitor."));
    });
}

} // namespace HyprShelld
