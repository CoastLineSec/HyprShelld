#include "sync_schedule.h"

#include <algorithm>

namespace HyprShelld::Emaild {

QString SyncSchedule::state(const SyncConditions &conditions, bool enabled) const {
  if (!binding.backgroundEnabled || !settings.intervalMinutes)
    return QStringLiteral("manual");
  if (!enabled)
    return QStringLiteral("suspended");
  if (needsAttention)
    return QStringLiteral("needs-attention");
  if (conditions.sleeping)
    return QStringLiteral("sleeping");
  if (!conditions.online)
    return QStringLiteral("offline");
  if (!settings.allowMetered && !conditions.meteringKnown)
    return QStringLiteral("unknown-network");
  if (!settings.allowMetered && conditions.metered)
    return QStringLiteral("metered");
  if (conditions.lowBattery)
    return QStringLiteral("low-battery");
  if (conditions.powerSaver)
    return QStringLiteral("power-saver");
  if (conditions.onBattery && settings.pauseOnBattery)
    return QStringLiteral("battery");
  if (checking)
    return QStringLiteral("checking");
  return failures ? QStringLiteral("retrying") : QStringLiteral("scheduled");
}

bool SyncSchedule::eligible(const SyncConditions &conditions, bool enabled) const {
  const auto status = state(conditions, enabled);
  return status == u"scheduled" || status == u"retrying" || status == u"checking";
}

qint64 SyncSchedule::dueAt(const SyncConditions &conditions) const {
  // Let startup and any explicit refresh settle before the first check.
  if (resume || (!failures && !lastSyncUtcMs))
    return startedAt + 5000;
  const int minutes = failures ? std::min(60, 1 << (failures - 1)) : settings.intervalMinutes;
  const int delay = conditions.onBattery ? minutes * 2 : minutes;
  return startedAt + 60000LL * (failures ? std::min(delay, 60) : delay);
}

void SyncSchedule::continueSoon(qint64 now) {
  checking = false;
  startedAt = now;
  resume = true;
  failures = 0;
}

void SyncSchedule::complete(qint64 now, qint64 utcMs, int arrivals, QStringView error) {
  checking = false;
  startedAt = now;
  resume = false;
  needsAttention = error == u"authentication-rejected" || error == u"tls-error" ||
                   error == u"certificate-changed" || error == u"starttls-unavailable" ||
                   error == u"authentication-method-unavailable" || error == u"access-denied" ||
                   error == u"reauthorization-required" || error == u"credential-missing" ||
                   error == u"credential-invalid" || error == u"credential-authority-invalid" ||
                   error == u"binding-changed" || error == u"channel-peer-untrusted";
  if (!error.isEmpty()) {
    failures = std::min(7, failures + 1);
    return;
  }
  failures = 0;
  lastSyncUtcMs = utcMs;
  newMessages = arrivals;
}

} // namespace HyprShelld::Emaild
