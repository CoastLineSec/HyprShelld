#include "incoming_firewall_client.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <unistd.h>

namespace {
const QString service = QStringLiteral("org.hyprshelld.IncomingFirewall1");
const QString path = QStringLiteral("/org/hyprshelld/IncomingFirewall1");
QDBusMessage call(const QString &method) {
  return QDBusMessage::createMethodCall(service, path, service, method);
}
} // namespace
namespace HyprShelld {
IncomingFirewallClient::IncomingFirewallClient(QObject *parent)
    : QObject(parent) {
  auto bus = QDBusConnection::systemBus();
  bus.connect(service, path, service, QStringLiteral("Changed"), this,
              SLOT(refresh()));
  const QString notifications = QStringLiteral("org.freedesktop.Notifications");
  auto session = QDBusConnection::sessionBus();
  session.connect(
      notifications, QStringLiteral("/org/freedesktop/Notifications"),
      QStringLiteral("org.freedesktop.DBus.Properties"),
      QStringLiteral("PropertiesChanged"), this,
      SLOT(notificationProperties(QString, QVariantMap, QStringList)));
  auto *notifier = new QDBusServiceWatcher(
      notifications, session, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(notifier, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this] { refreshInhibition(); });
  auto *watcher = new QDBusServiceWatcher(
      service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &, const QString &, const QString &owner) {
            if (!owner.isEmpty()) {
              refresh();
            } else {
              ++serial_;
              snapshot_.clear();
              available_ = false;
              emit changed();
            }
          });
}
void IncomingFirewallClient::setActive(bool value) {
  if (active_ == value)
    return;
  active_ = value;
  refreshInhibition();
  ++serial_;
  snapshot_.clear();
  error_.clear();
  emit changed();
  refresh();
}
void IncomingFirewallClient::notificationProperties(
    const QString &interface, const QVariantMap &properties,
    const QStringList &invalidated) {
  if (interface != QStringLiteral("org.freedesktop.Notifications"))
    return;
  if (properties.contains(QStringLiteral("Inhibited")) ||
      invalidated.contains(QStringLiteral("Inhibited")))
    refreshInhibition();
}
void IncomingFirewallClient::refreshInhibition() {
  if (!active_ || !passive_)
    return;
  const QString name = QStringLiteral("org.freedesktop.Notifications");
  auto msg = QDBusMessage::createMethodCall(
      name, QStringLiteral("/org/freedesktop/Notifications"),
      QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
  msg.setAutoStartService(false);
  msg << name << QStringLiteral("Inhibited");
  const auto revision = ++notificationRevision_;
  auto *watch = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(msg, 3000), this);
  connect(
      watch, &QDBusPendingCallWatcher::finished, this, [this, watch, revision] {
        QDBusPendingReply<QDBusVariant> reply = *watch;
        watch->deleteLater();
        if (revision != notificationRevision_)
          return;
        const bool value = !reply.isError() && reply.value().variant().toBool();
        if (inhibited_ != value) {
          inhibited_ = value;
          emit changed();
        }
      });
}
void IncomingFirewallClient::setPassive(bool value) {
  if (passive_ == value)
    return;
  passive_ = value;
  emit changed();
  refresh();
}
void IncomingFirewallClient::refresh() {
  if (!active_)
    return;
  auto message = call(QStringLiteral("Snapshot"));
  const bool enabled = QFileInfo::exists(
      QStringLiteral("/var/lib/hyprshelld-incoming-firewall/enabled-%1")
          .arg(getuid()));
  if (passive_ && !enabled) {
    ++serial_;
    if (!snapshot_.isEmpty()) {
      snapshot_.clear();
      emit changed();
    }
    return;
  }
  const auto serial = ++serial_;
  auto *watch = new QDBusPendingCallWatcher(
      QDBusConnection::systemBus().asyncCall(message, 8000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this,
          [this, serial, watch] {
            QDBusPendingReply<QString> reply = *watch;
            watch->deleteLater();
            if (serial != serial_)
              return;
            available_ = !reply.isError();
            const auto doc =
                available_ ? QJsonDocument::fromJson(reply.value().toUtf8())
                           : QJsonDocument();
            snapshot_ = doc.object().toVariantMap();
            if (!snapshot_.value(QStringLiteral("enabled")).toBool()) otherListeners_.clear();
            emit changed();
          });
}
void IncomingFirewallClient::inspectListeners() {
  if (!active_ || writing_ || !available_)
    return;
  writing_ = true;
  error_.clear();
  emit changed();
  auto *watch =
      new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(
                                      call(QStringLiteral("Inspect")), 10000),
                                  this);
  connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
    QDBusPendingReply<QString> reply = *watch;
    watch->deleteLater();
    writing_ = false;
    otherListeners_.clear();
    if (reply.isError())
      error_ = tr("Could not inspect network listeners.");
    else
      otherListeners_ = QJsonDocument::fromJson(reply.value().toUtf8())
                            .array()
                            .toVariantList();
    emit changed();
  });
}
void IncomingFirewallClient::setPreference(const QString &setting, bool value) {
  write(QStringLiteral("Set"), setting,
        value ? QStringLiteral("yes") : QStringLiteral("no"));
}
void IncomingFirewallClient::decide(const QString &key,
                                    const QString &decision) {
  write(QStringLiteral("Decide"), key, decision);
}
void IncomingFirewallClient::write(const QString &method, const QString &key,
                                   const QString &value) {
  if (!active_ || writing_ || !available_)
    return;
  writing_ = true;
  error_.clear();
  emit changed();
  auto message = call(method);
  message.setInteractiveAuthorizationAllowed(true);
  message << key << value;
  auto *watch = new QDBusPendingCallWatcher(
      QDBusConnection::systemBus().asyncCall(message, 120000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
    QDBusPendingReply<> reply = *watch;
    watch->deleteLater();
    writing_ = false;
    if (reply.isError())
      error_ = tr("The firewall could not apply the change. Check "
                  "authorization and the firewall service.");
    emit changed();
    refresh();
  });
}
} // namespace HyprShelld
