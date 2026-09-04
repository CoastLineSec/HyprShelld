#include "gio_application_adapter.h"
#include "gio_application_monitor.h"
#include "launcher1_adaptor.h"
#include "launcher_favorites_observer.h"
#include "launcher_service.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>
#include <QMetaObject>

#include <cstdlib>
#include <utility>

namespace {

constexpr auto launcherBusName = "org.hyprshelld.Launcher1";
constexpr auto launcherObjectPath = "/org/hyprshelld/Launcher1";

struct WireCatalogState final {
  QString status;
  qulonglong generation = 0;
  QString errorCode;
};

[[nodiscard]] WireCatalogState wireState(
    const HyprShelld::Launchd::GioApplicationCatalogWorkerStatus &status) {
  using HyprShelld::Launchd::GioApplicationCatalogRefreshStatus;
  using HyprShelld::Launchd::GioApplicationCatalogWorkerState;

  WireCatalogState result{
      .status = QStringLiteral("initializing"),
      .generation = status.generation,
      .errorCode = QStringLiteral("none"),
  };
  switch (status.state) {
  case GioApplicationCatalogWorkerState::Initializing:
    result.status = QStringLiteral("initializing");
    break;
  case GioApplicationCatalogWorkerState::Ready:
    result.status = QStringLiteral("ready");
    break;
  case GioApplicationCatalogWorkerState::Degraded:
    result.status = QStringLiteral("degraded");
    break;
  case GioApplicationCatalogWorkerState::Unavailable:
    result.status = QStringLiteral("unavailable");
    break;
  }

  if (status.lastRefreshStatus) {
    switch (*status.lastRefreshStatus) {
    case GioApplicationCatalogRefreshStatus::Published:
      if (status.state == GioApplicationCatalogWorkerState::Degraded &&
          !status.automaticRefreshAvailable) {
        result.errorCode = QStringLiteral("monitor-unavailable");
      }
      break;
    case GioApplicationCatalogRefreshStatus::SourceUnavailable:
      result.errorCode = QStringLiteral("source-unavailable");
      break;
    case GioApplicationCatalogRefreshStatus::InvalidCatalog:
      result.errorCode = QStringLiteral("invalid-catalog");
      break;
    case GioApplicationCatalogRefreshStatus::GenerationExhausted:
      result.errorCode = QStringLiteral("generation-exhausted");
      break;
    }
  }
  return result;
}

} // namespace

int main(int argc, char *argv[]) {
  QCoreApplication application(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-launchd"));
  QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

  auto connection = QDBusConnection::sessionBus();
  if (!connection.isConnected()) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot connect to the session bus: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  HyprShelld::Launchd::GioApplicationCatalog catalog;
  HyprShelld::Launchd::GioSystemApplicationLaunchExecutor executor;
  HyprShelld::Launchd::GioApplicationActivationBackend activation(catalog,
                                                                  executor);
  HyprShelld::Launchd::LauncherCore core(catalog, activation);
  HyprShelld::Launchd::LauncherService service(core, connection);
  const Launcher1Adaptor adaptor(&service);

  if (!connection.registerObject(QString::fromLatin1(launcherObjectPath),
                                 &service, QDBusConnection::ExportAdaptors)) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register Launcher1 object: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }
  if (!connection.registerService(QString::fromLatin1(launcherBusName))) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register Launcher1 service: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  HyprShelld::Launchd::LauncherFavoritesObserver favoritesObserver(service,
                                                                   connection);
  favoritesObserver.start();

  HyprShelld::Launchd::GioApplicationCatalogMonitorWorker monitor(
      catalog,
      [&service](const HyprShelld::Launchd::GioApplicationCatalogWorkerStatus
                     &status) {
        const auto state = wireState(status);
        QMetaObject::invokeMethod(
            &service,
            [&service, state] {
              static_cast<void>(service.applyCatalogState(
                  state.status, state.generation, state.errorCode));
            },
            Qt::QueuedConnection);
      });

  service.setCatalogRefreshRequester(
      [&monitor](HyprShelld::Launchd::LauncherService::CatalogRefreshCompletion
                     completion) {
        return monitor.requestRefresh(
            [completion = std::move(completion)](
                const HyprShelld::Launchd::GioApplicationCatalogRefreshAttempt
                    &attempt) mutable {
              if (!completion)
                return;
              const auto state = wireState(attempt.status);
              completion(state.status, state.generation, state.errorCode);
            });
      });

  const auto initialState = wireState(monitor.status());
  static_cast<void>(service.applyCatalogState(
      initialState.status, initialState.generation, initialState.errorCode));

  return application.exec();
}
