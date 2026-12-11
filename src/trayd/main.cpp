#include "tray_service.h"

#include <QCoreApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 1 || qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS")) {
        qCritical("hyprshelld-trayd requires a session bus and takes no arguments.");
        return 2;
    }

    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.connect({}, QStringLiteral("/org/freedesktop/DBus/Local"),
            QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"), &app, SLOT(quit()))) {
        qCritical("Cannot monitor the session bus.");
        return 1;
    }
    HyprShelld::TrayService service(bus);
    if (!service.start()) {
        qCritical("Cannot start the system tray service.");
        return 1;
    }
    return app.exec();
}
