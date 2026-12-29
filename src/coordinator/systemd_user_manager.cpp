#include "systemd_user_manager.h"

#include "coordinator_policy.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QVariantMap>

#include <utility>

namespace HyprShelld {
namespace {

const QString shellTarget = QStringLiteral("hyprshelld.target");
const QString systemdService = QStringLiteral("org.freedesktop.systemd1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString managerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");
const QString unitInterface = QStringLiteral("org.freedesktop.systemd1.Unit");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
constexpr int systemdCallTimeout = 5000;

QString dbusFailure(const QString &operation, const QDBusMessage &reply)
{
    return QStringLiteral("%1 failed: %2: %3")
        .arg(operation, reply.errorName(), reply.errorMessage());
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitRecord &record)
{
    argument.beginStructure();
    argument << record.name
             << record.description
             << record.loadState
             << record.activeState
             << record.subState
             << record.following
             << record.unitPath
             << record.jobId
             << record.jobType
             << record.jobPath;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitRecord &record)
{
    argument.beginStructure();
    argument >> record.name
             >> record.description
             >> record.loadState
             >> record.activeState
             >> record.subState
             >> record.following
             >> record.unitPath
             >> record.jobId
             >> record.jobType
             >> record.jobPath;
    argument.endStructure();
    return argument;
}

SystemdUserManager::SystemdUserManager(
    QDBusConnection connection,
    QObject *parent
)
    : QObject(parent)
    , connection_(std::move(connection))
{
    qDBusRegisterMetaType<SystemdUnitRecord>();
    qDBusRegisterMetaType<SystemdUnitRecords>();
}

bool SystemdUserManager::start(QString &error)
{
    if (started_) {
        error = QStringLiteral("systemd monitoring has already started");
        return false;
    }

    if (!connection_.isConnected()) {
        error = connection_.lastError().message();
        return false;
    }

    const bool connected = connection_.connect(
        systemdService,
        managerPath,
        managerInterface,
        QStringLiteral("UnitNew"),
        this,
        SLOT(managerUnitNew(QString,QDBusObjectPath))
    ) && connection_.connect(
        systemdService,
        managerPath,
        managerInterface,
        QStringLiteral("UnitRemoved"),
        this,
        SLOT(managerUnitRemoved(QString,QDBusObjectPath))
    ) && connection_.connect(
        systemdService,
        managerPath,
        managerInterface,
        QStringLiteral("JobRemoved"),
        this,
        SLOT(managerJobRemoved(quint32,QDBusObjectPath,QString,QString))
    );

    if (!connected) {
        error = QStringLiteral("Cannot monitor the systemd user manager");
        return false;
    }

    refreshTimer_.setSingleShot(true);
    connect(&refreshTimer_, &QTimer::timeout, this, &SystemdUserManager::refreshMonitoring);
    auto *manager = new QDBusServiceWatcher(
        systemdService, connection_, QDBusServiceWatcher::WatchForRegistration, this
    );
    connect(manager, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        // A replacement manager does not inherit our signal subscription.
        needsSubscription_ = true;
        scheduleRefresh();
    });
    started_ = true;
    refreshMonitoring();
    return true;
}

void SystemdUserManager::controlUnit(
    const QString &unitName, const QString &method, bool resetFailed, JobCallback callback,
    std::function<bool()> stillRequested
)
{
    if (!resetFailed) {
        queueUnitJob(unitName, method, std::move(callback));
        return;
    }

    auto reset = QDBusMessage::createMethodCall(
        systemdService, managerPath, managerInterface, QStringLiteral("ResetFailedUnit"));
    reset << unitName;
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(reset, systemdCallTimeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, unitName, method, callback = std::move(callback),
         stillRequested = std::move(stillRequested)](QDBusPendingCallWatcher *completed) mutable {
            const auto reply = completed->reply();
            completed->deleteLater();
            if (reply.type() == QDBusMessage::ErrorMessage) {
                callback(false, dbusFailure(QStringLiteral("ResetFailedUnit"), reply));
            } else if (reply.type() != QDBusMessage::ReplyMessage || !reply.arguments().isEmpty()) {
                callback(false, QStringLiteral("ResetFailedUnit returned an invalid reply"));
            } else {
                if (stillRequested && !stillRequested()) {
                    callback(false, QStringLiteral("A newer component request superseded this job"));
                    return;
                }
                queueUnitJob(unitName, method, std::move(callback));
            }
        });
}

void SystemdUserManager::queueUnitJob(const QString &unitName, const QString &method, JobCallback callback)
{
    auto request = QDBusMessage::createMethodCall(systemdService, managerPath, managerInterface, method);
    // An individual control request must never replace a pending shell shutdown.
    request << unitName << QStringLiteral("fail");
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(request, systemdCallTimeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [method, callback = std::move(callback)](QDBusPendingCallWatcher *completed) {
            const auto reply = completed->reply();
            completed->deleteLater();
            if (reply.type() == QDBusMessage::ErrorMessage) {
                callback(false, dbusFailure(method, reply));
                return;
            }
            const auto path = reply.arguments().value(0).value<QDBusObjectPath>().path();
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
                || path.isEmpty() || path == QStringLiteral("/")) {
                callback(false, QStringLiteral("%1 returned an invalid job path").arg(method));
                return;
            }
            callback(true, {});
        });
}

void SystemdUserManager::managerUnitNew(
    const QString &unitName,
    const QDBusObjectPath &unitPath
)
{
    if (CoordinatorPolicy::isKnown(unitName)
        && unitPaths_.contains(unitName)
        && unitPaths_.value(unitName) != unitPath.path()) {
        scheduleRefresh();
    }
}

void SystemdUserManager::managerUnitRemoved(
    const QString &unitName,
    const QDBusObjectPath &unitPath
)
{
    if (CoordinatorPolicy::isKnown(unitName)
        && unitPaths_.contains(unitName)
        && unitPaths_.value(unitName) != unitPath.path()) {
        scheduleRefresh();
    }
}

void SystemdUserManager::managerJobRemoved(
    quint32 jobId,
    const QDBusObjectPath &jobPath,
    const QString &unitName,
    const QString &result
)
{
    Q_UNUSED(jobId)
    Q_UNUSED(jobPath)
    Q_UNUSED(result)
    if (CoordinatorPolicy::isKnown(unitName)) {
        scheduleRefresh();
    }
}

void SystemdUserManager::unitPropertiesChanged(
    const QString &interfaceName,
    const QVariantMap &changed,
    const QStringList &invalidated
)
{
    if (interfaceName == unitInterface
        && (changed.contains(QStringLiteral("ActiveState"))
            || invalidated.contains(QStringLiteral("ActiveState")))) {
        scheduleRefresh();
    }
}

void SystemdUserManager::refreshMonitoring()
{
    if (stopped_ || subscribeWatcher_ || snapshotWatcher_) {
        return;
    }
    if (needsSubscription_) {
        subscribe();
    } else {
        requestSnapshot();
    }
}

void SystemdUserManager::retryMonitoring(const QString &error)
{
    // Only monitoring is replayable. Never repeat a user-requested job.
    if (++monitoringFailures_ >= 3) {
        fail(error);
        return;
    }
    refreshTimer_.start(monitoringFailures_ == 1 ? 250 : 1000);
}

void SystemdUserManager::subscribe()
{
    needsSubscription_ = false;
    auto message = QDBusMessage::createMethodCall(
        systemdService,
        managerPath,
        managerInterface,
        QStringLiteral("Subscribe")
    );
    subscribeWatcher_ = new QDBusPendingCallWatcher(
        connection_.asyncCall(message, systemdCallTimeout),
        this
    );

    connect(
        subscribeWatcher_,
        &QDBusPendingCallWatcher::finished,
        this,
        [this](QDBusPendingCallWatcher *watcher) {
            QDBusPendingReply<> reply = *watcher;
            subscribeWatcher_ = nullptr;
            watcher->deleteLater();

            if (needsSubscription_) {
                // The reply belonged to the previous owner.
                refreshMonitoring();
                return;
            }
            // A timed-out Subscribe may have succeeded before its reply was lost.
            if (reply.isError()
                && reply.error().name() != QStringLiteral("org.freedesktop.systemd1.AlreadySubscribed")) {
                needsSubscription_ = true;
                retryMonitoring(
                    QStringLiteral("Cannot subscribe to the systemd user manager: %1: %2")
                        .arg(reply.error().name(), reply.error().message())
                );
                return;
            }

            monitoringFailures_ = 0;
            requestSnapshot();
        }
    );
}

void SystemdUserManager::requestSnapshot()
{
    auto message = QDBusMessage::createMethodCall(
        systemdService,
        managerPath,
        managerInterface,
        QStringLiteral("ListUnitsByNames")
    );
    // The target orders itself after coordinator readiness on a fresh
    // start. It is already active only when recovering the running shell.
    message << (CoordinatorPolicy::allowedUnits() + QStringList{shellTarget});

    const auto serial = changeSerial_;
    snapshotWatcher_ = new QDBusPendingCallWatcher(
        connection_.asyncCall(message, systemdCallTimeout),
        this
    );
    connect(
        snapshotWatcher_,
        &QDBusPendingCallWatcher::finished,
        this,
        [this, serial](QDBusPendingCallWatcher *watcher) {
            snapshotFinished(watcher, serial);
        }
    );
}

void SystemdUserManager::scheduleRefresh()
{
    if (stopped_) {
        return;
    }

    ++changeSerial_;
    if (snapshotWatcher_ || subscribeWatcher_ || refreshTimer_.isActive()) {
        return;
    }

    refreshTimer_.start(0);
}

void SystemdUserManager::snapshotFinished(
    QDBusPendingCallWatcher *watcher,
    quint64 serial
)
{
    QDBusPendingReply<SystemdUnitRecords> reply = *watcher;
    snapshotWatcher_ = nullptr;
    watcher->deleteLater();

    if (stopped_) {
        return;
    }

    if (needsSubscription_) {
        refreshMonitoring();
        return;
    }

    if (reply.isError()) {
        retryMonitoring(
            QStringLiteral("Cannot read systemd unit state: %1: %2")
                .arg(reply.error().name(), reply.error().message())
        );
        return;
    }

    if (serial != changeSerial_) {
        requestSnapshot();
        return;
    }

    QHash<QString, QString> states;
    QHash<QString, QString> paths;
    for (const auto &record : reply.value()) {
        if ((!CoordinatorPolicy::isKnown(record.name) && record.name != shellTarget)
            || states.contains(record.name)) {
            retryMonitoring(QStringLiteral("systemd returned an invalid unit snapshot"));
            return;
        }
        if (record.unitPath.path().isEmpty()) {
            retryMonitoring(QStringLiteral("systemd returned an empty unit object path"));
            return;
        }
        states.insert(record.name, record.activeState);
        if (record.name != shellTarget) paths.insert(record.name, record.unitPath.path());
    }

    if (!states.contains(shellTarget) || paths.size() != CoordinatorPolicy::allowedUnits().size()) {
        retryMonitoring(QStringLiteral("systemd returned an incomplete unit snapshot"));
        return;
    }

    QString error;
    const bool pathsChanged = paths != unitPaths_;
    if (pathsChanged && !updateUnitConnections(paths, error)) {
        fail(error);
        return;
    }

    monitoringFailures_ = 0;
    if (pathsChanged) {
        requestSnapshot();
        return;
    }

    // Keep the target out of both the control allowlist and the public state.
    const bool targetActive = states.take(shellTarget) == QStringLiteral("active");
    emit snapshotReady(states, targetActive);
}

bool SystemdUserManager::updateUnitConnections(
    const QHash<QString, QString> &paths,
    QString &error
)
{
    for (auto it = unitPaths_.cbegin(); it != unitPaths_.cend(); ++it) {
        if (paths.value(it.key()) == it.value()) {
            continue;
        }
        connection_.disconnect(
            systemdService,
            it.value(),
            propertiesInterface,
            QStringLiteral("PropertiesChanged"),
            this,
            SLOT(unitPropertiesChanged(QString,QVariantMap,QStringList))
        );
    }

    for (auto it = paths.cbegin(); it != paths.cend(); ++it) {
        if (unitPaths_.value(it.key()) == it.value()) {
            continue;
        }
        if (!connection_.connect(
                systemdService,
                it.value(),
                propertiesInterface,
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(unitPropertiesChanged(QString,QVariantMap,QStringList))
            )) {
            error = QStringLiteral("Cannot monitor systemd unit %1").arg(it.key());
            return false;
        }
    }

    unitPaths_ = paths;
    return true;
}

void SystemdUserManager::fail(const QString &error)
{
    if (stopped_) {
        return;
    }

    stopped_ = true;
    emit monitoringFailed(error);
}

} // namespace HyprShelld
