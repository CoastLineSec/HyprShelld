#include "email1_adaptor.h"
#include "email_engine_service.h"
#include "imap_sync_coordinator.h"
#include "email_quiescence_recovery.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"
#include "notificationd/banner_protocol.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>
#include <QTimer>

#include <cstdlib>
#include <sys/stat.h>

int main(int argc, char **argv) {
  ::umask(0077);
  QCoreApplication application(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-emaild"));
  QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

  auto bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    qCritical() << "Cannot connect Emaild to the session bus.";
    return EXIT_FAILURE;
  }

  const auto projectAuthority = [](const HyprShelld::ApplicationAvailability &value) {
    return HyprShelld::Emaild::ComponentAuthorityProjection{
        .available = value.available,
        .enabled = value.enabled,
        .revision = value.revision,
    };
  };
  HyprShelld::Emaild::EmailStorage storage(
      HyprShelld::Emaild::EmailStorage::defaultRootPath());
  const auto opened = storage.open();
  if (!opened.ok()) {
    qCritical() << "Cannot open Emaild's private storage.";
    return EXIT_FAILURE;
  }
  const auto initialSnapshot = storage.snapshot();

  HyprShelld::Emaild::ImapSyncCoordinator syncCoordinator(storage,
                                                           &application);
  HyprShelld::Emaild::EmailEngineService service(storage);
  service.setAuthorityAvailable(false);
  const auto address = qEnvironmentVariable("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
  const auto notifications = address.isEmpty() ? bus
      : QDBusConnection::connectToBus(address, QStringLiteral("emaild-notifications"));
  service.setNotificationRuntime(notifications, address.isEmpty()
      ? HyprShelld::BannerProtocol::shellServer : HyprShelld::BannerProtocol::server,
      [installed = address.isEmpty()](const auto &connection, const auto &owner) {
        return HyprShelld::isSessionBusPeer(connection, owner,
            installed ? "hyprshelld-notificationd.service" : nullptr, HYPRSHELLD_NOTIFICATIOND_PATH);
      }, [bus] {
        QString error;
        return HyprShelld::launchFirstPartyApplication(
            HyprShelld::FirstPartyApplication::Emaild, bus, error);
      });
  service.setSyncRuntime(
      [&syncCoordinator](HyprShelld::Emaild::EmailProfileBinding binding,
                         HyprShelld::Emaild::MailboxTarget target,
                         HyprShelld::Emaild::EmailEngineService::SyncCompletion
                             completion) {
        return syncCoordinator.request(std::move(binding),
                                       std::move(completion), std::move(target));
      },
      [&syncCoordinator](std::optional<QString> profileId) {
        syncCoordinator.cancel(std::move(profileId));
      });
  const Email1Adaptor adaptor(&service);
  HyprShelld::Emaild::SyncConditionsMonitor conditions(QDBusConnection::systemBus());
  QObject::connect(&conditions, &HyprShelld::Emaild::SyncConditionsMonitor::changed,
                   &service, [&] { service.setSyncConditions(conditions.conditions()); });
  conditions.start();
  service.setSyncConditions(conditions.conditions());
  const auto path = QString::fromLatin1(HyprShelld::Emaild::emailObjectPath);
  if (!bus.registerObject(path, &service, QDBusConnection::ExportAdaptors) ||
      !bus.registerService(
          QString::fromLatin1(HyprShelld::Emaild::emailBusName))) {
    bus.unregisterObject(path);
    qCritical() << "Cannot own the Email1 bootstrap service.";
    return EXIT_FAILURE;
  }

  HyprShelld::ApplicationAvailabilityObserver authorityObserver(
      HyprShelld::FirstPartyApplication::Emaild, bus, &application);
  QTimer authorityBootstrap(&application);
  authorityBootstrap.setSingleShot(true);
  authorityBootstrap.setInterval(15000);
  QTimer quiescenceWatchdog(&application);
  quiescenceWatchdog.setSingleShot(true);
  quiescenceWatchdog.setInterval(15000);

  const auto applyAuthority = [&](const HyprShelld::ApplicationAvailability &state,
                                  const bool watchdogExpired) {
    service.setAuthorityAvailable(state.available && state.enabled);
    if (!state.available)
      return;
    authorityBootstrap.stop();
    const auto snapshot = storage.snapshot();
    const auto action = HyprShelld::Emaild::decideQuiescenceRecovery(
        snapshot, projectAuthority(state), watchdogExpired);
    if (action == HyprShelld::Emaild::QuiescenceRecoveryAction::ExitDisabled) {
      application.quit();
      return;
    }
    if (action ==
        HyprShelld::Emaild::QuiescenceRecoveryAction::ResumeAndOperate) {
      const auto resumed = storage.cancelDisable(snapshot.quiesceRequestId,
                                                 snapshot.quiesceGeneration);
      if (!resumed.ok()) {
        qCritical() << "Cannot resume Emaild after component reconciliation.";
        application.exit(EXIT_FAILURE);
        return;
      }
      emit service.SnapshotChanged(resumed.revision);
      quiescenceWatchdog.stop();
    }
    if (action ==
            HyprShelld::Emaild::QuiescenceRecoveryAction::ServeQuiesced &&
        !quiescenceWatchdog.isActive())
      quiescenceWatchdog.start();
  };

  QObject::connect(&authorityObserver,
                   &HyprShelld::ApplicationAvailabilityObserver::changed,
                   &application, [&] {
                     applyAuthority(authorityObserver.state(), false);
                   });
  QObject::connect(&authorityBootstrap, &QTimer::timeout, &application, [&] {
    qCritical() << "Emaild component authority did not become available.";
    application.exit(EXIT_FAILURE);
  });
  QObject::connect(&quiescenceWatchdog, &QTimer::timeout, &application, [&] {
    const auto current = HyprShelld::readApplicationAvailability(
        HyprShelld::FirstPartyApplication::Emaild, bus);
    applyAuthority(current, true);
    if (storage.snapshot().quiesced && !quiescenceWatchdog.isActive())
      quiescenceWatchdog.start();
  });
  QObject::connect(&service, &HyprShelld::Emaild::EmailEngineService::SnapshotChanged,
                   &application, [&] {
                     if (storage.snapshot().quiesced)
                       quiescenceWatchdog.start();
                     else
                       quiescenceWatchdog.stop();
                   }, Qt::QueuedConnection);
  authorityObserver.start();
  authorityBootstrap.start();
  if (initialSnapshot.quiesced)
    quiescenceWatchdog.start();
  return application.exec();
}
