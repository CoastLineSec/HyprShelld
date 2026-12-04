#pragma once

#include "coordinator_policy.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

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

signals:
    void initialized();
    void fatalError(const QString &error);

private:
    void applySnapshot(const QHash<QString, QString> &activeStates);
    void requestUnitJob(const QString &unitName, const QString &method, const QString &errorName);
    void reportError(const QString &name, const QString &message) const;
    void publishChange(const QVariantMap &changed) const;

    SystemdUserManager *manager_;
    CoordinatorPolicy policy_;
    QVariantMap componentStates_;
    QDBusConnection connection_;
    bool initialized_ = false;
};

} // namespace HyprShelld
