#pragma once

#include "component/strict_json.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cmath>
#include <optional>

namespace HyprShelld {

struct IdleLockConfig final {
  bool enabled = false;
  int timeoutMinutes = 5;
  bool lockBeforeSleep = true;
  friend bool operator==(const IdleLockConfig &, const IdleLockConfig &) = default;
};

[[nodiscard]] inline bool isValidIdleLockConfig(const IdleLockConfig &config) {
  return config.timeoutMinutes >= 1 && config.timeoutMinutes <= 1440;
}

[[nodiscard]] inline QJsonObject idleLockConfigToObject(const IdleLockConfig &config) {
  return {{QStringLiteral("version"), 1}, {QStringLiteral("enabled"), config.enabled},
          {QStringLiteral("timeoutMinutes"), config.timeoutMinutes},
          {QStringLiteral("lockBeforeSleep"), config.lockBeforeSleep}};
}

[[nodiscard]] inline QString idleLockConfigToJson(const IdleLockConfig &config) {
  return QString::fromUtf8(QJsonDocument(idleLockConfigToObject(config)).toJson(QJsonDocument::Compact));
}

[[nodiscard]] inline std::optional<IdleLockConfig> idleLockConfigFromJson(const QString &json,
                                                                        QString &error) {
  error = QStringLiteral("Choose automatic locking settings and a timeout from 1 to 1440 minutes");
  if (json.size() > 1024) return std::nullopt;
  const auto parsed = Components::parseStrictJsonObject(json.toUtf8(), {.maximumBytes = 1024, .maximumDepth = 2});
  if (!parsed) return std::nullopt;
  const auto &object = *parsed.value;
  const auto timeout = object.value(QStringLiteral("timeoutMinutes"));
  if (object.keys() != QStringList{QStringLiteral("enabled"), QStringLiteral("lockBeforeSleep"),
                                  QStringLiteral("timeoutMinutes"), QStringLiteral("version")} ||
      object.value(QStringLiteral("version")) != QJsonValue(1) ||
      !object.value(QStringLiteral("enabled")).isBool() ||
      !object.value(QStringLiteral("lockBeforeSleep")).isBool() || !timeout.isDouble() ||
      !std::isfinite(timeout.toDouble()) || std::trunc(timeout.toDouble()) != timeout.toDouble() ||
      timeout.toDouble() < 1 || timeout.toDouble() > 1440)
    return std::nullopt;
  error.clear();
  return IdleLockConfig{.enabled = object.value(QStringLiteral("enabled")).toBool(),
                        .timeoutMinutes = static_cast<int>(timeout.toDouble()),
                        .lockBeforeSleep = object.value(QStringLiteral("lockBeforeSleep")).toBool()};
}

} // namespace HyprShelld
