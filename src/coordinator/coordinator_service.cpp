#include "coordinator_service.h"

#include "systemd_user_manager.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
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

} // namespace

CoordinatorService::CoordinatorService(
    SystemdUserManager *manager,
    QDBusConnection connection,
    QObject *parent
)
    : QObject(parent)
    , manager_(manager)
    , connection_(std::move(connection))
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
    return manager_->start(error);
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
            if (value.metaType().id() == QMetaType::Bool) applyDockPreference(value.toBool());
        });
}

void CoordinatorService::dockConfigChanged(const QString &interfaceName, const QVariantMap &changed,
                                          const QStringList &invalidated)
{
    if (interfaceName != configInterface) return;
    const auto value = changed.constFind(dockProperty);
    if (value != changed.cend() && value->metaType().id() == QMetaType::Bool) {
        ++dockReadGeneration_;
        applyDockPreference(value->toBool());
    } else if (invalidated.contains(dockProperty)) {
        readDockPreference();
    }
}

void CoordinatorService::applyDockPreference(bool enabled)
{
    if (dockEnabled_ == enabled) return;
    const bool initiallyOff = !dockEnabled_.has_value() && !enabled;
    dockEnabled_ = enabled;
    const auto generation = ++dockJobGeneration_;
    if (initiallyOff && componentStates_.value(dockUnit).toString() == QStringLiteral("inactive")) return;
    submitDockPreference(generation, 0);
}

void CoordinatorService::submitDockPreference(quint64 generation, int retries)
{
    if (generation != dockJobGeneration_) return;
    const bool enabled = dockEnabled_.value_or(false);
    const auto method = enabled ? QStringLiteral("StartUnit") : QStringLiteral("StopUnit");
    manager_->controlUnit(dockUnit, method, enabled && policy_.isFailed(dockUnit),
        [this, generation, retries](bool accepted, const QString &error) {
            if (accepted || generation != dockJobGeneration_) return;
            // The user can reverse the switch while the previous systemd job
            // is finishing. Keep job mode "fail" to respect session shutdown.
            if (retries < 20 && error.contains(QStringLiteral("org.freedesktop.systemd1.TransactionIsDestructive"))) {
                QTimer::singleShot(250, this, [this, generation, retries] {
                    submitDockPreference(generation, retries + 1);
                });
            } else {
                qWarning().noquote() << "Cannot apply the dock preference:" << error;
            }
        }, [this, generation] { return generation == dockJobGeneration_; });
}

bool CoordinatorService::mayStart(const QString &unitName) const
{
    return unitName != dockUnit || dockEnabled_.value_or(false);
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

    if (!mayStart(unitName)) {
        reportError(QStringLiteral("org.hyprshelld.Coordinator1.Error.ComponentDisabled"),
                    QStringLiteral("Enable Show dock in Settings before starting the dock"));
        return;
    }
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
    if (action != QStringLiteral("stop") && !mayStart(unitName)) {
        reportError(QStringLiteral("org.hyprshelld.Coordinator1.Error.ComponentDisabled"),
                    QStringLiteral("Enable Show dock in Settings before starting the dock"));
        return;
    }
    requestUnitJob(unitName, *method, QStringLiteral("org.hyprshelld.Coordinator1.Error.ControlFailed"));
}

void CoordinatorService::requestUnitJob(const QString &unitName, const QString &method, const QString &errorName)
{
    const bool resetFailed = method != QStringLiteral("StopUnit") && policy_.isFailed(unitName);
    std::function<bool()> stillRequested;
    if (unitName == dockUnit) {
        const auto generation = ++dockJobGeneration_;
        stillRequested = [this, generation] { return generation == dockJobGeneration_; };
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
        [connection = connection_, request, errorName](
            bool accepted,
            const QString &error
        ) {
            if (accepted) {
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
        }, std::move(stillRequested)
    );
}

void CoordinatorService::applySnapshot(
    const QHash<QString, QString> &activeStates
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
        componentStates_ = states;
        changed.insert(QStringLiteral("ComponentStates"), states);
    }
    if (!initialized_) {
        initialized_ = true;
        emit initialized();
        watchDockPreference();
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
