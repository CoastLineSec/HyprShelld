#include "theme_service.h"

#include <QCoreApplication>

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  auto bus = QDBusConnection::sessionBus();
  HyprShelld::ThemeService service(bus);
  if (!bus.isConnected() ||
      !bus.registerObject("/org/hyprshelld/Theme1", &service,
                          QDBusConnection::ExportAllSlots |
                              QDBusConnection::ExportAllSignals) ||
      !bus.registerService("org.hyprshelld.Theme1"))
    return EXIT_FAILURE;
  service.start();
  return app.exec();
}
