#pragma once

#include "color/color_core.h"
#include "config/wallpaper_config.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <optional>

namespace HyprShelld {

struct ColorConfig final {
  struct Custom final {
    QString light = QStringLiteral("#394fb3");
    QString dark = QStringLiteral("#91a4ff");
    friend bool operator==(const Custom &, const Custom &) = default;
  };
  struct Wallpaper final {
    QString source = QStringLiteral("default");
    QString connector;
    QString lightPath;
    QString darkPath;
    friend bool operator==(const Wallpaper &, const Wallpaper &) = default;
  };

  QString source = QStringLiteral("preset");
  QString preset = QStringLiteral("hsd");
  Custom custom;
  Wallpaper wallpaper;
  Colors::Palette lightOverrides;
  Colors::Palette darkOverrides;
  friend bool operator==(const ColorConfig &, const ColorConfig &) = default;
};

namespace ColorSettings {
inline constexpr qsizetype maximumJsonBytes = 64 * 1024;
inline constexpr qsizetype maximumRecentColors = 5;

inline std::optional<QJsonObject> parseObject(const QString &json,
                                             const qsizetype maximumBytes) {
  if (json.size() > maximumBytes)
    return std::nullopt;
  const auto bytes = json.toUtf8();
  if (QString::fromUtf8(bytes) != json)
    return std::nullopt;
  const auto parsed = Components::parseStrictJsonObject(
      bytes, {.maximumBytes = maximumBytes, .maximumDepth = 6});
  return parsed ? std::optional<QJsonObject>(*parsed.value) : std::nullopt;
}

inline bool validOverrides(const Colors::Palette &values) {
  for (auto it = values.cbegin(); it != values.cend(); ++it) {
    const auto *definition = Colors::role(it.key());
    if (!definition || !Colors::isValid(it.value()) ||
        (!definition->alphaAllowed && it->alpha != 1.0))
      return false;
  }
  return true;
}

inline std::optional<Colors::Palette> parseOverrides(const QJsonObject &object) {
  Colors::Palette result;
  for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
    const auto *definition = Colors::role(it.key());
    if (!definition || !it->isObject())
      return std::nullopt;
    const auto value = Colors::colorFromJson(it->toObject(), definition->alphaAllowed);
    if (!value)
      return std::nullopt;
    result.insert(it.key(), *value);
  }
  return result;
}

inline QJsonObject overridesToObject(const Colors::Palette &values) {
  QJsonObject result;
  for (auto it = values.cbegin(); it != values.cend(); ++it)
    result.insert(it.key(), Colors::colorToJson(it.value()));
  return result;
}
} // namespace ColorSettings

inline bool isValidColorConfig(const ColorConfig &config) {
  if ((config.source != QStringLiteral("preset") &&
       config.source != QStringLiteral("custom") &&
       config.source != QStringLiteral("wallpaper")) ||
      !Colors::isPreset(config.preset) || !Colors::parseHex(config.custom.light) ||
      !Colors::parseHex(config.custom.dark) ||
      !ColorSettings::validOverrides(config.lightOverrides) ||
      !ColorSettings::validOverrides(config.darkOverrides))
    return false;
  const auto &wallpaper = config.wallpaper;
  if ((wallpaper.source != QStringLiteral("default") &&
       wallpaper.source != QStringLiteral("connector") &&
       wallpaper.source != QStringLiteral("images")) ||
      (!wallpaper.connector.isEmpty() &&
       !WallpaperSettings::isValidConnector(wallpaper.connector)) ||
      !WallpaperSettings::isValidPath(wallpaper.lightPath, true) ||
      !WallpaperSettings::isValidPath(wallpaper.darkPath, true))
    return false;
  if (config.source == QStringLiteral("wallpaper")) {
    if (wallpaper.source == QStringLiteral("connector") && wallpaper.connector.isEmpty())
      return false;
    if (wallpaper.source == QStringLiteral("images") &&
        (wallpaper.lightPath.isEmpty() || wallpaper.darkPath.isEmpty()))
      return false;
  }
  return true;
}

inline QJsonObject colorConfigToObject(const ColorConfig &config) {
  return {{QStringLiteral("source"), config.source},
          {QStringLiteral("preset"), config.preset},
          {QStringLiteral("custom"), QJsonObject{
              {QStringLiteral("light"), config.custom.light.toLower()},
              {QStringLiteral("dark"), config.custom.dark.toLower()}}},
          {QStringLiteral("wallpaper"), QJsonObject{
              {QStringLiteral("source"), config.wallpaper.source},
              {QStringLiteral("connector"), config.wallpaper.connector},
              {QStringLiteral("lightPath"), config.wallpaper.lightPath},
              {QStringLiteral("darkPath"), config.wallpaper.darkPath}}},
          {QStringLiteral("overrides"), QJsonObject{
              {QStringLiteral("light"), ColorSettings::overridesToObject(config.lightOverrides)},
              {QStringLiteral("dark"), ColorSettings::overridesToObject(config.darkOverrides)}}}};
}

inline QString colorConfigToJson(const ColorConfig &config) {
  return QString::fromUtf8(QJsonDocument(colorConfigToObject(config))
                               .toJson(QJsonDocument::Compact));
}

inline std::optional<ColorConfig> colorConfigFromJson(const QString &json,
                                                     QString &error) {
  error = QStringLiteral("Color settings must contain valid sources, paired opaque "
                         "seeds and supported role values without duplicate or unknown fields");
  const auto parsed = ColorSettings::parseObject(json, ColorSettings::maximumJsonBytes);
  if (!parsed)
    return std::nullopt;
  const auto &object = *parsed;
  if (object.size() != 5 || !object.value(QStringLiteral("source")).isString() ||
      !object.value(QStringLiteral("preset")).isString() ||
      !object.value(QStringLiteral("custom")).isObject() ||
      !object.value(QStringLiteral("wallpaper")).isObject() ||
      !object.value(QStringLiteral("overrides")).isObject())
    return std::nullopt;
  const auto custom = object.value(QStringLiteral("custom")).toObject();
  const auto wallpaper = object.value(QStringLiteral("wallpaper")).toObject();
  const auto overrides = object.value(QStringLiteral("overrides")).toObject();
  if (custom.size() != 2 || !custom.value(QStringLiteral("light")).isString() ||
      !custom.value(QStringLiteral("dark")).isString() || wallpaper.size() != 4 ||
      !wallpaper.value(QStringLiteral("source")).isString() ||
      !wallpaper.value(QStringLiteral("connector")).isString() ||
      !wallpaper.value(QStringLiteral("lightPath")).isString() ||
      !wallpaper.value(QStringLiteral("darkPath")).isString() || overrides.size() != 2 ||
      !overrides.value(QStringLiteral("light")).isObject() ||
      !overrides.value(QStringLiteral("dark")).isObject())
    return std::nullopt;
  const auto light = ColorSettings::parseOverrides(overrides.value(QStringLiteral("light")).toObject());
  const auto dark = ColorSettings::parseOverrides(overrides.value(QStringLiteral("dark")).toObject());
  if (!light || !dark)
    return std::nullopt;
  ColorConfig config{.source = object.value(QStringLiteral("source")).toString(),
                     .preset = object.value(QStringLiteral("preset")).toString(),
                     .custom = {custom.value(QStringLiteral("light")).toString().toLower(),
                                custom.value(QStringLiteral("dark")).toString().toLower()},
                     .wallpaper = {wallpaper.value(QStringLiteral("source")).toString(),
                                   wallpaper.value(QStringLiteral("connector")).toString(),
                                   wallpaper.value(QStringLiteral("lightPath")).toString(),
                                   wallpaper.value(QStringLiteral("darkPath")).toString()},
                     .lightOverrides = *light, .darkOverrides = *dark};
  if (!isValidColorConfig(config))
    return std::nullopt;
  error.clear();
  return config;
}

inline std::optional<Colors::Rgba> colorValueFromJson(const QString &json,
                                                    QString &error) {
  error = QStringLiteral("A color must contain exactly rgb:#RRGGBB and opacity from 0 to 1");
  const auto object = ColorSettings::parseObject(json, 256);
  const auto value = object ? Colors::colorFromJson(*object) : std::nullopt;
  if (value)
    error.clear();
  return value;
}

using RecentColors = QVector<Colors::Rgba>;

inline QJsonArray recentColorsToArray(const RecentColors &values) {
  QJsonArray result;
  for (const auto &value : values)
    result.append(Colors::colorToJson(value));
  return result;
}

inline QString recentColorsToJson(const RecentColors &values) {
  return QString::fromUtf8(QJsonDocument(recentColorsToArray(values))
                               .toJson(QJsonDocument::Compact));
}

inline bool isValidRecentColors(const RecentColors &values) {
  if (values.size() > ColorSettings::maximumRecentColors)
    return false;
  QSet<QByteArray> seen;
  for (const auto &value : values) {
    const auto encoded = QJsonDocument(Colors::colorToJson(value)).toJson(QJsonDocument::Compact);
    if (!Colors::isValid(value) || seen.contains(encoded))
      return false;
    seen.insert(encoded);
  }
  return true;
}

inline std::optional<RecentColors> recentColorsFromJson(const QString &json,
                                                       QString &error) {
  error = QStringLiteral("Recent colors must contain at most five unique valid color values");
  if (json.size() > 2048)
    return std::nullopt;
  const auto object = ColorSettings::parseObject(QStringLiteral("{\"values\":") + json + u'}', 2080);
  if (!object || object->size() != 1 || !object->value(QStringLiteral("values")).isArray())
    return std::nullopt;
  RecentColors values;
  const auto array = object->value(QStringLiteral("values")).toArray();
  if (array.size() > ColorSettings::maximumRecentColors)
    return std::nullopt;
  for (const auto &entry : array) {
    if (!entry.isObject())
      return std::nullopt;
    const auto value = Colors::colorFromJson(entry.toObject());
    if (!value)
      return std::nullopt;
    values.append(*value);
  }
  if (!isValidRecentColors(values))
    return std::nullopt;
  error.clear();
  return values;
}

inline RecentColors withRecentColor(const RecentColors &previous,
                                     const Colors::Rgba &value) {
  RecentColors values;
  values.append(value);
  const auto encoded = Colors::colorToJson(value);
  for (const auto &old : previous) {
    if (Colors::colorToJson(old) != encoded)
      values.append(old);
    if (values.size() == ColorSettings::maximumRecentColors)
      break;
  }
  return values;
}

} // namespace HyprShelld
