#include "coordinator/coordinator_entry.h"

#include <QTimer>

int main(int argc, char **argv)
{
    return HyprShelld::runCoordinator(argc, argv, {[] { return true; }, [](HyprShelld::PluginPermissionService::AreaResult result) {
        QTimer::singleShot(50, [result = std::move(result)] { result(QStringLiteral("Example City")); });
    }, {}});
}
