#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDeadlineTimer>
#include <QTimer>
#include <QVariantMap>

#include <optional>

namespace HyprShelld {

class ComponentPlanController;
class PluginPermissionService;
class TemperatureWorkerJob;

class UnitConverterService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.UnitConverter1")
public:
    UnitConverterService(ComponentPlanController &plan, PluginPermissionService &desktop, QDBusConnection bus);

public slots:
    Q_SCRIPTABLE QVariantMap Convert(const QString &instanceId, const QString &surfacePlanDigest,
                                     const QString &requestId, const QString &direction, int milliValue);
    Q_SCRIPTABLE void Close(const QString &requestId);

private:
    struct Request {
        QString owner, instance, planDigest, token;
        QDBusMessage call;
        TemperatureWorkerJob *job;
        QDeadlineTimer expires;
    };
    bool active(const QString &owner, const QString &instance, const QString &planDigest) const;
    void complete(const QString &status, std::optional<int> value = {});

    ComponentPlanController &plan_;
    PluginPermissionService &desktop_;
    QDBusConnection bus_;
    QTimer deadline_;
    std::optional<Request> pending_;
};

} // namespace HyprShelld
