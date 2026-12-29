#include "coordinator_service.h"

#include "systemd_user_manager.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <QDebug>
#include <QVariantMap>

#include <utility>

namespace HyprShelld {
namespace {

const QString coordinatorInterface = QStringLiteral("org.hyprshelld.Coordinator1");
const QString coordinatorPath = QStringLiteral("/org/hyprshelld/Coordinator1");
const QString configInterface = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString dockUnit = QStringLiteral("hyprshelld-dockd.service");
const QString trayUnit = QStringLiteral("hyprshelld-trayd.service");
const QString trayRenderer = QStringLiteral("org.hyprshelld.TrayRenderer1");
const QString dockProperty = QStringLiteral("DockEnabled");
const QString unknownComponentError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.UnknownComponent"
);
const QString componentNotFailedError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.ComponentNotFailed"
);
const QString restartFailedError = QStringLiteral(
    "org.hyprshelld.Coordinator1.Error.RestartFailed"
);

// Only the two known on-demand units have a stop preference. It belongs
// to this shell session and must survive a direct coordinator restart.
QString stopMarker(const QString &unitName)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return runtime.isEmpty() ? QString{} : runtime + QLatin1Char('/') + unitName + QStringLiteral(".stopped");
}

void rememberStop(const QString &unitName, bool stopped)
{
    QFile marker(stopMarker(unitName));
    if (marker.fileName().isEmpty()) return;
    if (stopped == marker.exists()) return;
    if (stopped ? !marker.open(QIODevice::WriteOnly | QIODevice::NewOnly) : !marker.remove()) {
        qWarning().noquote() << "Cannot record session control for" << unitName << marker.errorString();
    }
}

} // namespace

CoordinatorService::CoordinatorService(
    SystemdUserManager *manager,
    QDBusConnection connection,
    QObject *parent
)
    : QObject(parent)
    , manager_(manager)
    , connection_(std::move(connection))
    , onDemandUnits_{{dockUnit, {}}, {trayUnit, {}}}
{
    Q_ASSERT(manager_ != nullptr);

    connect(
        manager_,
        &SystemdUserManager::snapshotReady,
        this,
        &CoordinatorService::applySnapshot
    );
    connect(
        manager_,
        &SystemdUserManager::monitoringFailed,
        this,
        &CoordinatorService::fatalError
    );
}

bool CoordinatorService::healthy() const
{
    return policy_.healthy();
}

QStringList CoordinatorService::failedUnits() const
{
    return policy_.failedUnits();
}

QString CoordinatorService::failureSummary() const
{
    return policy_.failureSummary();
}

bool CoordinatorService::start(QString &error)
{
    // Type=notify leaves systemd tracking our process after D-Bus loss.
    if (!connection_.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
            QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"),
            this, SLOT(sessionBusDisconnected()))) {
        error = QStringLiteral("Cannot monitor the coordinator bus connection");
        return false;
    }
    auto *owner = new QDBusServiceWatcher(coordinatorInterface, connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(owner, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this, ours = connection_.baseService()](const QString &, const QString &oldOwner,
                                                  const QString &newOwner) {
            if (oldOwner == ours && newOwner != ours)
                emit fatalError(QStringLiteral("Lost the coordinator bus name"));
        });
    return manager_->start(error);
}

void CoordinatorService::sessionBusDisconnected()
{
    if (!connection_.isConnected())
        emit fatalError(QStringLiteral("Lost the coordinator session bus"));
}

void CoordinatorService::watchDockPreference()
{
    // Reconnecting Configd may return the same preference after a manual stop.
    // Only the first snapshot and actual preference changes own a dock job.
    auto *watcher = new QDBusServiceWatcher(configInterface, connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &newOwner) {
            ++dockReadGeneration_;
            if (!newOwner.isEmpty()) readDockPreference();
        });
    connection_.connect(configInterface, configPath, propertiesInterface,
        QStringLiteral("PropertiesChanged"), this,
        SLOT(dockConfigChanged(QString,QVariantMap,QStringList)));
    readDockPreference();
}

void CoordinatorService::readDockPreference()
{
    auto call = QDBusMessage::createMethodCall(configInterface, configPath,
        propertiesInterface, QStringLiteral("Get"));
    call.setAutoStartService(false);
    call.setArguments({configInterface, dockProperty});
    const auto generation = ++dockReadGeneration_;
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, generation](QDBusPendingCallWatcher *finished) {
            const QDBusPendingReply<QDBusVariant> reply = *finished;
            finished->deleteLater();
            if (generation != dockReadGeneration_ || reply.isError()) return;
            const auto value = reply.value().variant();
            if (value.metaType().id() == QMetaType::Bool) applyDemand(dockUnit, value.toBool());
        });
}

void CoordinatorService::dockConfigChanged(const QString &interfaceName, const QVariantMap &changed,
                                          const QStringList &invalidated)
{
    if (interfaceName != configInterface) return;
    const auto value = changed.constFind(dockProperty);
    if (value != changed.cend() && value->metaType().id() == QMetaType::Bool) {
        ++dockReadGeneration_;
        applyDemand(dockUnit, value->toBool());
    } else if (invalidated.contains(dockProperty)) {
        readDockPreference();
    }
}

void CoordinatorService::watchTrayRenderer()
{
    // One renderer owns the name for every bar. An atomic handoff keeps the host alive.
    auto *renderer = new QDBusServiceWatcher(trayRenderer, connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(renderer, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) {
            applyDemand(trayUnit, !owner.isEmpty());
        });

    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("NameHasOwner"));
    call << trayRenderer;
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *finished) {
        const QDBusPendingReply<bool> reply = *finished;
        finished->deleteLater();
        // An ownership signal received during the initial query takes precedence.
        if (onDemandUnits_.value(trayUnit).requested.has_value()) return;
        if (reply.isError()) {
            qWarning().noquote() << "Cannot check tray renderer ownership:" << reply.error().message();
            return;
        }
        applyDemand(trayUnit, reply.value());
    });
}

void CoordinatorService::applyDemand(const QString &unitName, bool requested)
{
    auto &demand = onDemandUnits_[unitName];
    if (demand.requested == requested) return;
    const bool initial = !demand.requested.has_value();
    demand.requested = requested;
    const auto generation = ++demand.generation;
    if (!requested) rememberStop(unitName, false);
    // Inactive alone can also mean that demand arrived while we were down.
    if (initial && requested && recovering_ && QFile::exists(stopMarker(unitName))) return;
    if (initial && !requested && componentStates_.value(unitName).toString() == QStringLiteral("inactive")) return;
    submitDemand(unitName, generation, 0);
}

void CoordinatorService::submitDemand(const QString &unitName, quint64 generation, int retries)
{
    const auto demand = onDemandUnits_.value(unitName);
    if (generation != demand.generation) return;
    const bool enabled = demand.requested.value_or(false);
    const auto method = enabled ? QStringLiteral("StartUnit") : QStringLiteral("StopUnit");
    const auto stillRequested = [this, unitName, generation] {
        return generation == onDemandUnits_.value(unitName).generation;
    };
    manager_->controlUnit(unitName, method, enabled && policy_.isFailed(unitName),
        [this, unitName, generation, retries, stillRequested](bool accepted, const QString &error) {
            if (accepted || !stillRequested()) return;
            // A preceding activation may still be finishing. Job mode "fail"
            // prevents an individual component from replacing a shell shutdown.
            if (retries < 20 && error.contains(QStringLiteral("org.freedesktop.systemd1.TransactionIsDestructive"))) {
                QTimer::singleShot(250, this, [this, unitName, generation, retries] {
                    submitDemand(unitName, generation, retries + 1);
                });
            } else {
                qWarning().noquote() << "Cannot apply demand for" << unitName << error;
            }
        }, stillRequested);
}

bool CoordinatorService::checkStartAllowed(const QString &unitName) const
{
    const auto demand = onDemandUnits_.constFind(unitName);
    if (demand == onDemandUnits_.cend() || demand->requested.value_or(false)) return true;
    reportError(QStringLiteral("org.hyprshelld.Coordinator1.Error.ComponentDisabled"),
                unitName == trayUnit ? QStringLiteral("No system tray renderer is active")
                                     : QStringLiteral("Enable Show dock in Settings before starting the dock"));
    return false;
}

void CoordinatorService::RestartComponent(const QString &unitName)
{
    if (!CoordinatorPolicy::isKnown(unitName)) {
        reportError(
            unknownComponentError,
            QStringLiteral("The requested component is not managed by HyprShelld")
        );
        return;
    }

    if (!checkStartAllowed(unitName)) return;
    if (!policy_.isFailed(unitName)) {
        reportError(
            componentNotFailedError,
            QStringLiteral("The requested component is not failed")
        );
        return;
    }

    requestUnitJob(unitName, QStringLiteral("RestartUnit"), restartFailedError);
}

void CoordinatorService::ControlComponent(const QString &unitName, const QString &action)
{
    if (!CoordinatorPolicy::isKnown(unitName)) {
        reportError(unknownComponentError, QStringLiteral("The requested component is not managed by HyprShelld"));
        return;
    }

    static const QHash<QString, QString> methods {
        {QStringLiteral("start"), QStringLiteral("StartUnit")},
        {QStringLiteral("stop"), QStringLiteral("StopUnit")},
        {QStringLiteral("restart"), QStringLiteral("RestartUnit")},
    };
    const auto method = methods.constFind(action);
    if (method == methods.cend()) {
        reportError(QStringLiteral("org.hyprshelld.Coordinator1.Error.InvalidAction"),
                    QStringLiteral("Choose start, stop or restart"));
        return;
    }
    if (action != QStringLiteral("stop") && !checkStartAllowed(unitName)) return;
    requestUnitJob(unitName, *method, QStringLiteral("org.hyprshelld.Coordinator1.Error.ControlFailed"));
}

void CoordinatorService::requestUnitJob(const QString &unitName, const QString &method, const QString &errorName)
{
    const bool resetFailed = method != QStringLiteral("StopUnit") && policy_.isFailed(unitName);
    std::function<bool()> stillRequested;
    if (auto demand = onDemandUnits_.find(unitName); demand != onDemandUnits_.end()) {
        const auto generation = ++demand->generation;
        stillRequested = [this, unitName, generation] {
            return generation == onDemandUnits_.value(unitName).generation;
        };
    }
    if (!calledFromDBus()) {
        manager_->controlUnit(unitName, method, resetFailed, [](bool accepted, const QString &error) {
            if (!accepted) qWarning().noquote() << error;
        }, std::move(stillRequested));
        return;
    }

    const auto request = message();
    setDelayedReply(true);
    manager_->controlUnit(
        unitName, method, resetFailed,
        [connection = connection_, request, errorName, unitName, method, stillRequested](
            bool accepted,
            const QString &error
        ) {
            if (accepted) {
                if (stillRequested && stillRequested()) {
                    rememberStop(unitName, method == QStringLiteral("StopUnit"));
                }
                connection.send(request.createReply());
                return;
            }

            qWarning().noquote() << error;
            connection.send(
                request.createErrorReply(
                    errorName,
                    QStringLiteral("systemd did not accept the component job")
                )
            );
        }, stillRequested
    );
}

void CoordinatorService::applySnapshot(
    const QHash<QString, QString> &activeStates, bool targetActive
)
{
    QVariantMap changed;
    if (policy_.applySnapshot(activeStates)) {
        changed.insert(QStringLiteral("Healthy"), healthy());
        changed.insert(QStringLiteral("FailedUnits"), failedUnits());
        changed.insert(QStringLiteral("FailureSummary"), failureSummary());
    }
    QVariantMap states;
    for (auto it = activeStates.cbegin(); it != activeStates.cend(); ++it)
        states.insert(it.key(), it.value());
    if (states != componentStates_) {
        // A direct systemd stop bypasses ControlComponent. Only a unit we
        // actually saw running can have been stopped this way.
        for (auto it = onDemandUnits_.cbegin(); it != onDemandUnits_.cend(); ++it) {
            if (!it->requested.value_or(false)) continue;
            const auto before = componentStates_.value(it.key()).toString();
            const auto after = activeStates.value(it.key());
            if (before == after) continue;
            if (after == QStringLiteral("active")) {
                rememberStop(it.key(), false);
            } else if (after == QStringLiteral("inactive")
                       && (before == QStringLiteral("active") || before == QStringLiteral("deactivating"))) {
                rememberStop(it.key(), true);
            }
        }
        componentStates_ = states;
        changed.insert(QStringLiteral("ComponentStates"), states);
    }
    if (!initialized_) {
        recovering_ = targetActive;
        if (!recovering_) {
            rememberStop(trayUnit, false);
            rememberStop(dockUnit, false);
        }
        initialized_ = true;
        emit initialized();
        watchDockPreference();
        watchTrayRenderer();
        return;
    }

    if (!changed.isEmpty()) {
        publishChange(changed);
    }
}

void CoordinatorService::reportError(
    const QString &name,
    const QString &message
) const
{
    if (calledFromDBus()) {
        sendErrorReply(name, message);
    }
}

void CoordinatorService::publishChange(const QVariantMap &changed) const
{
    auto signal = QDBusMessage::createSignal(
        coordinatorPath,
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged")
    );
    signal.setArguments({coordinatorInterface, changed, QStringList()});

    if (!connection_.send(signal)) {
        qWarning() << "Failed to publish coordinator health change";
    }
}

} // namespace HyprShelld
