#pragma once

#include "plugin_permission_service.h"

#include <QDBusConnection>
#include <QObject>

namespace HyprShelld {

class PortalAreaRequest;

class PortalAreaProvider final : public QObject {
public:
    explicit PortalAreaProvider(QDBusConnection bus);
    ~PortalAreaProvider() override;

    bool available() const;
    void locate(PluginPermissionService::AreaResult result);
    void cancel();

private:
    QDBusConnection bus_;
    PortalAreaRequest *request_ = nullptr;
};

} // namespace HyprShelld
