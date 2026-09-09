#pragma once

#include "component/strict_json.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace HyprShelld {

struct WallpaperAssignment final {
  struct Rotation final {
    QString folder;
    QString schedule = QStringLiteral("interval");
    int intervalMinutes = 5;
    QString dailyTime = QStringLiteral("09:00");
    bool paused = false;

    friend bool operator==(const Rotation &, const Rotation &) = default;
  };

  QString path;
  QString fit = QStringLiteral("cover");
  QString mode = QStringLiteral("static");
  QString lightPath;
  QString darkPath;
  Rotation rotation;

  friend bool operator==(const WallpaperAssignment &,
                         const WallpaperAssignment &) = default;
};

struct WallpaperConfig final {
  struct Transition final {
    QString effect = QStringLiteral("crossfade");
    int durationMs = 500;
    QString direction = QStringLiteral("left");

    friend bool operator==(const Transition &, const Transition &) = default;
  };

  bool enabled = false;
  WallpaperAssignment defaultAssignment;
  QMap<QString, WallpaperAssignment> outputs;
  QStringList folders;
  Transition transition;

  friend bool operator==(const WallpaperConfig &,
                         const WallpaperConfig &) = default;
};

namespace WallpaperSettings {
inline constexpr qsizetype maximumOutputs = 32;
inline constexpr qsizetype maximumFolders = 16;
inline constexpr qsizetype maximumPathBytes = 4096;
// Thirty-three assignments retain four paths each, alongside sixteen folder
// paths, all bounded to 4096 bytes. JSON escaping can double their size.
inline constexpr qsizetype maximumJsonBytes = 2 * 1024 * 1024;

inline bool isValidTransition(const WallpaperConfig::Transition &transition) {
  return QStringList{QStringLiteral("none"), QStringLiteral("crossfade"),
                     QStringLiteral("slide"), QStringLiteral("wipe"),
                     QStringLiteral("zoom"), QStringLiteral("circle")}
             .contains(transition.effect) &&
         transition.durationMs >= 100 && transition.durationMs <= 2000 &&
         QStringList{QStringLiteral("left"), QStringLiteral("right"),
                     QStringLiteral("up"), QStringLiteral("down")}
             .contains(transition.direction);
}

inline QJsonObject transitionToObject(const WallpaperConfig::Transition &transition) {
  return {{QStringLiteral("effect"), transition.effect},
          {QStringLiteral("durationMs"), transition.durationMs},
          {QStringLiteral("direction"), transition.direction}};
}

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

inline bool isValidFolder(const QString &path) {
  // Reject rather than rewrite dot segments: cleaning a path containing a
  // symlink followed by ".." can select a different filesystem directory.
  return isValidPath(path, false) && QDir::cleanPath(path) == path;
}

inline bool isValidRotation(const WallpaperAssignment::Rotation &rotation,
                            const bool allowEmpty) {
  static const QRegularExpression timePattern(
      QStringLiteral("\\A(?:[01][0-9]|2[0-3]):[0-5][0-9]\\z"));
  return ((allowEmpty && rotation.folder.isEmpty()) || isValidFolder(rotation.folder)) &&
         (rotation.schedule == QStringLiteral("interval") ||
          rotation.schedule == QStringLiteral("daily")) &&
         rotation.intervalMinutes >= 1 && rotation.intervalMinutes <= 1440 &&
         timePattern.match(rotation.dailyTime).hasMatch();
}

inline QJsonObject rotationToObject(const WallpaperAssignment::Rotation &rotation) {
  return {{QStringLiteral("folder"), rotation.folder},
          {QStringLiteral("schedule"), rotation.schedule},
          {QStringLiteral("intervalMinutes"), rotation.intervalMinutes},
          {QStringLiteral("dailyTime"), rotation.dailyTime},
          {QStringLiteral("paused"), rotation.paused}};
}

inline bool isValidAssignment(const WallpaperAssignment &assignment,
                              const bool allowEmpty) {
  const auto single = assignment.mode == QStringLiteral("static");
  const auto paired = assignment.mode == QStringLiteral("appearance");
  const auto rotating = assignment.mode == QStringLiteral("rotation");
  return (single || paired || rotating) &&
         isValidPath(assignment.path, allowEmpty || !single) &&
         isValidPath(assignment.lightPath, allowEmpty || !paired) &&
         isValidPath(assignment.darkPath, allowEmpty || !paired) &&
         isValidRotation(assignment.rotation, allowEmpty || !rotating) &&
         (assignment.fit == QStringLiteral("cover") ||
          assignment.fit == QStringLiteral("contain") ||
          assignment.fit == QStringLiteral("tile"));
}

inline bool isValidFolders(const QStringList &folders) {
  if (folders.size() > maximumFolders)
    return false;
  QSet<QString> seen;
  for (const auto &folder : folders) {
    if (!isValidFolder(folder) || seen.contains(folder))
      return false;
    seen.insert(folder);
  }
  return true;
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
          {QStringLiteral("darkPath"), assignment.darkPath},
          {QStringLiteral("rotation"), rotationToObject(assignment.rotation)}};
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
          {QStringLiteral("outputs"), outputs},
          {QStringLiteral("folders"), QJsonArray::fromStringList(config.folders)},
          {QStringLiteral("transition"),
           WallpaperSettings::transitionToObject(config.transition)}};
}

inline QString wallpaperConfigToJson(const WallpaperConfig &config) {
  return QString::fromUtf8(QJsonDocument(wallpaperConfigToObject(config))
                               .toJson(QJsonDocument::Compact));
}

// These checks deliberately do not touch the filesystem. Offline images remain
// editable, and disabling management never depends on a file still existing.
inline bool isValidWallpaperConfig(const WallpaperConfig &config) {
  if (config.outputs.size() > WallpaperSettings::maximumOutputs ||
      !WallpaperSettings::isValidTransition(config.transition) ||
      !WallpaperSettings::isValidFolders(config.folders) ||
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
      {.maximumBytes = WallpaperSettings::maximumJsonBytes, .maximumDepth = 5});
  if (!parsed) {
    error = QStringLiteral("Wallpaper settings must be a valid JSON object "
                           "without duplicate fields");
    return std::nullopt;
  }
  const auto &object = *parsed.value;
  const bool hasFolders = object.contains(QStringLiteral("folders"));
  const bool hasTransition = object.contains(QStringLiteral("transition"));
  if (object.size() != 3 + int(hasFolders) + int(hasTransition) ||
      (hasTransition && !hasFolders) ||
      !object.value(QStringLiteral("enabled")).isBool() ||
      !object.value(QStringLiteral("default")).isObject() ||
      !object.value(QStringLiteral("outputs")).isObject() ||
      (hasFolders && !object.value(QStringLiteral("folders")).isArray()) ||
      (hasTransition && !object.value(QStringLiteral("transition")).isObject())) {
    error = QStringLiteral("Wallpaper settings require enabled, default, and "
                           "outputs fields, optional folders and transition with "
                           "their expected types");
    return std::nullopt;
  }
  const auto assignmentFromValue =
      [](const QJsonValue &value) -> std::optional<WallpaperAssignment> {
    if (!value.isObject()) {
      return std::nullopt;
    }
    const auto object = value.toObject();
    const auto legacy = object.size() == 2;
    const auto hasRotation = object.contains(QStringLiteral("rotation"));
    if ((!legacy && object.size() != 5 + int(hasRotation)) ||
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
    if (hasRotation) {
      const auto value = object.value(QStringLiteral("rotation"));
      if (!value.isObject())
        return std::nullopt;
      const auto rotation = value.toObject();
      const auto interval = rotation.value(QStringLiteral("intervalMinutes"));
      const auto minutes = interval.toInteger(-1);
      if (rotation.size() != 5 ||
          !rotation.value(QStringLiteral("folder")).isString() ||
          !rotation.value(QStringLiteral("schedule")).isString() ||
          !rotation.value(QStringLiteral("dailyTime")).isString() ||
          !rotation.value(QStringLiteral("paused")).isBool() ||
          !interval.isDouble() || interval.toDouble() != minutes ||
          minutes < 1 || minutes > 1440)
        return std::nullopt;
      assignment.rotation = {
          .folder = rotation.value(QStringLiteral("folder")).toString(),
          .schedule = rotation.value(QStringLiteral("schedule")).toString(),
          .intervalMinutes = int(minutes),
          .dailyTime = rotation.value(QStringLiteral("dailyTime")).toString(),
          .paused = rotation.value(QStringLiteral("paused")).toBool()};
    } else if (assignment.mode == QStringLiteral("rotation")) {
      return std::nullopt;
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
  if (hasTransition) {
    const auto transition = object.value(QStringLiteral("transition")).toObject();
    const auto duration = transition.value(QStringLiteral("durationMs"));
    if (transition.size() != 3 ||
        !transition.value(QStringLiteral("effect")).isString() ||
        !transition.value(QStringLiteral("direction")).isString() ||
        !duration.isDouble() || duration.toInteger(-1) < 100 ||
        duration.toInteger(-1) > 2000) {
      error = QStringLiteral("Wallpaper transitions require an effect, direction "
                             "and an integer duration from 100 through 2000 ms");
      return std::nullopt;
    }
    config.transition = {
        .effect = transition.value(QStringLiteral("effect")).toString(),
        .durationMs = int(duration.toInteger()),
        .direction = transition.value(QStringLiteral("direction")).toString()};
    if (!WallpaperSettings::isValidTransition(config.transition)) {
      error = QStringLiteral("Wallpaper transition effect or direction is unsupported");
      return std::nullopt;
    }
  }
  if (hasFolders) {
    const auto folders = object.value(QStringLiteral("folders")).toArray();
    if (folders.size() > WallpaperSettings::maximumFolders) {
      error = QStringLiteral("Choose at most 16 wallpaper folders");
      return std::nullopt;
    }
    for (const auto &folder : folders) {
      if (!folder.isString()) {
        error = QStringLiteral("Wallpaper folders must be absolute path strings");
        return std::nullopt;
      }
      config.folders.append(folder.toString());
    }
    if (!WallpaperSettings::isValidFolders(config.folders)) {
      error = QStringLiteral("Wallpaper folders must be unique, normalized "
                             "absolute paths without dot segments or trailing "
                             "slashes, each at most 4096 UTF-8 bytes");
      return std::nullopt;
    }
  }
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
        QStringLiteral("Choose a default image, both light and dark images, or a rotation folder "
                       "before enabling wallpaper management. Image mode must "
                       "be static, appearance, or rotation, paths must be absolute and "
                       "bounded, and fit must be cover, contain, or tile. Rotation folders "
                       "must be normalized; choose interval or daily, an interval from "
                       "1 through 1440 minutes, and a daily time in HH:mm format");
    return std::nullopt;
  }
  return config;
}

} // namespace HyprShelld
