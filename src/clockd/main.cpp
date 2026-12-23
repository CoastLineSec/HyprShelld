#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "protocol.h"
#include "service.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <sys/stat.h>

int main(int argc, char **argv)
{
    using namespace HyprShelld;
    using namespace HyprShelld::Clock;
    umask(0077);
    QCoreApplication app(argc, argv);
    if (argc != 1)
        return 2;
    auto bus = QDBusConnection::sessionBus();
    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    if (!bus.isConnected() || state.isEmpty())
        return 1;
    Service service(bus, state + "/hyprshelld/clockd", [bus](const QString &owner, Peer peer) {
        if (peer == Peer::Bar)
            return isSessionBusPeer(bus, owner, "hyprshelld-bard.service", CLOCK_BAR_PATH);
        if (peer == Peer::Notifications)
            return isSessionBusPeer(bus, owner, "hyprshelld-notificationd.service", CLOCK_NOTIFICATION_PATH);
        return isSessionBusPeer(bus, owner, "hyprshelld-clock.service", CLOCK_APP_PATH);
    });
    if (!bus.registerObject(busPath, &service,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals) ||
        !bus.registerService(busName))
        return 1;
    ApplicationAvailabilityObserver authority(FirstPartyApplication::Clock, bus);
    QTimer retry;
    retry.setInterval(15000);
    QObject::connect(&retry, &QTimer::timeout, &authority, &ApplicationAvailabilityObserver::refresh);
    QObject::connect(&authority, &ApplicationAvailabilityObserver::changed, &service, [&] {
        const auto &current = authority.state();
        if (current.available)
            retry.stop();
        else if (!retry.isActive())
            retry.start();
        service.setEnabled(current.available && current.enabled);
    });
    retry.start();
    authority.start();
    return app.exec();
}
