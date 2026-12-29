#pragma once

#include "coordinator_policy.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

namespace HyprShelld {

class SystemdUserManager;

class CoordinatorService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_PROPERTY(bool Healthy READ healthy)
    Q_PROPERTY(QStringList FailedUnits READ failedUnits)
    Q_PROPERTY(QString FailureSummary READ failureSummary)
    Q_PROPERTY(QVariantMap ComponentStates READ componentStates)

public:
    CoordinatorService(
        SystemdUserManager *manager,
        QDBusConnection connection,
        QObject *parent = nullptr
    );

    [[nodiscard]] bool healthy() const;
    [[nodiscard]] QStringList failedUnits() const;
    [[nodiscard]] QString failureSummary() const;
    [[nodiscard]] QVariantMap componentStates() const { return componentStates_; }
    [[nodiscard]] bool start(QString &error);

public slots:
    void RestartComponent(const QString &unitName);
    void ControlComponent(const QString &unitName, const QString &action);

private slots:
    void sessionBusDisconnected();
    void dockConfigChanged(const QString &interfaceName, const QVariantMap &changed, const QStringList &invalidated);

signals:
    void initialized();
    void fatalError(const QString &error);

private:
    void watchDockPreference();
    void readDockPreference();
    void watchTrayRenderer();
    void applyDemand(const QString &unitName, bool requested);
    void submitDemand(const QString &unitName, quint64 generation, int retries);
    [[nodiscard]] bool checkStartAllowed(const QString &unitName) const;
    void applySnapshot(const QHash<QString, QString> &activeStates, bool targetActive);
    void requestUnitJob(const QString &unitName, const QString &method, const QString &errorName);
    void reportError(const QString &name, const QString &message) const;
    void publishChange(const QVariantMap &changed) const;

    SystemdUserManager *manager_;
    CoordinatorPolicy policy_;
    QVariantMap componentStates_;
    QDBusConnection connection_;
    bool initialized_ = false;
    bool recovering_ = false;
    quint64 dockReadGeneration_ = 0;
    struct Demand {
        std::optional<bool> requested;
        quint64 generation = 0;
    };
    QHash<QString, Demand> onDemandUnits_;
};

} // namespace HyprShelld
