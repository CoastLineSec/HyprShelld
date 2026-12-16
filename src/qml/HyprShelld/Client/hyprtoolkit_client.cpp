#include "hyprtoolkit_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Config1");
const QString path = QStringLiteral("/org/hyprshelld/Config1");

QDBusMessage request(const QString &method) {
  auto call = QDBusMessage::createMethodCall(service, path, service, method);
  call.setAutoStartService(false);
  return call;
}
}

HyprtoolkitClient::HyprtoolkitClient(QObject *parent)
    : HyprtoolkitClient(QDBusConnection::sessionBus(), parent) {}

HyprtoolkitClient::HyprtoolkitClient(QDBusConnection bus, QObject *parent)
    : QObject(parent), bus_(std::move(bus)) {
  bus_.connect(service, path, service, QStringLiteral("HyprtoolkitStatusChanged"), this, SLOT(invalidate()));
  auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &HyprtoolkitClient::reset);
}

void HyprtoolkitClient::setActive(bool active) {
  if (active_ == active) return;
  active_ = active;
  reset();
}

void HyprtoolkitClient::reset() {
  ++serial_;
  busy_ = invalidated_ = false;
  status_.clear();
  error_.clear();
  if (active_) read();
  emit changed();
}

void HyprtoolkitClient::invalidate() {
  if (!active_) return;
  if (busy_) {
    invalidated_ = true;
    return;
  }
  read();
  emit changed();
}

void HyprtoolkitClient::refresh() {
  if (!active_ || busy_) return;
  error_.clear();
  invalidate();
}

void HyprtoolkitClient::read() {
  busy_ = true;
  invalidated_ = false;
  const auto serial = ++serial_;
  auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(request("GetHyprtoolkitStatus"), 3000), this);
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, serial] {
    const QDBusPendingReply<QVariantMap> reply = *call;
    call->deleteLater();
    if (serial != serial_) return;
    if (invalidated_) {
      read();
      return;
    }
    busy_ = false;
    status_ = reply.isError() ? QVariantMap{} : reply.value();
    emit changed();
  });
}

void HyprtoolkitClient::setEnabled(bool enabled) {
  const auto token = status_.value("token").toString();
  if (!active_ || busy_ || token.isEmpty() || (enabled && status_.value("preview").toString().isEmpty()))
    return;
  busy_ = true;
  error_.clear();
  auto message = request("SetHyprtoolkitSync");
  message << enabled << token;
  const auto serial = ++serial_;
  auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, serial] {
    const QDBusPendingReply<QString> reply = *call;
    call->deleteLater();
    if (serial != serial_) return;
    error_ = reply.isError() ? tr("Couldn’t confirm the change. Refresh to check the file.") : reply.value();
    read();
  });
  emit changed();
}

} // namespace HyprShelld
