#pragma once

#include "component/strict_json.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cmath>
#include <optional>

namespace HyprShelld {

struct LockLoginPosition final {
  QString anchor = QStringLiteral("center");
  int offsetX = 0;
  int offsetY = 0;
  friend bool operator==(const LockLoginPosition &, const LockLoginPosition &) = default;
};

struct LockLoginConfig final {
  LockLoginPosition clock{QStringLiteral("top-center"), 0, 24};
  LockLoginPosition avatar{QStringLiteral("center"), 0, -84};
  LockLoginPosition authentication{QStringLiteral("center"), 0, 28};
  LockLoginPosition controls{QStringLiteral("bottom-center"), 0, 0};
  double backgroundDim = 0.35;
  int backgroundBlur = 4;
  friend bool operator==(const LockLoginConfig &, const LockLoginConfig &) = default;
};

[[nodiscard]] inline bool isValidSharedTypographyName(const QString &name) {
  if (name.size() > 128 || name.trimmed() != name || QString::fromUtf8(name.toUtf8()) != name)
    return false;
  for (const auto c : name) {
    if (!c.isPrint() || QStringLiteral("$#{}\\").contains(c))
      return false;
  }
  return true;
}

[[nodiscard]] inline bool isValidLockLoginPosition(const LockLoginPosition &position) {
  static const QStringList anchors{QStringLiteral("top-left"), QStringLiteral("top-center"),
      QStringLiteral("top-right"), QStringLiteral("center-left"), QStringLiteral("center"),
      QStringLiteral("center-right"), QStringLiteral("bottom-left"), QStringLiteral("bottom-center"),
      QStringLiteral("bottom-right")};
  return anchors.contains(position.anchor) && position.offsetX >= -400 && position.offsetX <= 400 &&
      position.offsetY >= -400 && position.offsetY <= 400;
}

[[nodiscard]] inline bool isValidLockLoginConfig(const LockLoginConfig &config) {
  return isValidLockLoginPosition(config.clock) && isValidLockLoginPosition(config.avatar) &&
      isValidLockLoginPosition(config.authentication) && isValidLockLoginPosition(config.controls) &&
      std::isfinite(config.backgroundDim) &&
      config.backgroundDim >= 0 && config.backgroundDim <= 0.8 &&
      config.backgroundBlur >= 0 && config.backgroundBlur <= 8;
}

[[nodiscard]] inline QJsonObject lockLoginConfigToObject(const LockLoginConfig &config) {
  const auto position = [](const LockLoginPosition &value) -> QJsonObject {
    return {{QStringLiteral("anchor"), value.anchor}, {QStringLiteral("offsetX"), value.offsetX},
            {QStringLiteral("offsetY"), value.offsetY}};
  };
  return {{QStringLiteral("version"), 2}, {QStringLiteral("clock"), position(config.clock)},
          {QStringLiteral("avatar"), position(config.avatar)},
          {QStringLiteral("authentication"), position(config.authentication)},
          {QStringLiteral("controls"), position(config.controls)},
          {QStringLiteral("backgroundDim"), config.backgroundDim},
          {QStringLiteral("backgroundBlur"), config.backgroundBlur}};
}

[[nodiscard]] inline QString lockLoginConfigToJson(const LockLoginConfig &config) {
  return QString::fromUtf8(QJsonDocument(lockLoginConfigToObject(config)).toJson(QJsonDocument::Compact));
}

[[nodiscard]] inline std::optional<LockLoginConfig> lockLoginConfigFromJson(const QString &json,
                                                                          QString &error) {
  error = QStringLiteral("Choose valid Lock & Login positions and background settings");
  if (json.size() > 4096)
    return std::nullopt;
  const auto parsed = Components::parseStrictJsonObject(json.toUtf8(), {.maximumBytes = 4096, .maximumDepth = 3});
  if (!parsed)
    return std::nullopt;
  const auto object = *parsed.value;
  const auto hasKeys = [](const QJsonObject &value, QStringList keys) {
    keys.sort();
    return value.keys() == keys;
  };
  const auto version = object.value(QStringLiteral("version"));
  QStringList keys{QStringLiteral("version"), QStringLiteral("clock"), QStringLiteral("avatar"),
                   QStringLiteral("authentication"), QStringLiteral("backgroundDim"),
                   QStringLiteral("backgroundBlur")};
  if (version == QJsonValue(2)) keys.append(QStringLiteral("controls"));
  if ((version != QJsonValue(1) && version != QJsonValue(2)) || !hasKeys(object, keys))
    return std::nullopt;
  const auto integer = [](const QJsonValue &value, int minimum, int maximum, int &out) {
    if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < minimum ||
        value.toDouble() > maximum || std::trunc(value.toDouble()) != value.toDouble())
      return false;
    out = static_cast<int>(value.toDouble());
    return true;
  };
  const auto position = [&](const QJsonValue &value, LockLoginPosition &out) {
    if (!value.isObject()) return false;
    const auto fields = value.toObject();
    if (!hasKeys(fields, {QStringLiteral("anchor"), QStringLiteral("offsetX"), QStringLiteral("offsetY")}) ||
        !fields.value(QStringLiteral("anchor")).isString() ||
        !integer(fields.value(QStringLiteral("offsetX")), -400, 400, out.offsetX) ||
        !integer(fields.value(QStringLiteral("offsetY")), -400, 400, out.offsetY))
      return false;
    out.anchor = fields.value(QStringLiteral("anchor")).toString();
    return isValidLockLoginPosition(out);
  };
  LockLoginConfig result;
  if (!position(object.value(QStringLiteral("clock")), result.clock) ||
      !position(object.value(QStringLiteral("avatar")), result.avatar) ||
      !position(object.value(QStringLiteral("authentication")), result.authentication) ||
      (version == QJsonValue(2) && !position(object.value(QStringLiteral("controls")), result.controls)) ||
      !object.value(QStringLiteral("backgroundDim")).isDouble() ||
      !integer(object.value(QStringLiteral("backgroundBlur")), 0, 8, result.backgroundBlur))
    return std::nullopt;
  result.backgroundDim = object.value(QStringLiteral("backgroundDim")).toDouble();
  if (!isValidLockLoginConfig(result)) return std::nullopt;
  error.clear();
  return result;
}

} // namespace HyprShelld
