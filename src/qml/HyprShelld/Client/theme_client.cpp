#include "theme_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Theme1");
const QString path = QStringLiteral("/org/hyprshelld/Theme1");

QDBusMessage request(const QString &destination, const QString &method) {
  auto message = QDBusMessage::createMethodCall(destination, path, service, method);
  message.setAutoStartService(false);
  return message;
}
} // namespace

ThemeClient::ThemeClient(QObject *parent)
    : QObject(parent), bus_(QDBusConnection::sessionBus()) {
  bus_.connect(service, path, service, QStringLiteral("StatusChanged"), this,
               SLOT(invalidate()));
  auto *watcher = new QDBusServiceWatcher(
      service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          &ThemeClient::reset);
}

void ThemeClient::setActive(bool active) {
  if (active_ == active)
    return;
  active_ = active;
  reset();
}

void ThemeClient::reset() {
  ++generation_;
  busy_ = false;
  status_.clear();
  owner_.clear();
  error_.clear();
  if (active_)
    read();
  emit changed();
}

void ThemeClient::invalidate() {
  if (!active_)
    return;
  if (busy_) {
    invalidated_ = true;
    return;
  }
  read();
  emit changed();
}

void ThemeClient::refresh() {
  if (!active_ || busy_)
    return;
  error_.clear();
  invalidate();
}

void ThemeClient::read() {
  busy_ = true;
  invalidated_ = false;
  const auto generation = generation_;
  if (owner_.isEmpty()) {
    // Method replies may lack sender metadata. Resolve once per owner lifetime,
    // then send both status and recovery requests to that exact process.
    auto resolve = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    resolve << service;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(resolve, 3000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
      const QDBusPendingReply<QString> reply = *call;
      call->deleteLater();
      if (generation != generation_)
        return;
      if (reply.isError() || reply.value().isEmpty()) {
        busy_ = false;
        emit changed();
        return;
      }
      owner_ = reply.value();
      read();
    });
    return;
  }
  auto *call = new QDBusPendingCallWatcher(
      bus_.asyncCall(request(owner_, QStringLiteral("GetStatus")), 3000), this);
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
    const QDBusPendingReply<QVariantMap> reply = *call;
    call->deleteLater();
    if (generation != generation_)
      return;
    if (invalidated_) {
      read();
      return;
    }
    busy_ = false;
    status_ = reply.isError() ? QVariantMap{} : reply.value();
    emit changed();
  });
}

void ThemeClient::restore() {
  if (status_.value("canRestore").toBool() && !status_.value("enabled").toBool())
    requestChange(QStringLiteral("Restore"));
}

void ThemeClient::retry() {
  if (status_.value("canRetry").toBool() && status_.value("enabled").toBool())
    requestChange(QStringLiteral("Retry"));
}

void ThemeClient::requestChange(const QString &method) {
  if (!active_ || busy_ || owner_.isEmpty())
    return;
  busy_ = true;
  error_.clear();
  // A replacement provider must supply its own recovery options first.
  const auto generation = generation_;
  auto *call = new QDBusPendingCallWatcher(
      bus_.asyncCall(request(owner_, method), 5000), this);
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
    const QDBusPendingReply<> reply = *call;
    call->deleteLater();
    if (generation != generation_)
      return;
    if (reply.isError())
      error_ = tr("Couldn’t confirm the change. Check the desktop preference.");
    read();
  });
  emit changed();
}

} // namespace HyprShelld
