#include "application/session_bus_peer.h"
#include "automatic_time_zone.h"
#include "component_catalog_client.h"
#include "component_config1_adaptor.h"
#include "component_config_service.h"
#include "config1_adaptor.h"
#include "config_service.h"
#include "config_store.h"
#include "geoclue_client.h"
#include "hyprsunset_controller.h"
#include "desktop_appearance_observer.h"
#include "login/publication.h"
#include "power/battery_warnings.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDebug>

#include <cstdlib>
#include <utility>

namespace {

constexpr auto configBusName = "org.hyprshelld.Config1";
constexpr auto startupBusName = "org.hyprshelld.Config1.Startup";
constexpr auto configObjectPath = "/org/hyprshelld/Config1";
constexpr auto componentConfigObjectPath = "/org/hyprshelld/Config1/Components";

#ifndef HYPRSHELLD_COMPONENT_DEFAULTS_FILE
#error                                                                         \
    "HYPRSHELLD_COMPONENT_DEFAULTS_FILE must name the protected component defaults"
#endif

#ifndef HYPRSUNSET_EXECUTABLE
#error "HYPRSUNSET_EXECUTABLE must name the required Hypr ecosystem daemon"
#endif
#ifndef HYPRCTL_EXECUTABLE
#error "HYPRCTL_EXECUTABLE must name the Hyprland IPC client"
#endif
#ifndef PGREP_EXECUTABLE
#error "PGREP_EXECUTABLE must name the process ownership probe"
#endif

} // namespace

int main(int argc, char *argv[]) {
  QCoreApplication application(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-configd"));
  QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

  auto connection = QDBusConnection::sessionBus();
  if (!connection.isConnected()) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot connect to the session bus: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  // Loading can migrate or repair snapshots. Reserve startup before writing
  // without advertising the public service until its objects are registered.
  if (!connection.registerService(QString::fromLatin1(startupBusName))) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot reserve Config1 startup: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }
  // An earlier version may own Config1 without the separate startup name.
  const auto existingOwner = connection.interface()->isServiceRegistered(
      QString::fromLatin1(configBusName));
  if (!existingOwner.isValid() || existingOwner.value()) {
    qCritical().noquote() << (existingOwner.isValid()
        ? QStringLiteral("Config1 already has an owner")
        : existingOwner.error().message());
    return EXIT_FAILURE;
  }

  HyprShelld::ConfigStore store(HyprShelld::ConfigPaths::standard());
  const auto loaded = store.load([](QString &error) {
    return HyprShelld::ComponentStore(HyprShelld::ComponentPaths::standard(
        QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE))).legacyTimeShowSeconds(error);
  });
  if (!loaded.success) {
    qCritical().noquote() << loaded.error;
    return EXIT_FAILURE;
  }

  // Runtime helpers must outlive ConfigService because the service keeps
  // non-owning pointers to them and reacts to their signals during shutdown.
  HyprShelld::GeoClueClient geoClue;
  HyprShelld::AutomaticTimeZone automaticTimeZone(geoClue, QDBusConnection::systemBus());
  HyprShelld::DesktopAppearanceObserver desktopAppearance(
      connection, HyprShelld::DesktopAppearanceObserver::sourceForDesktop(
          qEnvironmentVariable("XDG_CURRENT_DESKTOP")));
  HyprShelld::HyprsunsetController hyprsunset({
      .hyprsunsetExecutable = QStringLiteral(HYPRSUNSET_EXECUTABLE),
      .hyprctlExecutable = QStringLiteral(HYPRCTL_EXECUTABLE),
      .processProbeExecutable = QStringLiteral(PGREP_EXECUTABLE),
  });
  HyprShelld::ConfigService service(std::move(store), loaded, connection);
  const Config1Adaptor adaptor(&service);

  HyprShelld::ComponentConfigService componentService(
      HyprShelld::ComponentStore(HyprShelld::ComponentPaths::standard(
          QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE))),
      connection, loaded.legacyWorkspaceSettings);
  const ComponentConfig1Adaptor componentAdaptor(&componentService);

  if (!connection.registerObject(QString::fromLatin1(configObjectPath),
                                 &service, QDBusConnection::ExportAdaptors)) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register Config1 object: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  if (!connection.registerObject(QString::fromLatin1(componentConfigObjectPath),
                                 &componentService,
                                 QDBusConnection::ExportAdaptors)) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register ComponentConfig1 object: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  HyprShelld::Login::Publication loginPublication(connection, QDBusConnection::systemBus(),
      QStringLiteral(HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE));
  QObject::connect(&service, &HyprShelld::ConfigService::publicationInputsChanged,
      &loginPublication, [&service, &loginPublication] {
        loginPublication.setInputs(service.publicationInputs(), service.effectiveAppearanceMode());
      });
  loginPublication.setInputs(service.publicationInputs(), service.effectiveAppearanceMode());
  if (!connection.registerObject(QStringLiteral("/org/hyprshelld/Config1/Login"),
      &loginPublication, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
    qCritical() << "Cannot register login publication status";
    return EXIT_FAILURE;
  }
  if (!connection.registerService(QString::fromLatin1(configBusName))) {
    qCritical().noquote() << QStringLiteral("Cannot register Config1 service: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  const auto notificationAddress = qEnvironmentVariable("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
  auto notifications = connection;
  HyprShelld::BatteryWarnings::VerifyOwner verify;
  if (qEnvironmentVariableIsSet("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS")) {
    notifications = QDBusConnection::connectToBus(notificationAddress, QStringLiteral("battery-notifications"));
  } else {
    verify = [connection](const QString &owner) {
      return HyprShelld::isSessionBusPeer(connection, owner, "hyprshelld-notificationd.service", CONFIG_NOTIFICATION_PATH);
    };
  }
  HyprShelld::BatteryWarnings batteryWarnings(QDBusConnection::systemBus(), notifications,
                                              HyprShelld::BatteryWarnings::runtimeFile(connection), std::move(verify));
  QObject::connect(&service, &HyprShelld::ConfigService::batteryWarningsEnabledChanged,
                   &batteryWarnings, &HyprShelld::BatteryWarnings::setEnabled);
  batteryWarnings.setEnabled(service.batteryWarningsEnabled());

  // Only the public owner can start location and compositor companions.
  service.attachAppearanceRuntime(&geoClue, &hyprsunset, &automaticTimeZone);
  service.attachDesktopAppearance(&desktopAppearance);
  const auto desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':', Qt::SkipEmptyParts);
  if (desktops.contains(QStringLiteral("Hyprland"), Qt::CaseInsensitive)) {
    service.startHyprtoolkitSync(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                + QStringLiteral("/hypr/hyprtoolkit.conf"));
  }
  loginPublication.start();

  HyprShelld::ComponentCatalogClient catalogClient(connection);
  QObject::connect(&catalogClient,
                   &HyprShelld::ComponentCatalogClient::catalogChanged,
                   &componentService, [&catalogClient, &componentService] {
                     componentService.applyCatalog(catalogClient.catalog());
                   });
  QObject::connect(&catalogClient,
                   &HyprShelld::ComponentCatalogClient::catalogUnavailable,
                   &componentService,
                   &HyprShelld::ComponentConfigService::setCatalogUnavailable);
  QObject::connect(
      &componentService,
      &HyprShelld::ComponentConfigService::authoritativeSnapshotEstablished,
      &service, &HyprShelld::ConfigService::authorizeLegacyWorkspaceRetirement);
  catalogClient.start();

  return application.exec();
}
