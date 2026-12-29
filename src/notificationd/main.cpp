#include "notification_service.h"
#include "banner_protocol.h"
#include "history_preference.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-notificationd"));
    const auto args = app.arguments();
    const bool shell = args.size() == 2 && args.at(1) == QStringLiteral("--shell");
    const bool managed = shell || (args.size() == 2 && args.at(1) == QStringLiteral("--shell-only"));
    if (!managed && ((args.size() != 3 && args.size() != 5)
        || args.at(1) != QStringLiteral("--bus-address") || args.at(2).isEmpty()
        || (args.size() == 5 && (args.at(3) != QStringLiteral("--config-bus-address") || args.at(4).isEmpty())))) {
        QTextStream(stderr) << "Usage: hyprshelld-notificationd --shell | --shell-only | --bus-address ADDRESS [--config-bus-address ADDRESS]\n";
        return 2;
    }

    auto bus = managed ? QDBusConnection::sessionBus()
                         : QDBusConnection::connectToBus(args.at(2), app.applicationName());
    if (!bus.isConnected()) {
        QTextStream(stderr) << "Cannot connect to the supplied D-Bus address.\n";
        return 1;
    }
    if (!bus.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"), QStringLiteral("org.freedesktop.DBus.Local"),
                     QStringLiteral("Disconnected"), &app, SLOT(quit()))) {
        QTextStream(stderr) << "Cannot observe the supplied bus.\n";
        return 1;
    }
    const auto configBus = managed || args.size() == 3 || args.at(4) == args.at(2)
        ? bus : QDBusConnection::connectToBus(args.at(4), QStringLiteral("notification-config"));
    HyprShelld::NotificationService service(bus, configBus, managed);
    HyprShelld::NotificationCenterControl controls(service);
    if (!bus.registerObject(HyprShelld::BannerProtocol::controlPath, &controls, QDBusConnection::ExportScriptableSlots)) {
        QTextStream(stderr) << "Cannot publish the notification renderer controls.\n";
        return 1;
    }
    if (!bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &service,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        QTextStream(stderr) << "Cannot publish the notifications interface.\n";
        return 1;
    }
    const auto name = managed ? HyprShelld::BannerProtocol::shellServer : HyprShelld::BannerProtocol::server;
    const auto result = bus.interface()->registerService(name,
        QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    if (!result.isValid() || result.value() != QDBusConnectionInterface::ServiceRegistered) {
        QTextStream(stderr) << "Cannot own the notification service on the supplied bus.\n";
        return 2;
    }
    HyprShelld::HistoryPreference preference(configBus);
    QObject::connect(&preference, &HyprShelld::HistoryPreference::enabledChanged,
                     &service, &HyprShelld::NotificationService::setHistoryEnabled);
    preference.watch();
    service.watchRenderer();
    if (shell && qEnvironmentVariableIsEmpty("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS"))
        service.watchApplicationProvider();
    return app.exec();
}
