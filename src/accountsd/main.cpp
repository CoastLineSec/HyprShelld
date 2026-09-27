#include "accounts_service.h"
#include "accounts1_adaptor.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-accountsd"));
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.registerService(QStringLiteral("org.hyprshelld.Accounts1"))) {
        qCritical() << "Cannot own the Accounts1 session service.";
        return 1;
    }
    HyprShelld::AccountsService service(bus);
    const Accounts1Adaptor adaptor(&service);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Accounts1"), &service, QDBusConnection::ExportAdaptors)) return 1;
    return app.exec();
}
