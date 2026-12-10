#include "automatic_time_zone.h"

#include "geoclue_client.h"
#include "time_zone_resolver.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDateTime>

#include <algorithm>
#include <cmath>
#include <utility>

namespace HyprShelld {
namespace {

const QString service = QStringLiteral("org.freedesktop.timedate1");
const QString path = QStringLiteral("/org/freedesktop/timedate1");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString zoneProperty = QStringLiteral("Timezone");
constexpr qint64 maximumAgeMs = 15 * 60 * 1000;
constexpr double maximumAccuracyMeters = 20000;

} // namespace

AutomaticTimeZone::AutomaticTimeZone(GeoClueClient &location, QDBusConnection systemBus,
                                     QObject *parent)
    : QObject(parent), location_(location), bus_(std::move(systemBus)) {
  expiry_.setSingleShot(true);
  connect(&expiry_, &QTimer::timeout, this, [this] {
    if (enabled_ && location_.available() && !fresh())
      location_.refreshLocation();
    evaluate();
  });
  connect(&location_, &GeoClueClient::changed, this, &AutomaticTimeZone::evaluate);
  bus_.connect(service, path, propertiesInterface, QStringLiteral("PropertiesChanged"),
               this, SLOT(systemZoneChanged(QString,QVariantMap,QStringList)));
  auto *watcher = new QDBusServiceWatcher(
      service, bus_, QDBusServiceWatcher::WatchForRegistration, this);
  connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
    if (snapshot_.value("status") == "failed" && !candidate_.isEmpty())
      checkSystemZone(false);
  });
  publish(QStringLiteral("off"), false);
}

void AutomaticTimeZone::setEnabled(bool enabled) {
  if (enabled_ == enabled)
    return;
  enabled_ = enabled;
  lastConsidered_.clear();
  evaluate();
}

void AutomaticTimeZone::retry() {
  if (!enabled_ || applying_)
    return;
  if (candidate_.isEmpty() || !fresh()) {
    location_.refreshLocation();
    evaluate();
  } else {
    checkSystemZone(true);
  }
}

bool AutomaticTimeZone::fresh() const {
  const auto age = QDateTime::currentMSecsSinceEpoch() - location_.timestampMs();
  return location_.available() && location_.timestampMs() > 0 &&
         age >= -30000 && age < maximumAgeMs;
}

QVariantMap AutomaticTimeZone::snapshot() {
  if (snapshot_.value("hasLocation").toBool() && !fresh())
    evaluate();
  return snapshot_;
}

void AutomaticTimeZone::publish(const QString &status, bool hasLocation) {
  const bool resolved = status == "current" || status == "confirmation-required";
  QVariantMap next{{"enabled", enabled_}, {"status", status},
                   {"zone", resolved ? candidate_ : QString{}}, {"hasLocation", hasLocation}};
  if (hasLocation) {
    // Keep precise fixes in the shared GeoClue client. The map only needs
    // city-scale coordinates, queried explicitly rather than broadcast.
    next.insert("latitude", std::round(location_.latitude() * 10) / 10);
    next.insert("longitude", std::round(location_.longitude() * 10) / 10);
  }
  if (snapshot_ == next)
    return;
  snapshot_ = std::move(next);
  emit changed();
}

void AutomaticTimeZone::clearFix(const QString &status) {
  ++check_;
  candidate_.clear();
  publish(status, false);
}

void AutomaticTimeZone::evaluate() {
  expiry_.stop();
  if (!enabled_)
    return clearFix(QStringLiteral("off"));
  if (!location_.available()) {
    const auto status = location_.status();
    if (status == "permission-denied")
      return clearFix(QStringLiteral("denied"));
    return clearFix(status == "locating" || status == "idle"
                        ? QStringLiteral("locating") : QStringLiteral("unavailable"));
  }
  if (!fresh()) {
    // Older providers may refresh the current object without announcing a
    // different path. Poll only while stale and never re-date a cached fix.
    expiry_.start(60000);
    return clearFix(QStringLiteral("stale"));
  }
  if (location_.accuracyMeters() <= 0 || location_.accuracyMeters() > maximumAccuracyMeters)
    return clearFix(QStringLiteral("inaccurate"));

  const auto age = QDateTime::currentMSecsSinceEpoch() - location_.timestampMs();
  expiry_.start(static_cast<int>(std::clamp<qint64>(maximumAgeMs - age, 1, 60000)));
  const auto zone = resolveTimeZone(location_.latitude(), location_.longitude(),
                                    location_.accuracyMeters());
  if (zone.isEmpty()) {
    ++check_;
    candidate_.clear();
    return publish(QStringLiteral("ambiguous"), true);
  }
  if (zone == candidate_)
    return publish(snapshot_.value("status").toString(), true);

  candidate_ = zone;
  if (applying_)
    return publish(QStringLiteral("applying"), true);
  checkSystemZone(zone != lastConsidered_);
}

void AutomaticTimeZone::systemZoneChanged(const QString &interface,
                                          const QVariantMap &properties,
                                          const QStringList &invalidated) {
  if (interface == service && !candidate_.isEmpty() && !applying_ &&
      (properties.contains(zoneProperty) || invalidated.contains(zoneProperty))) {
    // Never fight a deliberate change made by another session. Only a new
    // detected zone or an explicit retry can initiate another write.
    checkSystemZone(false);
  }
}

void AutomaticTimeZone::checkSystemZone(bool mayApply) {
  const auto serial = ++check_;
  publish(QStringLiteral("checking"), true);
  auto request = QDBusMessage::createMethodCall(service, path, propertiesInterface,
                                                 QStringLiteral("Get"));
  request.setArguments({service, zoneProperty});
  auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(request, 5000), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, serial, mayApply] {
    const QDBusPendingReply<QDBusVariant> reply = *watcher;
    watcher->deleteLater();
    if (serial != check_)
      return;
    if (!fresh())
      return evaluate();
    if (reply.isError() || reply.value().variant().metaType().id() != QMetaType::QString ||
        reply.value().variant().toString().isEmpty())
      return publish(QStringLiteral("failed"), true);
    lastConsidered_ = candidate_;
    if (reply.value().variant().toString() == candidate_)
      return publish(QStringLiteral("current"), true);
    if (mayApply)
      return apply();
    publish(QStringLiteral("confirmation-required"), true);
  });
}

void AutomaticTimeZone::apply() {
  applying_ = true;
  publish(QStringLiteral("applying"), true);
  auto request = QDBusMessage::createMethodCall(service, path, service,
                                                 QStringLiteral("SetTimezone"));
  request.setArguments({candidate_, false});
  request.setInteractiveAuthorizationAllowed(false);
  auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(request, 10000), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, target = candidate_] {
    watcher->deleteLater();
    applying_ = false;
    if (candidate_.isEmpty() || !fresh())
      return evaluate();
    // A successful reply does not prove the current zone, and a timeout
    // does not prove the write failed. Confirm both outcomes by reading back.
    checkSystemZone(candidate_ != target && candidate_ != lastConsidered_);
  });
}

} // namespace HyprShelld
