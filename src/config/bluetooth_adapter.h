#pragma once

#include <QRegularExpression>
#include <QString>

namespace HyprShelld {

[[nodiscard]] inline bool isBluetoothAdapterAddress(const QString &address) {
  static const QRegularExpression pattern(
      QRegularExpression::anchoredPattern(QStringLiteral("(?:[0-9A-F]{2}:){5}[0-9A-F]{2}")));
  return address.size() == 17 && pattern.match(address).hasMatch();
}

[[nodiscard]] inline bool isBluetoothAdapterPreference(const QString &address) {
  return address.isEmpty() || isBluetoothAdapterAddress(address);
}

} // namespace HyprShelld
