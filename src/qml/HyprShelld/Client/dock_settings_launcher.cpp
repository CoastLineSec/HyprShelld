#include "dock_settings_launcher.h"
#include "search1_interface.h"
#include "config/dock_pin.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

#include <utility>

namespace HyprShelld {

DockSettingsLauncher::DockSettingsLauncher(QObject *parent)
    : DockSettingsLauncher(QDBusConnection::sessionBus(), parent) {}

DockSettingsLauncher::DockSettingsLauncher(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection)) {
  const auto name = QStringLiteral("org.hyprshelld.Search1");
  auto *watcher = new QDBusServiceWatcher(name, connection_,
      QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
      [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
  if (connection_.interface())
    setOwner(connection_.interface()->serviceOwner(name).value());
}

DockSettingsLauncher::~DockSettingsLauncher() = default;

void DockSettingsLauncher::setOwner(const QString &owner) {
  if (search_ && search_->service() == owner)
    return;

  // Bind both calls to the running owner. Replacing it cancels its pending
  // replies, and clicking a dock item cannot start a stopped shell service.
  search_.reset();
  if (!owner.isEmpty()) {
    search_ = std::make_unique<OrgHyprshelldSearch1Interface>(owner,
        QStringLiteral("/org/hyprshelld/Search1"), connection_);
    search_->setTimeout(5000);
  }
  finish();
}

QString DockSettingsLauncher::settingsDesktopId() const {
  return QStringLiteral(HYPRSHELLD_SETTINGS_DESKTOP_ID ".desktop");
}

void DockSettingsLauncher::openSettings() {
  openApplication(settingsDesktopId());
}

void DockSettingsLauncher::openPinnedApplication(const QString &desktopId) {
  if (!desktopId.isEmpty() && DockPin::isValid(desktopId))
    openApplication(desktopId);
}

void DockSettingsLauncher::openApplication(const QString &desktopId) {
  if (!available() || busy_)
    return;
  busy_ = true;
  errorText_.clear();
  errorDesktopId_.clear();
  auto *call = new QDBusPendingCallWatcher(search_->GetApplicationCatalogState(), search_.get());
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, desktopId] {
    const QDBusPendingReply<QString, qulonglong, QString> reply = *call;
    call->deleteLater();
    if (reply.isError() || (reply.argumentAt<0>() != QStringLiteral("ready") &&
                            reply.argumentAt<0>() != QStringLiteral("degraded")) ||
        reply.argumentAt<1>() == 0) {
      finish(tr("The application catalog is unavailable. Try again."), desktopId);
      return;
    }
    activate(reply.argumentAt<1>(), desktopId);
  });
  emit stateChanged();
}

void DockSettingsLauncher::activate(qulonglong generation, const QString &desktopId) {
  // Searchd resolves the installed Desktop Entry and performs the GIO launch.
  // Quickshell currently supplies no activation token for a panel click.
  auto *call = new QDBusPendingCallWatcher(search_->ActivateApplication(generation,
      desktopId, {}, {}), search_.get());
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, desktopId] {
    const QDBusPendingReply<QString> reply = *call;
    call->deleteLater();
    if (!reply.isError() && reply.value() == QStringLiteral("accepted")) {
      finish();
    } else if (!reply.isError() && reply.value() == QStringLiteral("entry-unavailable")) {
      finish(tr("The application is no longer in the catalog."), desktopId);
    } else {
      finish(tr("The application could not open. Try again."), desktopId);
    }
  });
}

void DockSettingsLauncher::finish(const QString &errorText, const QString &desktopId) {
  busy_ = false;
  errorText_ = errorText;
  errorDesktopId_ = desktopId;
  emit stateChanged();
}

} // namespace HyprShelld
