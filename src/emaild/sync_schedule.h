#pragma once

#include "email_storage.h"
#include "application/sync_conditions.h"

namespace HyprShelld::Emaild {

// Elapsed milliseconds include suspend. Wall time is used only for display.
struct SyncSchedule final {
  EmailProfileBinding binding;
  SyncSettings settings;
  qint64 startedAt = 0;
  qint64 lastSyncUtcMs = 0;
  int newMessages = 0;
  int failures = 0;
  bool needsAttention = false;
  bool checking = false;

  [[nodiscard]] QString state(const SyncConditions &conditions, bool enabled) const;
  [[nodiscard]] bool eligible(const SyncConditions &conditions, bool enabled) const;
  [[nodiscard]] qint64 dueAt(const SyncConditions &conditions) const;
  bool resume = false;
  void continueSoon(qint64 now);
  void complete(qint64 now, qint64 utcMs, int arrivals, QStringView error);
};

} // namespace HyprShelld::Emaild
