#pragma once

#include "component/strict_json.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QString>

#include <optional>

namespace HyprShelld {

struct WallpaperAssignment final {
  QString path;
  QString fit = QStringLiteral("cover");
  QString mode = QStringLiteral("static");
  QString lightPath;
  QString darkPath;

  friend bool operator==(const WallpaperAssignment &,
                         const WallpaperAssignment &) = default;
};

struct WallpaperConfig final {
  bool enabled = false;
  WallpaperAssignment defaultAssignment;
  QMap<QString, WallpaperAssignment> outputs;

  friend bool operator==(const WallpaperConfig &,
                         const WallpaperConfig &) = default;
};

namespace WallpaperSettings {
inline constexpr qsizetype maximumOutputs = 32;
inline constexpr qsizetype maximumPathBytes = 4096;
// Thirty-three assignments can each retain three 4096-byte paths. JSON may
// double those bytes when escaping quotes and backslashes.
inline constexpr qsizetype maximumJsonBytes = 1024 * 1024;

inline bool isValidPath(const QString &path, const bool allowEmpty) {
  if (path.isEmpty()) {
    return allowEmpty;
  }
  if (!QDir::isAbsolutePath(path) || path.size() > maximumPathBytes ||
      path.toUtf8().size() > maximumPathBytes) {
    return false;
  }
  for (qsizetype index = 0; index < path.size(); ++index) {
    const auto character = path.at(index);
    if (character.isNull() || character.category() == QChar::Other_Control) {
      return false;
    }
    if (character.isHighSurrogate()) {
      if (++index == path.size() || !path.at(index).isLowSurrogate()) {
        return false;
      }
    } else if (character.isLowSurrogate()) {
      return false;
    }
  }
  return true;
}

inline bool isValidAssignment(const WallpaperAssignment &assignment,
                              const bool allowEmpty) {
  const auto single = assignment.mode == QStringLiteral("static");
  const auto paired = assignment.mode == QStringLiteral("appearance");
  return (single || paired) &&
         isValidPath(assignment.path, allowEmpty || !single) &&
         isValidPath(assignment.lightPath, allowEmpty || !paired) &&
         isValidPath(assignment.darkPath, allowEmpty || !paired) &&
         (assignment.fit == QStringLiteral("cover") ||
          assignment.fit == QStringLiteral("contain") ||
          assignment.fit == QStringLiteral("tile"));
}

inline bool isValidConnector(const QString &connector) {
  static const QRegularExpression pattern(
      QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_.-]{0,127}\\z"));
  return pattern.match(connector).hasMatch();
}

inline QJsonObject assignmentToObject(const WallpaperAssignment &assignment) {
  return {{QStringLiteral("path"), assignment.path},
          {QStringLiteral("fit"), assignment.fit},
          {QStringLiteral("mode"), assignment.mode},
          {QStringLiteral("lightPath"), assignment.lightPath},
          {QStringLiteral("darkPath"), assignment.darkPath}};
}
} // namespace WallpaperSettings

// Appearance is resolved by Config1, never independently from this model.
// An unavailable/invalid appearance leaves a paired assignment unresolved.
inline QString wallpaperPathForAppearance(const WallpaperAssignment &assignment,
                                          const QString &appearance) {
  if (assignment.mode == QStringLiteral("static")) {
    return assignment.path;
  }
  if (assignment.mode == QStringLiteral("appearance")) {
    if (appearance == QStringLiteral("light")) {
      return assignment.lightPath;
    }
    if (appearance == QStringLiteral("dark")) {
      return assignment.darkPath;
    }
  }
  return {};
}

inline QJsonObject wallpaperConfigToObject(const WallpaperConfig &config) {
  QJsonObject outputs;
  for (auto it = config.outputs.cbegin(); it != config.outputs.cend(); ++it) {
    outputs.insert(it.key(), WallpaperSettings::assignmentToObject(it.value()));
  }
  return {{QStringLiteral("enabled"), config.enabled},
          {QStringLiteral("default"),
           WallpaperSettings::assignmentToObject(config.defaultAssignment)},
          {QStringLiteral("outputs"), outputs}};
}

inline QString wallpaperConfigToJson(const WallpaperConfig &config) {
  return QString::fromUtf8(QJsonDocument(wallpaperConfigToObject(config))
                               .toJson(QJsonDocument::Compact));
}

// These checks deliberately do not touch the filesystem. Offline images remain
// editable, and disabling management never depends on a file still existing.
inline bool isValidWallpaperConfig(const WallpaperConfig &config) {
  if (config.outputs.size() > WallpaperSettings::maximumOutputs ||
      !WallpaperSettings::isValidAssignment(config.defaultAssignment,
                                            !config.enabled)) {
    return false;
  }
  for (auto it = config.outputs.cbegin(); it != config.outputs.cend(); ++it) {
    if (!WallpaperSettings::isValidConnector(it.key()) ||
        !WallpaperSettings::isValidAssignment(it.value(), false)) {
      return false;
    }
  }
  return wallpaperConfigToJson(config).toUtf8().size() <=
         WallpaperSettings::maximumJsonBytes;
}

inline std::optional<WallpaperConfig>
wallpaperConfigFromJson(const QString &json, QString &error) {
  error.clear();
  if (json.size() > WallpaperSettings::maximumJsonBytes) {
    error = QStringLiteral("Wallpaper settings exceed the size limit");
    return std::nullopt;
  }
  const auto bytes = json.toUtf8();
  if (QString::fromUtf8(bytes) != json) {
    error = QStringLiteral("Wallpaper settings contain malformed Unicode");
    return std::nullopt;
  }
  const auto parsed = Components::parseStrictJsonObject(
      bytes,
      {.maximumBytes = WallpaperSettings::maximumJsonBytes, .maximumDepth = 4});
  if (!parsed) {
    error = QStringLiteral("Wallpaper settings must be a valid JSON object "
                           "without duplicate fields");
    return std::nullopt;
  }
  const auto &object = *parsed.value;
  if (object.size() != 3 || !object.value(QStringLiteral("enabled")).isBool() ||
      !object.value(QStringLiteral("default")).isObject() ||
      !object.value(QStringLiteral("outputs")).isObject()) {
    error = QStringLiteral("Wallpaper settings require enabled, default, and "
                           "outputs fields with their expected types");
    return std::nullopt;
  }
  const auto assignmentFromValue =
      [](const QJsonValue &value) -> std::optional<WallpaperAssignment> {
    if (!value.isObject()) {
      return std::nullopt;
    }
    const auto object = value.toObject();
    const auto legacy = object.size() == 2;
    if ((!legacy && object.size() != 5) ||
        !object.value(QStringLiteral("path")).isString() ||
        !object.value(QStringLiteral("fit")).isString() ||
        (!legacy && (!object.value(QStringLiteral("mode")).isString() ||
                     !object.value(QStringLiteral("lightPath")).isString() ||
                     !object.value(QStringLiteral("darkPath")).isString()))) {
      return std::nullopt;
    }
    WallpaperAssignment assignment{
        .path = object.value(QStringLiteral("path")).toString(),
        .fit = object.value(QStringLiteral("fit")).toString()};
    if (!legacy) {
      assignment.mode = object.value(QStringLiteral("mode")).toString();
      assignment.lightPath = object.value(QStringLiteral("lightPath")).toString();
      assignment.darkPath = object.value(QStringLiteral("darkPath")).toString();
    }
    return assignment;
  };
  const auto defaultAssignment =
      assignmentFromValue(object.value(QStringLiteral("default")));
  const auto outputs = object.value(QStringLiteral("outputs")).toObject();
  if (!defaultAssignment ||
      outputs.size() > WallpaperSettings::maximumOutputs) {
    error = QStringLiteral(
        "Wallpaper assignments are invalid or exceed 32 displays");
    return std::nullopt;
  }
  WallpaperConfig config{.enabled =
                             object.value(QStringLiteral("enabled")).toBool(),
                         .defaultAssignment = *defaultAssignment};
  for (auto it = outputs.begin(); it != outputs.end(); ++it) {
    const auto assignment = assignmentFromValue(it.value());
    if (!assignment) {
      error = QStringLiteral(
          "Each display assignment requires a complete image selection and fit mode");
      return std::nullopt;
    }
    config.outputs.insert(it.key(), *assignment);
  }
  if (!isValidWallpaperConfig(config)) {
    error =
        QStringLiteral("Choose a default image or both light and dark images "
                       "before enabling wallpaper management. Image mode must "
                       "be static or appearance, paths must be absolute and "
                       "bounded, and fit must be cover, contain, or tile");
    return std::nullopt;
  }
  return config;
}

} // namespace HyprShelld
