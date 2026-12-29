#include "coordinator_entry.h"
#include "coordinator1_adaptor.h"
#include "application/first_party_application_gate.h"
#include "coordinator_service.h"
#include "component_runtime1_adaptor.h"
#include "components/component_plan_controller.h"
#include "components/portal_area_provider.h"
#include "components/unit_converter_service.h"
#include "components/component_plan_hydrator.h"
#include "components/component_runtime_service.h"
#include "systemd_user_manager.h"
#include "wallpaper/wallpaper_controller.h"
#include "lock_login/idle_controller.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>

#include <systemd/sd-daemon.h>

#include <cstdlib>

namespace {

constexpr auto coordinatorBusName = "org.hyprshelld.Coordinator1";
constexpr auto coordinatorObjectPath = "/org/hyprshelld/Coordinator1";
constexpr auto componentRuntimeObjectPath =
    "/org/hyprshelld/Coordinator1/Components";

} // namespace

int HyprShelld::runCoordinator(int argc, char **argv, PluginPermissionService::AreaProvider areaProvider)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hyprshelld"));
    QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

    // This bounded coordinator command does not construct shell controllers or
    // start the shell target. systemd owns the independent application lifetime.
    const auto arguments = application.arguments();
    if (arguments.size() == 2) {
        const auto launch = [](FirstPartyApplication app) {
            QString error;
            if (launchFirstPartyApplication(app, QDBusConnection::sessionBus(), error))
                return EXIT_SUCCESS;
            qCritical().noquote() << error;
            return EXIT_FAILURE;
        };
        const auto &command = arguments.at(1);
        if (command == QStringLiteral("--launch-calendard"))
            return launch(FirstPartyApplication::Calendard);
        if (command == QStringLiteral("--launch-email"))
            return launch(FirstPartyApplication::Emaild);
        if (command == QStringLiteral("--launch-contacts"))
            return launch(FirstPartyApplication::Contactsd);
        if (command == QStringLiteral("--launch-files"))
            return launch(FirstPartyApplication::Files);
        if (command == QStringLiteral("--launch-notepadd"))
            return launch(FirstPartyApplication::Notepadd);
        if (command == QStringLiteral("--launch-clock"))
            return launch(FirstPartyApplication::Clock);
        if (command == QStringLiteral("--launch-calculatord"))
            return launch(FirstPartyApplication::Calculatord);
        if (command == QStringLiteral("--launch-weather"))
            return launch(FirstPartyApplication::Weather);
    }
    if (arguments.size() != 1) {
        qCritical() << "Usage: hyprshelld [--launch-calendard|--launch-email|--launch-contacts|--launch-files|--launch-notepadd|--launch-weather|--launch-clock|--launch-calculatord]";
        return EXIT_FAILURE;
    }

    auto connection = QDBusConnection::sessionBus();
    if (!connection.isConnected()) {
        qCritical().noquote() << QStringLiteral("Cannot connect to the session bus: %1")
                                    .arg(connection.lastError().message());
        return EXIT_FAILURE;
    }

    HyprShelld::SystemdUserManager manager(connection);
    HyprShelld::CoordinatorService service(&manager, connection);
    HyprShelld::WallpaperController wallpaper(connection);
    HyprShelld::IdleLockController idleLock(connection);
    const Coordinator1Adaptor adaptor(&service);
    HyprShelld::ComponentPlanController componentPlanController(
        HyprShelld::ComponentRuntimeHealthPaths::standard()
    );
    PortalAreaProvider portal(connection);
    if (!areaProvider.locate) {
        areaProvider = {
            [&portal] { return portal.available(); },
            [&portal](PluginPermissionService::AreaResult result) { portal.locate(std::move(result)); },
            [&portal] { portal.cancel(); },
        };
    }
    PluginPermissionService permissions(&componentPlanController, connection, std::move(areaProvider));
    UnitConverterService unitConverter(componentPlanController, permissions, connection);
    HyprShelld::ComponentRuntimeService componentRuntimeService(
        &componentPlanController,
        connection
    );
    const ComponentRuntime1Adaptor componentRuntimeAdaptor(
        &componentRuntimeService
    );
    HyprShelld::ComponentPlanHydrator componentPlanHydrator(
        &componentPlanController,
        connection
    );

    QObject::connect(
        &service,
        &HyprShelld::CoordinatorService::initialized,
        &application,
        [
            &application,
            &connection,
            &service,
            &permissions,
            &unitConverter,
            &componentRuntimeService,
            &componentPlanController,
            &componentPlanHydrator,
            &wallpaper,
            &idleLock
        ]() {
            if (!connection.registerObject(
                    QString::fromLatin1(coordinatorObjectPath),
                    &service,
                    QDBusConnection::ExportAdaptors
                )) {
                qCritical().noquote() << QStringLiteral("Cannot register Coordinator1 object: %1")
                                            .arg(connection.lastError().message());
                application.exit(EXIT_FAILURE);
                return;
            }

            if (!connection.registerObject(
                    QString::fromLatin1(componentRuntimeObjectPath),
                    &componentRuntimeService,
                    QDBusConnection::ExportAdaptors
                )) {
                qCritical().noquote()
                    << QStringLiteral("Cannot register ComponentRuntime1 object: %1")
                           .arg(connection.lastError().message());
                application.exit(EXIT_FAILURE);
                return;
            }

            if (!connection.registerObject(
                    QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper"), &wallpaper,
                    QDBusConnection::ExportAllProperties | QDBusConnection::ExportScriptableSlots
                        | QDBusConnection::ExportScriptableSignals)) {
                qCritical() << "Cannot register wallpaper runtime object";
                application.exit(EXIT_FAILURE);
                return;
            }
            if (!connection.registerObject(
                    QStringLiteral("/org/hyprshelld/Coordinator1/IdleLock"), &idleLock,
                    QDBusConnection::ExportAllProperties | QDBusConnection::ExportScriptableSlots
                        | QDBusConnection::ExportScriptableSignals)) {
                qCritical() << "Cannot register automatic-locking runtime object";
                application.exit(EXIT_FAILURE);
                return;
            }

            if (!connection.registerObject(QStringLiteral("/org/hyprshelld/Coordinator1/PluginPermissions"),
                    &permissions, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
                qCritical() << "Cannot register plugin permissions object";
                application.exit(EXIT_FAILURE);
                return;
            }

            if (!connection.registerObject(QStringLiteral("/org/hyprshelld/Coordinator1/UnitConverter"),
                    &unitConverter, QDBusConnection::ExportScriptableSlots)) {
                qCritical() << "Cannot register unit converter";
                application.exit(EXIT_FAILURE);
                return;
            }

            // Keep readiness at the D-Bus publication boundary. The manager
            // tracks the process exit independently of name loss on a crash.
            if (!connection.registerService(QString::fromLatin1(coordinatorBusName))) {
                qCritical().noquote() << QStringLiteral("Cannot register Coordinator1 service: %1")
                                            .arg(connection.lastError().message());
                application.exit(EXIT_FAILURE);
                return;
            }

            if (sd_notify(0, "READY=1") < 0) {
                qCritical() << "Cannot report coordinator readiness to systemd";
                application.exit(EXIT_FAILURE);
                return;
            }

            QString runtimeHealthError;
            if (!componentPlanController.initializeRuntimeHealth(
                    runtimeHealthError
                )) {
                qWarning().noquote()
                    << QStringLiteral(
                           "Third-party component safe mode is active: %1"
                       ).arg(runtimeHealthError);
            }

            componentPlanHydrator.start();
            wallpaper.start();
            idleLock.start();
        }
    );

    QObject::connect(
        &service,
        &HyprShelld::CoordinatorService::fatalError,
        &application,
        [&application](const QString &error) {
            qCritical().noquote() << error;
            application.exit(EXIT_FAILURE);
        }
    );

    QString error;
    if (!service.start(error)) {
        qCritical().noquote() << error;
        return EXIT_FAILURE;
    }

    return application.exec();
}
