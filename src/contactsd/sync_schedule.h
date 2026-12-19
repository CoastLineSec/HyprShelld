#pragma once

#include "application/sync_conditions.h"
#include <QDateTime>
#include <QHash>

namespace HyprShelld::Contacts {

// One worker owns all transfers. Select the most overdue eligible book
// and let a manual refresh bypass background network and power preferences.
inline QString nextRefresh(const QVariantList &books,
                           const SyncConditions &device,
                           const QHash<QString, qint64> &retryAfter,
                           qint64 now) {
  if (!device.online || device.sleeping || device.lowBattery ||
      device.powerSaver)
    return {};
  QString selected;
  qint64 oldest = now;
  for (const auto &entry : books) {
    const auto book = entry.toMap();
    const auto key = book.value("key").toString();
    const auto minutes = book.value("intervalMinutes").toInt();
    if (key.isEmpty() || minutes <= 0 || book.value("paused").toBool() ||
        book.value("removed").toBool() ||
        book.value("reconnectRequired").toBool() ||
        book.value("conflicts").toInt() || retryAfter.value(key) > now ||
        ((device.metered || !device.meteringKnown) &&
         !book.value("allowMetered").toBool()) ||
        ((device.onBattery || !device.powerKnown) &&
         !book.value("allowBattery").toBool()))
      continue;
    const auto last = QDateTime::fromString(book.value("lastSync").toString(),
                                            Qt::ISODateWithMs);
    if (!last.isValid())
      continue;
    const auto due = last.toMSecsSinceEpoch() + 60000LL * minutes;
    if (due <= oldest) {
      oldest = due;
      selected = key;
    }
  }
  return selected;
}
} // namespace HyprShelld::Contacts
