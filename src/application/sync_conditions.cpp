#include "sync_conditions.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

namespace HyprShelld {
namespace {

const QString nm = QStringLiteral("org.freedesktop.NetworkManager");
const QString networkd = QStringLiteral("org.freedesktop.network1");
const QString power = QStringLiteral("org.freedesktop.UPower");
const QString profiles = QStringLiteral("org.freedesktop.UPower.PowerProfiles");
const QString legacy = QStringLiteral("net.hadess.PowerProfiles");
const QString login = QStringLiteral("org.freedesktop.login1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

uint unsignedValue(const QVariant &value) {
  return value.metaType().id() == QMetaType::UInt ? value.toUInt() : 0;
}

bool enabled(const QVariant &value) {
  return value.metaType().id() == QMetaType::Bool && value.toBool();
}

} // namespace

SyncConditionsMonitor::SyncConditionsMonitor(QDBusConnection bus, QObject *parent)
    : QObject(parent), bus_(std::move(bus)), sources_{{
          {nm, "/org/freedesktop/NetworkManager", nm,
           {"State", "Connectivity", "Metered", "PrimaryConnection"}},
          {networkd, "/org/freedesktop/network1", networkd + ".Manager",
           {"OperationalState", "OnlineState"}},
          {power, "/org/freedesktop/UPower", power, {"OnBattery"}},
          {power, "/org/freedesktop/UPower/devices/DisplayDevice", power + ".Device",
           {"IsPresent", "Type", "State", "Percentage", "WarningLevel"}},
          {profiles, "/org/freedesktop/UPower/PowerProfiles", profiles, {"ActiveProfile"}},
          {legacy, "/net/hadess/PowerProfiles", legacy, {"ActiveProfile"}},
          {login, "/org/freedesktop/login1", login + ".Manager", {"PreparingForSleep"}},
      }} {}

void SyncConditionsMonitor::start() {
  if (started_ || !bus_.isConnected())
    return;
  started_ = true;
  watcher_.setConnection(bus_);
  watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
  connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &service, const QString &, const QString &owner) {
    for (auto &source : sources_)
      if (source.service == service)
        setOwner(source, owner);
    publish();
  });
  bus_.connect(login, sources_[Login].path, sources_[Login].interface, "PrepareForSleep",
               this, SLOT(prepareForSleep(bool,QDBusMessage)));
  for (auto &source : sources_) {
    watcher_.addWatchedService(source.service);
    bus_.connect(source.service, source.path, properties, "PropertiesChanged", {source.interface},
                 "sa{sv}as", this, SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    lookup(source);
  }
}

void SyncConditionsMonitor::lookup(Endpoint &source) {
  auto call = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                              "org.freedesktop.DBus", "GetNameOwner");
  call << source.service;
  const auto generation = ++source.generation;
  auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this, [this, &source, generation, watch] {
    watch->deleteLater();
    if (generation != source.generation)
      return;
    const QDBusPendingReply<QString> reply = *watch;
    setOwner(source, reply.isError() ? QString{} : reply.value());
    publish();
  });
}

void SyncConditionsMonitor::setOwner(Endpoint &source, const QString &owner) {
  ++source.generation;
  source.owner = owner;
  source.values.clear();
  source.settled = owner.isEmpty();
  source.pending = source.dirty = false;
  source.retrySeconds = 5;
  if (!owner.isEmpty())
    read(source);
}

void SyncConditionsMonitor::read(Endpoint &source) {
  if (source.pending) {
    source.dirty = true;
    return;
  }
  source.pending = true;
  const auto generation = ++source.generation;
  auto call = QDBusMessage::createMethodCall(source.owner, source.path, properties, "GetAll");
  call.setAutoStartService(false);
  call << source.interface;
  auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
  connect(watch, &QDBusPendingCallWatcher::finished, this, [this, &source, generation, watch] {
    watch->deleteLater();
    if (generation != source.generation)
      return;
    source.pending = false;
    if (std::exchange(source.dirty, false)) {
      // A property changed while this read was pending. Never apply the older snapshot.
      read(source);
      return;
    }
    const QDBusPendingReply<QVariantMap> reply = *watch;
    source.settled = true;
    source.values.clear();
    if (!reply.isError()) {
      source.retrySeconds = 5;
      const auto values = reply.value();
      for (const auto &field : source.fields)
        if (values.contains(field))
          source.values.insert(field, values.value(field));
    } else {
      // A daemon may acquire its bus name before it exports its objects.
      QTimer::singleShot(source.retrySeconds * 1000, this, [this, &source, generation] {
        if (source.generation == generation)
          read(source);
      });
      source.retrySeconds = std::min(source.retrySeconds * 2, 300);
    }
    publish();
  });
}

void SyncConditionsMonitor::propertiesChanged(const QString &interface, const QVariantMap &values,
                                             const QStringList &invalidated, const QDBusMessage &message) {
  for (auto &source : sources_) {
    if (source.interface != interface || source.path != message.path() || source.owner != message.service())
      continue;
    // NetworkManager may announce a new default route separately from its cost.
    // Never carry an unmetered decision across that transition.
    const bool changedRoute = &source == &sources_[NetworkManager] &&
        (values.contains("PrimaryConnection") || invalidated.contains("PrimaryConnection") ||
         (unsignedValue(source.values.value("State")) != 70 && unsignedValue(values.value("State")) == 70));
    bool invalid = false;
    bool changed = false;
    for (const auto &field : source.fields) {
      if (invalidated.contains(field)) {
        source.values.remove(field);
        invalid = true;
      } else if (values.contains(field)) {
        source.values.insert(field, values.value(field));
        changed = true;
      }
    }
    if (changedRoute && !values.contains("Metered")) {
      source.values.remove("Metered");
      source.settled = false;
      invalid = true;
    }
    if (invalid || (changed && source.pending))
      read(source);
    if (invalid || changed)
      publish();
    return;
  }
}

void SyncConditionsMonitor::prepareForSleep(bool sleeping, const QDBusMessage &message) {
  auto &manager = sources_[Login];
  if (message.service() != manager.owner)
    return;
  ++manager.generation;
  manager.pending = manager.dirty = false;
  manager.settled = true;
  manager.values.insert("PreparingForSleep", sleeping);
  if (!sleeping) {
    // A laptop can wake onto a different, metered network. Wait for fresh state.
    for (auto &source : sources_)
      if (&source != &manager && !source.owner.isEmpty())
        setOwner(source, source.owner);
  }
  publish();
}

void SyncConditionsMonitor::publish() {
  SyncConditions next;
  next.sleeping = enabled(sources_[Login].values.value("PreparingForSleep"));
  if (std::ranges::all_of(sources_, &Endpoint::settled)) {
    const auto &manager = sources_[NetworkManager];
    if (!manager.owner.isEmpty()) {
      const auto connectivity = unsignedValue(manager.values.value("Connectivity"));
      // NM_STATE_CONNECTED_GLOBAL. A disabled connectivity check reports unknown.
      next.online = unsignedValue(manager.values.value("State")) == 70 &&
                    (connectivity == 0 || connectivity == 4);
      const auto metered = unsignedValue(manager.values.value("Metered"));
      next.meteringKnown = metered >= 1 && metered <= 4;
      next.metered = metered == 1 || metered == 3; // YES or GUESS_YES
    } else {
      const auto &state = sources_[Networkd].values;
      next.online = state.value("OperationalState").toString() == u"routable" &&
                    state.value("OnlineState").toString() != u"offline";
    }

    const auto &display = sources_[Display].values;
    const auto kind = unsignedValue(display.value("Type"));
    const bool present = enabled(display.value("IsPresent")) && (kind == 2 || kind == 3);
    const auto &battery = sources_[Power].values;
    const auto state = unsignedValue(display.value("State"));
    next.powerKnown = battery.value("OnBattery").typeId() == QMetaType::Bool ||
                      (present && state > 0 && state <= 6);
    next.onBattery = battery.contains("OnBattery") ? enabled(battery.value("OnBattery"))
        : present && (state == 2 || state == 3 || state == 6);
    const auto charge = display.value("Percentage");
    const auto level = charge.toDouble();
    const auto warning = unsignedValue(display.value("WarningLevel"));
    next.lowBattery = next.onBattery && present &&
                      ((warning >= 3 && warning <= 5) ||
                       (charge.metaType().id() == QMetaType::Double && std::isfinite(level) &&
                        level >= 0 && level <= 20));
    const auto &profile = sources_[Profiles].owner.isEmpty() ? sources_[LegacyProfiles] : sources_[Profiles];
    next.powerSaver = profile.values.value("ActiveProfile").toString() == u"power-saver";
  }
  if (next != conditions_) {
    conditions_ = next;
    emit changed();
  }
}

} // namespace HyprShelld
