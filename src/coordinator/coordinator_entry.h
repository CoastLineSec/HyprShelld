#pragma once
#include "components/plugin_permission_service.h"

namespace HyprShelld {
int runCoordinator(int argc, char **argv, PluginPermissionService::AreaProvider areaProvider = {});
}
