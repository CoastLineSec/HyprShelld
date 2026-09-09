#include "color_service.h"
#include "color1_adaptor.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("hyprshelld-colord"));
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.registerService(QStringLiteral("org.hyprshelld.Color1"))) {
        qCritical() << "Cannot own the Color1 session service.";
        return 1;
    }
    HyprShelld::ColorService service(bus, HyprShelld::ColorService::imageHelperExecutable());
    const Color1Adaptor adaptor(&service);
    if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Color1"), &service,
        QDBusConnection::ExportAdaptors)) return 1;
    service.start();
    return app.exec();
}
