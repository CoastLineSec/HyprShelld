#include "application_favorites_observer.h"
#include "application/first_party_application_gate.h"
#include "gio_application_adapter.h"
#include "gio_application_monitor.h"
#include "gio_search_uri_opener.h"
#include "qprocess_search_settings_opener.h"
#include "search1_adaptor.h"
#include "search_service.h"
#include "search_settings_observer.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>
#include <QFile>
#include <QMetaObject>
#include <QStandardPaths>

#include <cstdlib>
#include <filesystem>
#include <utility>

namespace {

constexpr auto searchBusName = "org.hyprshelld.Search1";
constexpr auto searchObjectPath = "/org/hyprshelld/Search1";

struct WireCatalogState final {
  QString status;
  qulonglong generation = 0;
  QString errorCode;
};

[[nodiscard]] WireCatalogState wireState(
    const HyprShelld::Searchd::GioApplicationCatalogWorkerStatus &status) {
  using HyprShelld::Searchd::GioApplicationCatalogRefreshStatus;
  using HyprShelld::Searchd::GioApplicationCatalogWorkerState;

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
  QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-searchd"));
  QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

  auto connection = QDBusConnection::sessionBus();
  if (!connection.isConnected()) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot connect to the session bus: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  HyprShelld::Searchd::GioApplicationCatalog catalog;
  HyprShelld::Searchd::GioSystemApplicationLaunchExecutor executor;
  HyprShelld::Searchd::GioApplicationActivationBackend activation(catalog,
      executor, [connection](const HyprShelld::FirstPartyApplication application) {
        const auto state = HyprShelld::readApplicationAvailability(application,
                                                                    connection);
        return state.available && state.enabled;
      });
  HyprShelld::Searchd::LauncherCore core(catalog, activation);
  HyprShelld::Searchd::GioSearchUriOpener uriOpener;
  HyprShelld::Searchd::QProcessSearchSettingsOpener settingsOpener(
      QStringLiteral(HYPRSHELLD_SETTINGS_EXECUTABLE_PATH));
  HyprShelld::Searchd::SearchService service(core, connection);
  const auto cacheRoot =
      QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
  const auto databasePath =
      cacheRoot + QStringLiteral("/hyprshelld/searchd/filesystem.sqlite3");
  if (cacheRoot.isEmpty() ||
      !service.setFilesystemDatabasePath(
          std::filesystem::path(QFile::encodeName(databasePath).constData()))) {
    qCritical() << "Cannot configure the private Searchd cache location";
    return EXIT_FAILURE;
  }
  service.setUriOpener(&uriOpener);
  service.setSettingsOpener(&settingsOpener);
  // Config1 is the runtime authority. No provider result or Web activation is
  // accepted between D-Bus export and the exact-owner observer projection.
  service.clearSearchConfiguration();
  const Search1Adaptor adaptor(&service);

  if (!connection.registerObject(QString::fromLatin1(searchObjectPath),
                                 &service, QDBusConnection::ExportAdaptors)) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register Search1 object: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }
  if (!connection.registerService(QString::fromLatin1(searchBusName))) {
    qCritical().noquote() << QStringLiteral(
                                 "Cannot register Search1 service: %1")
                                 .arg(connection.lastError().message());
    return EXIT_FAILURE;
  }

  HyprShelld::Searchd::ApplicationFavoritesObserver favoritesObserver(
      service, connection);
  favoritesObserver.start();
  HyprShelld::Searchd::SearchSettingsObserver settingsObserver(service,
                                                               connection);
  settingsObserver.start();

  HyprShelld::Searchd::GioApplicationCatalogMonitorWorker monitor(
      catalog,
      [&service](const HyprShelld::Searchd::GioApplicationCatalogWorkerStatus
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
      [&monitor](HyprShelld::Searchd::SearchService::CatalogRefreshCompletion
                     completion) {
        return monitor.requestRefresh(
            [completion = std::move(completion)](
                const HyprShelld::Searchd::GioApplicationCatalogRefreshAttempt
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

  HyprShelld::ApplicationAvailabilityObserver calendardAvailability(
      HyprShelld::FirstPartyApplication::Calendard, connection);
  HyprShelld::ApplicationAvailabilityObserver emaildAvailability(
      HyprShelld::FirstPartyApplication::Emaild, connection);
  HyprShelld::ApplicationAvailabilityObserver contactsdAvailability(
      HyprShelld::FirstPartyApplication::Contactsd, connection);
  HyprShelld::ApplicationAvailabilityObserver filesAvailability(
      HyprShelld::FirstPartyApplication::Files, connection);
  const auto observeAvailability = [&](HyprShelld::ApplicationAvailabilityObserver &observer) {
    QObject::connect(&observer, &HyprShelld::ApplicationAvailabilityObserver::changed,
      &application, [&, observerPointer = &observer] {
        const auto &state = observerPointer->state();
        catalog.setProtectedApplicationEnabled(
            observerPointer->application(), state.available && state.enabled);
        static_cast<void>(monitor.requestRefresh());
      });
    observer.start();
  };
  observeAvailability(calendardAvailability);
  observeAvailability(emaildAvailability);
  observeAvailability(contactsdAvailability);
  observeAvailability(filesAvailability);

  return application.exec();
}
