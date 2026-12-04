#include "coordinator_service.h"

#include "systemd_user_manager.h"

#include <QDBusMessage>
#include <QDebug>
#include <QVariantMap>

#include <utility>

namespace HyprShelld {
namespace {

const QString coordinatorInterface = QStringLiteral("org.hyprshelld.Coordinator1");
const QString coordinatorPath = QStringLiteral("/org/hyprshelld/Coordinator1");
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

void CoordinatorService::RestartComponent(const QString &unitName)
{
    if (!CoordinatorPolicy::isKnown(unitName)) {
        reportError(
            unknownComponentError,
            QStringLiteral("The requested component is not managed by HyprShelld")
        );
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
    requestUnitJob(unitName, *method, QStringLiteral("org.hyprshelld.Coordinator1.Error.ControlFailed"));
}

void CoordinatorService::requestUnitJob(const QString &unitName, const QString &method, const QString &errorName)
{
    const bool resetFailed = method != QStringLiteral("StopUnit") && policy_.isFailed(unitName);
    if (!calledFromDBus()) {
        manager_->controlUnit(unitName, method, resetFailed, [](bool accepted, const QString &error) {
            if (!accepted) qWarning().noquote() << error;
        });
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
        }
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
