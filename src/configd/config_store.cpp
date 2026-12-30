#include "config_store.h"
#include "config/bluetooth_adapter.h"

#include "config/dock_pin.h"
#include "config/launcher_favorites.h"
#include "config/search_settings.h"
#include "config/time_preferences.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld {
namespace {

constexpr auto batteryWarningsFormatVersion = 41;
constexpr auto bluetoothAdapterFormatVersion = 42;
constexpr auto sunsetRoutineFormatVersion = 43;
constexpr auto mapProviderFormatVersion = 44;
constexpr auto applicationThemesFormatVersion = 45;
constexpr auto formatVersion = applicationThemesFormatVersion;
constexpr auto trayFormatVersion = 40;
constexpr auto controlStyleFormatVersion = 39;
constexpr auto timeFormatSharingFormatVersion = 38;
constexpr auto automaticTimeZoneFormatVersion = 37;
constexpr auto standaloneBarVisibilityFormatVersion = 36;
constexpr auto standaloneBarAutoHideFormatVersion = 35;
constexpr auto fourEdgePanelFormatVersion = 34;
constexpr auto standaloneDockEdgeFormatVersion = 33;
constexpr auto connectedFrameOutputFormatVersion = 32;
constexpr auto standaloneDockOutputFormatVersion = 31;
constexpr auto dockItemSpacingFormatVersion = 30;
constexpr auto dockIconSizeFormatVersion = 29;
constexpr auto orderedDockPinsFormatVersion = 28;
constexpr auto singleDockPinFormatVersion = 27;
constexpr auto standaloneBarFormatVersion = 26;
constexpr auto lockPrivacyFormatVersion = 25;
constexpr auto notificationHistoryFormatVersion = 24;
constexpr auto frameRadiusFormatVersion = 23;
constexpr auto frameRailFormatVersion = 22;
constexpr auto connectedFrameFormatVersion = 21;
constexpr auto dockFormatVersion = 20;
constexpr auto barAttachmentFormatVersion = 19;
constexpr auto idleLockFormatVersion = 18;
constexpr auto lockLoginFormatVersion = 17;
constexpr auto timePreferencesFormatVersion = 16;
constexpr auto wallpaperRotationFormatVersion = 15;
constexpr auto colorsFormatVersion = 14;
constexpr auto wallpaperTransitionsFormatVersion = 13;
constexpr auto wallpaperFoldersFormatVersion = 12;
constexpr auto wallpaperPairsFormatVersion = 11;
constexpr auto wallpaperFormatVersion = 10;
constexpr auto mediaSearchFormatVersion = 9;
constexpr auto advancedSearchFormatVersion = 8;
constexpr auto searchFormatVersion = 7;
constexpr auto launcherFavoritesFormatVersion = 6;
constexpr auto automationFormatVersion = 5;
constexpr auto appearanceFormatVersion = 4;
constexpr auto spacingFormatVersion = 3;
constexpr auto borderFormatVersion = 2;
constexpr auto legacyFormatVersion = 1;
// Favorites and bounded Search paths can expand under JSON escaping. Keep the
// file bound finite while admitting every combination accepted by the public
// validators.
// Leave the existing settings budget available alongside retained wallpaper
// singles, appearance pairs and rotation folders, including JSON path escaping.
constexpr qsizetype maximumSnapshotBytes = 3 * 1024 * 1024;

enum class FileStatus {
  Missing,
  Valid,
  Damaged,
  Unsupported,
  Unreadable,
};

struct ReadResult final {
  FileStatus status = FileStatus::Missing;
  ConfigState state;
  std::optional<LegacyWorkspaceSettings> legacyWorkspaceSettings;
  bool hadLegacyWorkspaceBlock = false;
  bool requiresMigration = false;
  bool requiresTimeSecondsPromotion = false;
  QString error;
};

QJsonObject serializeSchedule(const ScheduleConfig &schedule) {
  return {
      {QStringLiteral("mode"), schedule.mode},
      {
          QStringLiteral("darkStartMinute"),
          static_cast<qint64>(schedule.darkStartMinute),
      },
      {
          QStringLiteral("lightStartMinute"),
          static_cast<qint64>(schedule.lightStartMinute),
      },
      {QStringLiteral("locationSource"), schedule.locationSource},
      {QStringLiteral("hasLocation"), schedule.hasLocation},
      {QStringLiteral("latitude"), schedule.latitude},
      {QStringLiteral("longitude"), schedule.longitude},
  };
}

QJsonArray serializeFilesystemRoots(const SearchFilesystemRoots &roots) {
  QJsonArray serialized;
  for (const auto &root : roots) {
    QJsonArray exclusions;
    for (const auto &exclusion : root.excludedRelativePathPrefixes) {
      exclusions.append(exclusion);
    }
    serialized.append(QJsonObject{
        {QStringLiteral("path"), root.path},
        {QStringLiteral("excludedRelativePathPrefixes"), exclusions},
    });
  }
  return serialized;
}

bool isValidDisplayOutput(const QString &output) {
  return output.isEmpty() || WallpaperSettings::isValidConnector(output);
}

bool parseDisplayOutput(const QJsonValue &value, QString &output) {
  if (!value.isString() || !isValidDisplayOutput(value.toString()))
    return false;
  output = value.toString();
  return true;
}

bool validateDisplayLayout(const ConfigState &state, QString &error) {
  if (!isValidDisplayOutput(state.standaloneBarOutput))
    error = QStringLiteral("Invalid standalone bar output");
  else if (!isValidDisplayOutput(state.standaloneDockOutput))
    error = QStringLiteral("Invalid standalone dock output");
  else if (!ConfigValues::isValidPanelEdge(state.standaloneDockEdge) ||
           !ConfigValues::isValidPanelEdge(state.standaloneBarEdge) ||
           !ConfigValues::isValidPanelEdge(state.connectedFrameDockEdge) ||
           !ConfigValues::isValidPanelEdge(state.connectedFrameBarEdge))
    error = QStringLiteral("Invalid bar or dock edge");
  else if (!ConfigValues::isValidPanelVisibilityMode(state.standaloneBarVisibilityMode))
    error = QStringLiteral("Invalid standalone bar visibility mode");
  else if (!ConfigValues::isValidPanelVisibilityMode(state.dockVisibilityMode))
    error = QStringLiteral("Invalid dock visibility mode");
  else if (!isValidDisplayOutput(state.connectedFrameOutput))
    error = QStringLiteral("Invalid connected frame output");
  else {
    error = state.panelLayout().activeConflict();
    return error.isEmpty();
  }
  return false;
}

bool parseSchedule(const QJsonValue &value, ScheduleConfig &schedule) {
  if (!value.isObject()) {
    return false;
  }

  const auto object = value.toObject();
  const auto mode = object.value(QStringLiteral("mode"));
  const auto darkStart = object.value(QStringLiteral("darkStartMinute"));
  const auto lightStart = object.value(QStringLiteral("lightStartMinute"));
  const auto locationSource = object.value(QStringLiteral("locationSource"));
  const auto hasLocation = object.value(QStringLiteral("hasLocation"));
  const auto latitude = object.value(QStringLiteral("latitude"));
  const auto longitude = object.value(QStringLiteral("longitude"));
  const auto darkMinute = darkStart.toInteger(-1);
  const auto lightMinute = lightStart.toInteger(-1);
  const auto latitudeValue = latitude.toDouble();
  const auto longitudeValue = longitude.toDouble();

  if (!mode.isString() || !ConfigValues::isValidScheduleMode(mode.toString()) ||
      !darkStart.isDouble() || darkStart.toDouble() != darkMinute ||
      darkMinute < 0 || darkMinute > ConfigValues::maximumScheduleMinute ||
      !lightStart.isDouble() || lightStart.toDouble() != lightMinute ||
      lightMinute < 0 || lightMinute > ConfigValues::maximumScheduleMinute ||
      darkMinute == lightMinute || !locationSource.isString() ||
      !ConfigValues::isValidLocationSource(locationSource.toString()) ||
      !hasLocation.isBool() || !latitude.isDouble() ||
      !std::isfinite(latitudeValue) || latitudeValue < -90.0 ||
      latitudeValue > 90.0 || !longitude.isDouble() ||
      !std::isfinite(longitudeValue) || longitudeValue < -180.0 ||
      longitudeValue > 180.0) {
    return false;
  }

  schedule.mode = mode.toString();
  schedule.darkStartMinute = static_cast<quint32>(darkMinute);
  schedule.lightStartMinute = static_cast<quint32>(lightMinute);
  schedule.locationSource = locationSource.toString();
  schedule.hasLocation = hasLocation.toBool();
  schedule.latitude = latitudeValue;
  schedule.longitude = longitudeValue;
  return true;
}

bool parseTrayIds(const QJsonValue &value, QStringList &ids) {
  const auto array = value.toArray();
  if (!value.isArray() || array.size() > ConfigValues::maximumTrayIds)
    return false;
  for (const auto &id : array)
    ids.append(id.toString());
  return ConfigValues::isValidTrayIds(ids);
}

bool parseTray(const QJsonObject &object, TrayPreferences &tray) {
  const auto limit = object.value(QStringLiteral("visibleLimit")).toInteger(-1);
  const auto spacing = object.value(QStringLiteral("iconSpacing")).toInteger(-1);
  const auto expansion = object.value(QStringLiteral("expansion")).toString();
  const auto tint = object.value(QStringLiteral("tint")).toString();
  const auto strength = object.value(QStringLiteral("tintStrength")).toInteger(-1);
  if (object.size() != 7 ||
      !ConfigValues::isValidTrayAppearance(limit, spacing, expansion, tint, strength) ||
      !parseTrayIds(object.value(QStringLiteral("order")), tray.order) ||
      !parseTrayIds(object.value(QStringLiteral("hidden")), tray.hidden))
    return false;
  tray.visibleLimit = static_cast<quint32>(limit);
  tray.iconSpacing = static_cast<quint32>(spacing);
  tray.expansion = expansion;
  tray.tint = tint;
  tray.tintStrength = static_cast<quint32>(strength);
  return true;
}

QByteArray serialize(
    const ConfigState &state,
    const std::optional<LegacyWorkspaceSettings> &legacyWorkspaceSettings) {
  QJsonObject object;
  object.insert(QStringLiteral("formatVersion"), formatVersion);
  object.insert(QStringLiteral("wallpaper"), wallpaperConfigToObject(state.wallpaper));
  object.insert(QStringLiteral("colors"), colorConfigToObject(state.colors));
  object.insert(QStringLiteral("recentColors"), recentColorsToArray(state.recentColors));
  object.insert(QStringLiteral("revision"), QString::number(state.revision));
  object.insert(QStringLiteral("barHeight"),
                static_cast<qint64>(state.barHeight));
  object.insert(QStringLiteral("standaloneBarOutput"), state.standaloneBarOutput);
  object.insert(QStringLiteral("standaloneBarVisibilityMode"), state.standaloneBarVisibilityMode);
  object.insert(QStringLiteral("standaloneDockOutput"), state.standaloneDockOutput);
  object.insert(QStringLiteral("standaloneDockEdge"), state.standaloneDockEdge);
  object.insert(QStringLiteral("standaloneBarEdge"), state.standaloneBarEdge);
  object.insert(QStringLiteral("connectedFrameBarEdge"), state.connectedFrameBarEdge);
  object.insert(QStringLiteral("connectedFrameDockEdge"), state.connectedFrameDockEdge);
  object.insert(QStringLiteral("dockVisibilityMode"), state.dockVisibilityMode);
  object.insert(QStringLiteral("connectedFrameOutput"), state.connectedFrameOutput);
  object.insert(QStringLiteral("barAttachmentMode"), state.barAttachmentMode);
  object.insert(QStringLiteral("dockEnabled"), state.dockEnabled);
  object.insert(QStringLiteral("dockIconSize"), static_cast<int>(state.dockIconSize));
  object.insert(QStringLiteral("dockItemSpacing"), static_cast<int>(state.dockItemSpacing));
  object.insert(QStringLiteral("dockPinnedDesktopIds"), QJsonArray::fromStringList(state.dockPinnedDesktopIds));
  object.insert(QStringLiteral("tray"), QJsonObject{
      {QStringLiteral("visibleLimit"), static_cast<int>(state.tray.visibleLimit)},
      {QStringLiteral("iconSpacing"), static_cast<int>(state.tray.iconSpacing)},
      {QStringLiteral("expansion"), state.tray.expansion},
      {QStringLiteral("tint"), state.tray.tint},
      {QStringLiteral("tintStrength"), static_cast<int>(state.tray.tintStrength)},
      {QStringLiteral("order"), QJsonArray::fromStringList(state.tray.order)},
      {QStringLiteral("hidden"), QJsonArray::fromStringList(state.tray.hidden)},
  });
  object.insert(QStringLiteral("notificationHistoryEnabled"), state.notificationHistoryEnabled);
  object.insert(QStringLiteral("batteryWarningsEnabled"), state.batteryWarningsEnabled);
  object.insert(QStringLiteral("preferredBluetoothAdapter"), state.preferredBluetoothAdapter);
  object.insert(QStringLiteral("hideLockScreenNotifications"), state.hideLockScreenNotifications);
  object.insert(QStringLiteral("connectedFrameEnabled"), state.connectedFrameEnabled);
  object.insert(QStringLiteral("frameRailThickness"), static_cast<int>(state.frameRailThickness));
  object.insert(QStringLiteral("frameInnerRadius"), static_cast<int>(state.frameInnerRadius));
  object.insert(QStringLiteral("shellBorderEnabled"), state.shellBorderEnabled);
  object.insert(QStringLiteral("shellBorderWidth"),
                static_cast<qint64>(state.shellBorderWidth));
  object.insert(QStringLiteral("shellBorderRadius"),
                static_cast<qint64>(state.shellBorderRadius));
  object.insert(QStringLiteral("syncHyprlandWindowBorders"),
                state.syncHyprlandWindowBorders);
  object.insert(QStringLiteral("shellInnerSpacing"),
                static_cast<qint64>(state.shellInnerSpacing));
  object.insert(QStringLiteral("shellOuterSpacing"),
                static_cast<qint64>(state.shellOuterSpacing));
  object.insert(QStringLiteral("syncHyprlandWindowSpacing"),
                state.syncHyprlandWindowSpacing);
  object.insert(QStringLiteral("appearanceMode"), state.appearanceMode);
  object.insert(QStringLiteral("applicationThemesEnabled"), state.applicationThemesEnabled);
  object.insert(QStringLiteral("controlStyle"), state.controlStyle);
  object.insert(QStringLiteral("mapProvider"), state.mapProvider);
  object.insert(QStringLiteral("timeHourCycle"), state.timeHourCycle);
  object.insert(QStringLiteral("timeLocale"), state.timeLocale);
  object.insert(QStringLiteral("timeLeadingZero"), state.timeLeadingZero);
  object.insert(QStringLiteral("timeShowPeriod"), state.timeShowPeriod);
  object.insert(QStringLiteral("timeShowSeconds"), state.timeShowSeconds);
  object.insert(QStringLiteral("automaticTimeZone"), state.automaticTimeZone);
  object.insert(QStringLiteral("timeFormatSharing"), state.timeFormatSharing);
  object.insert(QStringLiteral("fontFamily"), state.fontFamily);
  object.insert(QStringLiteral("iconTheme"), state.iconTheme);
  object.insert(QStringLiteral("lockLogin"), lockLoginConfigToObject(state.lockLogin));
  object.insert(QStringLiteral("idleLock"), idleLockConfigToObject(state.idleLock));
  object.insert(QStringLiteral("appearanceAutomation"),
                QJsonObject{
                    {
                        QStringLiteral("source"),
                        state.appearanceAutomation.source,
                    },
                    {
                        QStringLiteral("schedule"),
                        serializeSchedule(state.appearanceAutomation.schedule),
                    },
                });
  object.insert(QStringLiteral("nightLight"),
                QJsonObject{
                    {QStringLiteral("enabled"), state.nightLight.enabled},
                    {QStringLiteral("automatic"), state.nightLight.automatic},
                    {
                        QStringLiteral("schedule"),
                        serializeSchedule(state.nightLight.schedule),
                    },
                    {
                        QStringLiteral("nightTemperature"),
                        static_cast<qint64>(state.nightLight.nightTemperature),
                    },
                    {
                        QStringLiteral("dayTemperature"),
                        static_cast<qint64>(state.nightLight.dayTemperature),
                    },
                    {QStringLiteral("gradual"), state.nightLight.gradual},
                    {QStringLiteral("nightBrightness"),
                     static_cast<qint64>(state.nightLight.nightBrightness)},
                    {QStringLiteral("twilight"), state.nightLight.twilight},
                });
  QJsonArray launcherFavoriteDesktopIds;
  for (const auto &desktopId : state.launcherFavoriteDesktopIds) {
    launcherFavoriteDesktopIds.append(desktopId);
  }
  object.insert(QStringLiteral("launcherFavoriteDesktopIds"),
                launcherFavoriteDesktopIds);
  object.insert(
      QStringLiteral("searchExperience"),
      QJsonObject{
          {QStringLiteral("defaultSurfaceMode"),
           state.searchExperience.defaultSurfaceMode},
          {QStringLiteral("applicationResultsEnabled"),
           state.searchExperience.applicationResultsEnabled},
          {QStringLiteral("webResultsEnabled"),
           state.searchExperience.webResultsEnabled},
          {QStringLiteral("webEngine"), state.searchExperience.webEngine},
      });
  object.insert(QStringLiteral("searchFilesystem"),
                QJsonObject{
                    {QStringLiteral("enabled"), state.searchFilesystem.enabled},
                    {QStringLiteral("roots"),
                     serializeFilesystemRoots(state.searchFilesystem.roots)},
                    {QStringLiteral("includeHidden"),
                     state.searchFilesystem.includeHidden},
                    {QStringLiteral("followSymlinks"),
                     state.searchFilesystem.followSymlinks},
                    {QStringLiteral("includeNestedMounts"),
                     state.searchFilesystem.includeNestedMounts},
                    {QStringLiteral("allowRemoteFilesystems"),
                     state.searchFilesystem.allowRemoteFilesystems},
                    {QStringLiteral("searchTextAndMarkupContents"),
                     state.searchFilesystem.searchTextAndMarkupContents},
                    {QStringLiteral("searchSourceCodeContents"),
                     state.searchFilesystem.searchSourceCodeContents},
                    {QStringLiteral("searchDocumentContents"),
                     state.searchFilesystem.searchDocumentContents},
                    {QStringLiteral("searchDocumentProperties"),
                     state.searchFilesystem.searchDocumentProperties},
                    {QStringLiteral("searchMediaMetadata"),
                     state.searchFilesystem.searchMediaMetadata},
                    {QStringLiteral("searchEmbeddedGpsLocation"),
                     state.searchFilesystem.searchEmbeddedGpsLocation},
                    {QStringLiteral("searchUserExtendedAttributes"),
                     state.searchFilesystem.searchUserExtendedAttributes},
                    {QStringLiteral("maximumExtractedInputSizeMiB"),
                     static_cast<qint64>(
                         state.searchFilesystem.maximumExtractedInputSize)},
                    {QStringLiteral("showMatchedExcerpts"),
                     state.searchFilesystem.showMatchedExcerpts},
                });
  if (legacyWorkspaceSettings) {
    object.insert(QStringLiteral("workspaceSwitcher"),
                  QJsonObject{
                      {
                          QStringLiteral("labelMode"),
                          legacyWorkspaceSettings->labelMode,
                      },
                      {
                          QStringLiteral("showApplications"),
                          legacyWorkspaceSettings->showApplications,
                      },
                      {
                          QStringLiteral("maximumApplications"),
                          static_cast<qint64>(
                              legacyWorkspaceSettings->maximumApplications),
                      },
                      {
                          QStringLiteral("occupiedOnly"),
                          legacyWorkspaceSettings->occupiedOnly,
                      },
                      {
                          QStringLiteral("scrollMode"),
                          legacyWorkspaceSettings->scrollMode,
                      },
                  });
  }

  auto data = QJsonDocument(object).toJson(QJsonDocument::Compact);
  data.append('\n');
  return data;
}

bool parseRevision(const QString &text, quint64 &revision) {
  if (text.isEmpty() || (text.size() > 1 && text.front() == u'0')) {
    return false;
  }

  for (const auto character : text) {
    if (character < u'0' || character > u'9') {
      return false;
    }
  }

  bool converted = false;
  revision = text.toULongLong(&converted, 10);
  return converted;
}

std::optional<LegacyWorkspaceSettings>
parseLegacyWorkspaceSettings(const QJsonValue &value) {
  if (!value.isObject()) {
    return std::nullopt;
  }

  const auto workspace = value.toObject();
  const auto labelMode = workspace.value(QStringLiteral("labelMode"));
  const auto showApplications =
      workspace.value(QStringLiteral("showApplications"));
  const auto maximumApplications =
      workspace.value(QStringLiteral("maximumApplications"));
  const auto occupiedOnly = workspace.value(QStringLiteral("occupiedOnly"));
  const auto scrollMode = workspace.value(QStringLiteral("scrollMode"));

  const auto label = labelMode.toString();
  const auto scroll = scrollMode.toString();
  const auto maximum = maximumApplications.toInteger(-1);
  const auto validLabel = label == QStringLiteral("compact") ||
                          label == QStringLiteral("numbers") ||
                          label == QStringLiteral("names");
  const auto validScroll = scroll == QStringLiteral("disabled") ||
                           scroll == QStringLiteral("normal") ||
                           scroll == QStringLiteral("reversed");

  if (!labelMode.isString() || !validLabel || !showApplications.isBool() ||
      !maximumApplications.isDouble() ||
      maximumApplications.toDouble() != static_cast<double>(maximum) ||
      maximum < 1 || maximum > 5 || !occupiedOnly.isBool() ||
      !scrollMode.isString() || !validScroll) {
    return std::nullopt;
  }

  return LegacyWorkspaceSettings{
      .labelMode = label,
      .showApplications = showApplications.toBool(),
      .maximumApplications = static_cast<quint32>(maximum),
      .occupiedOnly = occupiedOnly.toBool(),
      .scrollMode = scroll,
  };
}

bool parseSearchExperience(const QJsonValue &value,
                           SearchExperienceConfig &experience) {
  if (!value.isObject()) {
    return false;
  }

  const auto object = value.toObject();
  const auto defaultSurfaceMode =
      object.value(QStringLiteral("defaultSurfaceMode"));
  const auto applicationResultsEnabled =
      object.value(QStringLiteral("applicationResultsEnabled"));
  const auto webResultsEnabled =
      object.value(QStringLiteral("webResultsEnabled"));
  const auto webEngine = object.value(QStringLiteral("webEngine"));
  if (!defaultSurfaceMode.isString() || !applicationResultsEnabled.isBool() ||
      !webResultsEnabled.isBool() || !webEngine.isString()) {
    return false;
  }

  SearchExperienceConfig candidate{
      .defaultSurfaceMode = defaultSurfaceMode.toString(),
      .applicationResultsEnabled = applicationResultsEnabled.toBool(),
      .webResultsEnabled = webResultsEnabled.toBool(),
      .webEngine = webEngine.toString(),
  };
  if (!SearchSettings::isValidExperience(candidate)) {
    return false;
  }
  experience = std::move(candidate);
  return true;
}

bool parseSearchFilesystem(const QJsonValue &value,
                           const bool requireAdvancedSettings,
                           const bool requireMediaSettings,
                           SearchFilesystemConfig &filesystem) {
  if (!value.isObject()) {
    return false;
  }

  const auto object = value.toObject();
  const auto enabled = object.value(QStringLiteral("enabled"));
  const auto roots = object.value(QStringLiteral("roots"));
  const auto includeHidden = object.value(QStringLiteral("includeHidden"));
  const auto followSymlinks = object.value(QStringLiteral("followSymlinks"));
  const auto includeNestedMounts =
      object.value(QStringLiteral("includeNestedMounts"));
  const auto allowRemoteFilesystems =
      object.value(QStringLiteral("allowRemoteFilesystems"));
  if (!enabled.isBool() || !roots.isArray() || !includeHidden.isBool() ||
      !followSymlinks.isBool() || !includeNestedMounts.isBool() ||
      !allowRemoteFilesystems.isBool()) {
    return false;
  }

  SearchFilesystemConfig advancedDefaults;
  auto searchTextAndMarkupContents =
      advancedDefaults.searchTextAndMarkupContents;
  auto searchSourceCodeContents = advancedDefaults.searchSourceCodeContents;
  auto searchDocumentContents = advancedDefaults.searchDocumentContents;
  auto searchDocumentProperties = advancedDefaults.searchDocumentProperties;
  auto searchMediaMetadata = advancedDefaults.searchMediaMetadata;
  auto searchEmbeddedGpsLocation = advancedDefaults.searchEmbeddedGpsLocation;
  auto searchUserExtendedAttributes =
      advancedDefaults.searchUserExtendedAttributes;
  auto maximumExtractedInputSize = advancedDefaults.maximumExtractedInputSize;
  auto showMatchedExcerpts = advancedDefaults.showMatchedExcerpts;
  if (requireAdvancedSettings) {
    const auto textAndMarkup =
        object.value(QStringLiteral("searchTextAndMarkupContents"));
    const auto sourceCode =
        object.value(QStringLiteral("searchSourceCodeContents"));
    const auto documentContents =
        object.value(QStringLiteral("searchDocumentContents"));
    const auto documentProperties =
        object.value(QStringLiteral("searchDocumentProperties"));
    const auto maximumSize =
        object.value(QStringLiteral("maximumExtractedInputSizeMiB"));
    const auto excerpts = object.value(QStringLiteral("showMatchedExcerpts"));
    const auto maximumSizeValue = maximumSize.toInteger(-1);
    if (!textAndMarkup.isBool() || !sourceCode.isBool() ||
        !documentContents.isBool() || !documentProperties.isBool() ||
        !maximumSize.isDouble() || maximumSize.toDouble() != maximumSizeValue ||
        !excerpts.isBool()) {
      return false;
    }
    searchTextAndMarkupContents = textAndMarkup.toBool();
    searchSourceCodeContents = sourceCode.toBool();
    searchDocumentContents = documentContents.toBool();
    searchDocumentProperties = documentProperties.toBool();
    maximumExtractedInputSize =
        static_cast<SearchFilesystemInputSizeMiB>(maximumSizeValue);
    showMatchedExcerpts = excerpts.toBool();
  }
  if (requireMediaSettings) {
    const auto mediaMetadata =
        object.value(QStringLiteral("searchMediaMetadata"));
    const auto embeddedLocation =
        object.value(QStringLiteral("searchEmbeddedGpsLocation"));
    const auto extendedAttributes =
        object.value(QStringLiteral("searchUserExtendedAttributes"));
    if (!mediaMetadata.isBool() || !embeddedLocation.isBool() ||
        !extendedAttributes.isBool()) {
      return false;
    }
    searchMediaMetadata = mediaMetadata.toBool();
    searchEmbeddedGpsLocation = embeddedLocation.toBool();
    searchUserExtendedAttributes = extendedAttributes.toBool();
  }

  const auto rootsArray = roots.toArray();
  if (rootsArray.size() > SearchSettings::maximumFilesystemRoots) {
    return false;
  }
  SearchFilesystemRoots parsedRoots;
  parsedRoots.reserve(rootsArray.size());
  for (const auto &rootValue : rootsArray) {
    if (!rootValue.isObject()) {
      return false;
    }
    const auto rootObject = rootValue.toObject();
    const auto path = rootObject.value(QStringLiteral("path"));
    const auto exclusions =
        rootObject.value(QStringLiteral("excludedRelativePathPrefixes"));
    if (!path.isString() || !exclusions.isArray()) {
      return false;
    }
    const auto exclusionsArray = exclusions.toArray();
    if (exclusionsArray.size() >
        SearchSettings::maximumFilesystemExclusionsPerRoot) {
      return false;
    }
    SearchFilesystemRoot root{.path = path.toString()};
    root.excludedRelativePathPrefixes.reserve(exclusionsArray.size());
    for (const auto &exclusion : exclusionsArray) {
      if (!exclusion.isString()) {
        return false;
      }
      root.excludedRelativePathPrefixes.append(exclusion.toString());
    }
    parsedRoots.append(std::move(root));
  }

  SearchFilesystemConfig candidate{
      .enabled = enabled.toBool(),
      .roots = std::move(parsedRoots),
      .includeHidden = includeHidden.toBool(),
      .followSymlinks = followSymlinks.toBool(),
      .includeNestedMounts = includeNestedMounts.toBool(),
      .allowRemoteFilesystems = allowRemoteFilesystems.toBool(),
      .searchTextAndMarkupContents = searchTextAndMarkupContents,
      .searchSourceCodeContents = searchSourceCodeContents,
      .searchDocumentContents = searchDocumentContents,
      .searchDocumentProperties = searchDocumentProperties,
      .searchMediaMetadata = searchMediaMetadata,
      .searchEmbeddedGpsLocation = searchEmbeddedGpsLocation,
      .searchUserExtendedAttributes = searchUserExtendedAttributes,
      .maximumExtractedInputSize = maximumExtractedInputSize,
      .showMatchedExcerpts = showMatchedExcerpts,
  };
  SearchFilesystemConfig normalized;
  if (!SearchSettings::normalizeFilesystem(candidate, normalized) ||
      normalized != candidate) {
    return false;
  }
  filesystem = std::move(candidate);
  return true;
}

// Keep exactly the bytes that went through validation. Oversized inputs are
// rejected before parsing, so keep their open descriptor for bounded copying.
struct SnapshotInput {
  QFile file;
  QByteArray bytes;
  QJsonObject object;
  bool oversized = false;

  std::optional<quint64> revision() const {
    quint64 value;
    if (parseRevision(object.value("revision").toString(), value))
      return value;
    return {};
  }

  bool hasSeparateTimeChoice() const {
    return object.value("formatVersion").toInteger(-1) >= lockLoginFormatVersion;
  }
};

bool syncFolder(const QString &folder) {
  const int fd = ::open(QFile::encodeName(folder).constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const bool synced = ::fsync(fd) == 0;
  ::close(fd);
  return synced;
}

QByteArray fileDigest(QFile &file) {
  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!file.seek(0) || !hash.addData(&file) || file.error() != QFile::NoError)
    return {};
  return hash.result().toHex();
}

// Only consider this writer's private, content-matching files. A manually
// changed backup or a similarly named user file never enters the prune set.
QByteArray backupDigest(const QFileInfo &info, timespec *modified = nullptr) {
  static const QRegularExpression name(
      R"(\Asettings\.damaged-[0-9]{8}T[0-9]{9}Z-([a-f0-9]{64})\.json\z)");
  const auto match = name.match(info.fileName());
  struct stat metadata {};
  if (!match.hasMatch() || ::lstat(QFile::encodeName(info.absoluteFilePath()).constData(), &metadata) != 0 ||
      !S_ISREG(metadata.st_mode) || metadata.st_nlink != 1 || metadata.st_uid != ::geteuid() ||
      (metadata.st_mode & 07777) != 0600)
    return {};
  QFile file(info.absoluteFilePath());
  const auto digest = match.captured(1).toLatin1();
  if (!file.open(QFile::ReadOnly) || fileDigest(file) != digest)
    return {};
  if (modified) *modified = metadata.st_mtim;
  return digest;
}

bool writeBackup(SnapshotInput &input, const QString &path, const QByteArray &digest) {
  const auto folder = QFileInfo(path).absolutePath();
  QTemporaryFile staged(folder + "/.configd-backup-XXXXXX");
  if (!staged.open() || ::fchmod(staged.handle(), 0600) != 0)
    return false;
  if (input.oversized) {
    if (!input.file.seek(0)) return false;
    while (!input.file.atEnd()) {
      const auto chunk = input.file.read(64 * 1024);
      if (chunk.isEmpty() || staged.write(chunk) != chunk.size())
        return false;
    }
    if (input.file.error() != QFile::NoError || fileDigest(staged) != digest)
      return false;
  } else if (staged.write(input.bytes) != input.bytes.size()) {
    return false;
  }
  if (!staged.flush() || ::fsync(staged.handle()) != 0 || !staged.rename(path))
    return false;
  staged.setAutoRemove(false);
  return true;
}

bool preserveDamage(const ConfigPaths &paths, const QList<SnapshotInput *> &damaged) {
  const QSet<QString> folders{QFileInfo(paths.activeFile).absolutePath(),
                              QFileInfo(paths.recoveryFile).absolutePath()};
  const QSet<QString> targets{QFileInfo(paths.activeFile).canonicalFilePath(),
                              QFileInfo(paths.recoveryFile).canonicalFilePath()};
  QMap<QByteArray, QString> copies;
  QMap<QString, QStringList> newest;
  QMap<QString, timespec> modified;
  for (const auto &folder : folders) {
    const auto files = QDir(folder).entryInfoList({"settings.damaged-*.json"},
                                                  QDir::Files | QDir::NoSymLinks, QDir::Time);
    for (const auto &file : files) {
      if (targets.contains(file.canonicalFilePath())) continue;
      timespec time {};
      const auto digest = backupDigest(file, &time);
      if (digest.isEmpty()) continue;
      modified[file.absoluteFilePath()] = time;
      newest[folder].append(file.absoluteFilePath());
      if (!copies.contains(digest))
        copies[digest] = file.absoluteFilePath();
    }
    // Consecutive repairs can finish in the same millisecond.
    std::ranges::sort(newest[folder], [&](const QString &a, const QString &b) {
      const auto left = modified.value(a);
      const auto right = modified.value(b);
      return left.tv_sec == right.tv_sec ? left.tv_nsec > right.tv_nsec : left.tv_sec > right.tv_sec;
    });
  }

  QSet<QString> keep;
  for (auto *source : damaged) {
    const auto digest = source->oversized
        ? fileDigest(source->file)
        : QCryptographicHash::hash(source->bytes, QCryptographicHash::Sha256).toHex();
    if (digest.isEmpty()) return false;
    if (!copies.contains(digest)) {
      const auto folder = QFileInfo(source->file.fileName()).absolutePath();
      const auto stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'hhmmsszzz'Z'");
      const auto path = folder + "/settings.damaged-" + stamp + "-" + QString::fromLatin1(digest) + ".json";
      if (!writeBackup(*source, path, digest))
        return false;
      copies[digest] = path;
      newest[folder].prepend(path);
    }
    const auto copy = copies.value(digest);
    // A previous attempt can have failed at the directory sync, even
    // though the renamed backup is still visible to this process.
    if (!keep.contains(copy) && !syncFolder(QFileInfo(copy).absolutePath()))
      return false;
    keep.insert(copy);
  }

  // Pin all originals involved in this reset, even after a clock change.
  for (const auto &[folder, files] : newest.asKeyValueRange()) {
    auto excess = files.size() - 5;
    for (auto it = files.crbegin(); excess > 0 && it != files.crend(); ++it) {
      if (keep.contains(*it)) continue;
      if (backupDigest(QFileInfo(*it)).isEmpty() || !QFile::remove(*it))
        return false;
      --excess;
    }
    if (files.size() > 5 && !syncFolder(folder))
      return false;
  }
  return true;
}

ReadResult readSnapshot(const QString &path, SnapshotInput &input) {
  if (!QFileInfo::exists(path)) {
    return {};
  }

  auto &file = input.file;
  file.setFileName(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {
        .status = FileStatus::Unreadable,
        .error =
            QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()),
    };
  }

  const auto size = file.size();
  if (size < 0 || size > maximumSnapshotBytes) {
    input.oversized = true;
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Configuration exceeds the size limit in %1")
                     .arg(path),
    };
  }

  input.bytes = file.read(maximumSnapshotBytes + 1);
  const auto &bytes = input.bytes;
  if (bytes.size() > maximumSnapshotBytes) {
    input.oversized = true;
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Configuration exceeds the size limit in %1")
                     .arg(path),
    };
  }
  if (file.error() != QFileDevice::NoError) {
    return {
        .status = FileStatus::Unreadable,
        .error =
            QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()),
    };
  }

  QJsonParseError parseError;
  const auto document = QJsonDocument::fromJson(bytes, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid JSON in %1").arg(path),
    };
  }

  const auto object = document.object();
  input.object = object;
  const auto versionValue = object.value(QStringLiteral("formatVersion"));
  if (!versionValue.isDouble()) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Missing format version in %1").arg(path),
    };
  }

  const auto version = versionValue.toInteger(-1);
  if (version > formatVersion) {
    return {
        .status = FileStatus::Unsupported,
        .error = QStringLiteral("Unsupported format version in %1").arg(path),
    };
  }
  if (version != legacyFormatVersion && version != borderFormatVersion &&
      version != spacingFormatVersion && version != appearanceFormatVersion &&
      version != automationFormatVersion &&
      version != launcherFavoritesFormatVersion &&
      version != searchFormatVersion &&
      version != advancedSearchFormatVersion &&
      version != mediaSearchFormatVersion &&
      version != wallpaperFormatVersion &&
      version != wallpaperPairsFormatVersion &&
      version != wallpaperFoldersFormatVersion &&
      version != wallpaperTransitionsFormatVersion &&
      version != colorsFormatVersion &&
      version != wallpaperRotationFormatVersion && version != timePreferencesFormatVersion &&
      version != lockLoginFormatVersion && version != idleLockFormatVersion &&
      version != barAttachmentFormatVersion && version != dockFormatVersion &&
      version != connectedFrameFormatVersion && version != frameRailFormatVersion &&
      version != frameRadiusFormatVersion && version != notificationHistoryFormatVersion &&
      version != lockPrivacyFormatVersion && version != standaloneBarFormatVersion &&
      version != singleDockPinFormatVersion && version != orderedDockPinsFormatVersion &&
      version != dockIconSizeFormatVersion && version != dockItemSpacingFormatVersion &&
      version != standaloneDockOutputFormatVersion && version != connectedFrameOutputFormatVersion &&
      version != standaloneDockEdgeFormatVersion && version != fourEdgePanelFormatVersion &&
      version != standaloneBarAutoHideFormatVersion &&
      version != standaloneBarVisibilityFormatVersion &&
      version != automaticTimeZoneFormatVersion &&
      version != timeFormatSharingFormatVersion && version != controlStyleFormatVersion &&
      version != trayFormatVersion && version != batteryWarningsFormatVersion &&
      version != bluetoothAdapterFormatVersion && version != sunsetRoutineFormatVersion &&
      version != mapProviderFormatVersion && version != applicationThemesFormatVersion) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid format version in %1").arg(path),
    };
  }

  const auto heightValue = object.value(QStringLiteral("barHeight"));
  if (!heightValue.isDouble()) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid bar height in %1").arg(path),
    };
  }

  const auto height = heightValue.toInteger(-1);
  if (height < ConfigValues::minimumBarHeight ||
      height > ConfigValues::maximumBarHeight) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid bar height in %1").arg(path),
    };
  }

  const auto revisionValue = object.value(QStringLiteral("revision"));
  quint64 revision = 0;
  if (!revisionValue.isString() ||
      !parseRevision(revisionValue.toString(), revision)) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid revision in %1").arg(path),
    };
  }

  ConfigState state;
  if (version >= timePreferencesFormatVersion) {
    const auto hourCycle = object.value(QStringLiteral("timeHourCycle"));
    const auto locale = object.value(QStringLiteral("timeLocale"));
    const auto leadingZero = object.value(QStringLiteral("timeLeadingZero"));
    const auto showPeriod = object.value(QStringLiteral("timeShowPeriod"));
    if (!hourCycle.isString() || !locale.isString() ||
        !leadingZero.isBool() || !showPeriod.isBool() ||
        !TimePreferences::isValidHourCycle(hourCycle.toString()) ||
        !TimePreferences::isValidLocale(locale.toString())) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid time preferences in %1").arg(path)};
    }
    state.timeHourCycle = hourCycle.toString();
    state.timeLocale = locale.toString();
    state.timeLeadingZero = leadingZero.toBool();
    state.timeShowPeriod = showPeriod.toBool();
  }
  if (version >= lockLoginFormatVersion) {
    const auto seconds = object.value(QStringLiteral("timeShowSeconds"));
    const auto font = object.value(QStringLiteral("fontFamily"));
    const auto icons = object.value(QStringLiteral("iconTheme"));
    const auto layout = object.value(QStringLiteral("lockLogin"));
    QString layoutError;
    const auto parsedLayout = layout.isObject() ? lockLoginConfigFromJson(QString::fromUtf8(
        QJsonDocument(layout.toObject()).toJson(QJsonDocument::Compact)), layoutError) : std::nullopt;
    if (!seconds.isBool() || !font.isString() || !icons.isString() ||
        !isValidSharedTypographyName(font.toString()) || !isValidSharedTypographyName(icons.toString()) || !parsedLayout)
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid shared Lock & Login preferences in %1").arg(path)};
    state.timeShowSeconds = seconds.toBool();
    state.fontFamily = font.toString();
    state.iconTheme = icons.toString();
    state.lockLogin = *parsedLayout;
  }
  if (version >= automaticTimeZoneFormatVersion) {
    const auto automatic = object.value(QStringLiteral("automaticTimeZone"));
    if (!automatic.isBool())
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid automatic time zone preference in %1").arg(path)};
    state.automaticTimeZone = automatic.toBool();
  }
  if (version >= timeFormatSharingFormatVersion) {
    const auto sharing = object.value(QStringLiteral("timeFormatSharing"));
    if (!sharing.isBool())
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid time format sharing preference in %1").arg(path)};
    state.timeFormatSharing = sharing.toBool();
  }
  if (version >= idleLockFormatVersion) {
    const auto idle = object.value(QStringLiteral("idleLock"));
    QString idleError;
    const auto parsedIdle = idle.isObject() ? idleLockConfigFromJson(QString::fromUtf8(
        QJsonDocument(idle.toObject()).toJson(QJsonDocument::Compact)), idleError) : std::nullopt;
    if (!parsedIdle)
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid automatic locking preferences in %1").arg(path)};
    state.idleLock = *parsedIdle;
  }
  if (version >= barAttachmentFormatVersion) {
    const auto mode = object.value(QStringLiteral("barAttachmentMode")).toString();
    if (!ConfigValues::isValidBarAttachmentMode(mode)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid bar attachment mode in %1").arg(path)};
    }
    state.barAttachmentMode = mode;
  }
  if (version >= dockFormatVersion) {
    const auto enabled = object.value(QStringLiteral("dockEnabled"));
    if (!enabled.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid dock preference in %1").arg(path)};
    }
    state.dockEnabled = enabled.toBool();
  }
  if (version >= connectedFrameFormatVersion) {
    const auto enabled = object.value(QStringLiteral("connectedFrameEnabled"));
    if (!enabled.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid connected frame preference in %1").arg(path)};
    }
    state.connectedFrameEnabled = enabled.toBool();
  }
  if (version >= frameRailFormatVersion) {
    const auto thickness = object.value(QStringLiteral("frameRailThickness")).toInteger(-1);
    if (!ConfigValues::isValidFrameRailThickness(thickness)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid frame rail thickness in %1").arg(path)};
    }
    state.frameRailThickness = static_cast<quint32>(thickness);
  }
  if (version >= frameRadiusFormatVersion) {
    const auto radius = object.value(QStringLiteral("frameInnerRadius")).toInteger(-1);
    if (!ConfigValues::isValidFrameInnerRadius(radius)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid frame inner corner radius in %1").arg(path)};
    }
    state.frameInnerRadius = static_cast<quint32>(radius);
  }
  if (version >= batteryWarningsFormatVersion) {
    const auto enabled = object.value(QStringLiteral("batteryWarningsEnabled"));
    if (!enabled.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid battery warnings preference in %1").arg(path)};
    }
    state.batteryWarningsEnabled = enabled.toBool();
  }
  if (version >= bluetoothAdapterFormatVersion) {
    const auto address = object.value(QStringLiteral("preferredBluetoothAdapter"));
    if (!address.isString() || !isBluetoothAdapterPreference(address.toString()))
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid Bluetooth adapter preference in %1").arg(path)};
    state.preferredBluetoothAdapter = address.toString();
  }
  if (version >= notificationHistoryFormatVersion) {
    const auto history = object.value(QStringLiteral("notificationHistoryEnabled"));
    if (!history.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid notification history preference in %1").arg(path)};
    }
    state.notificationHistoryEnabled = history.toBool();
  }
  if (version >= dockIconSizeFormatVersion) {
    const auto size = object.value(QStringLiteral("dockIconSize")).toInteger(-1);
    if (!ConfigValues::isValidDockIconSize(size)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid dock icon size in %1").arg(path)};
    }
    state.dockIconSize = static_cast<quint32>(size);
  }
  if (version >= dockItemSpacingFormatVersion) {
    const auto spacing = object.value(QStringLiteral("dockItemSpacing")).toInteger(-1);
    if (!ConfigValues::isValidDockItemSpacing(spacing)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid dock item spacing in %1").arg(path)};
    }
    state.dockItemSpacing = static_cast<quint32>(spacing);
  }
  if (version >= trayFormatVersion && !parseTray(object.value(QStringLiteral("tray")).toObject(), state.tray)) {
    return {.status = FileStatus::Damaged,
            .error = QStringLiteral("Invalid system tray preferences in %1").arg(path)};
  }
  if (version >= orderedDockPinsFormatVersion) {
    const auto pins = object.value(QStringLiteral("dockPinnedDesktopIds"));
    const auto array = pins.toArray();
    if (!pins.isArray() || array.size() > DockPin::maximumPins) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid pinned dock applications in %1").arg(path)};
    }
    for (const auto &pin : array)
      state.dockPinnedDesktopIds.append(pin.toString());
    if (!DockPin::isValidList(state.dockPinnedDesktopIds)) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid pinned dock applications in %1").arg(path)};
    }
  } else if (version == singleDockPinFormatVersion) {
    const auto pin = object.value(QStringLiteral("dockPinnedDesktopId"));
    if (!pin.isString() || !DockPin::isValid(pin.toString())) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid pinned dock application in %1").arg(path)};
    }
    if (!pin.toString().isEmpty())
      state.dockPinnedDesktopIds.append(pin.toString());
  }
  if (version >= standaloneBarFormatVersion &&
      !parseDisplayOutput(object.value(QStringLiteral("standaloneBarOutput")), state.standaloneBarOutput)) {
    return {.status = FileStatus::Damaged,
            .error = QStringLiteral("Invalid standalone bar output in %1").arg(path)};
  }
  if (version >= standaloneDockOutputFormatVersion &&
      !parseDisplayOutput(object.value(QStringLiteral("standaloneDockOutput")), state.standaloneDockOutput)) {
    return {.status = FileStatus::Damaged,
            .error = QStringLiteral("Invalid standalone dock output in %1").arg(path)};
  }
  if (version >= connectedFrameOutputFormatVersion &&
      !parseDisplayOutput(object.value(QStringLiteral("connectedFrameOutput")), state.connectedFrameOutput)) {
    return {.status = FileStatus::Damaged,
            .error = QStringLiteral("Invalid connected frame output in %1").arg(path)};
  }
  if (version >= standaloneDockEdgeFormatVersion) {
    const auto edge = object.value(QStringLiteral("standaloneDockEdge")).toString();
    if (!ConfigValues::isValidPanelEdge(edge) || (version == standaloneDockEdgeFormatVersion &&
        edge != QStringLiteral("bottom") && edge != QStringLiteral("left"))) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid standalone dock edge in %1").arg(path)};
    }
    state.standaloneDockEdge = edge;
  }
  if (version >= fourEdgePanelFormatVersion) {
    state.standaloneBarEdge = object.value(QStringLiteral("standaloneBarEdge")).toString();
    state.connectedFrameBarEdge = object.value(QStringLiteral("connectedFrameBarEdge")).toString();
    state.connectedFrameDockEdge = object.value(QStringLiteral("connectedFrameDockEdge")).toString();
    state.dockVisibilityMode = object.value(QStringLiteral("dockVisibilityMode")).toString();
  }
  if (version >= standaloneBarVisibilityFormatVersion) {
    state.standaloneBarVisibilityMode = object.value(QStringLiteral("standaloneBarVisibilityMode")).toString();
  } else if (version == standaloneBarAutoHideFormatVersion) {
    const auto autoHide = object.value(QStringLiteral("standaloneBarAutoHide"));
    if (!autoHide.isBool())
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid standalone bar auto-hide preference in %1").arg(path)};
    state.standaloneBarVisibilityMode = ConfigValues::panelVisibilityFromAutoHide(autoHide.toBool());
  }
  if (version >= fourEdgePanelFormatVersion) {
    QString error;
    if (!validateDisplayLayout(state, error))
      return {.status = FileStatus::Damaged, .error = QStringLiteral("%1 in %2").arg(error, path)};
  }
  if (version >= lockPrivacyFormatVersion) {
    const auto privacy = object.value(QStringLiteral("hideLockScreenNotifications"));
    if (!privacy.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid lock notification privacy preference in %1").arg(path)};
    }
    state.hideLockScreenNotifications = privacy.toBool();
  }
  state.barHeight = static_cast<quint32>(height);
  if (version == legacyFormatVersion) {
    state.shellBorderEnabled = true;
    state.shellBorderWidth = ConfigValues::defaultShellBorderWidth;
    state.shellBorderRadius =
        std::min(16U, static_cast<quint32>(height) * 3U / 8U);
    state.syncHyprlandWindowBorders = false;
  } else {
    const auto enabledValue =
        object.value(QStringLiteral("shellBorderEnabled"));
    const auto widthValue = object.value(QStringLiteral("shellBorderWidth"));
    const auto radiusValue = object.value(QStringLiteral("shellBorderRadius"));
    const auto syncValue =
        object.value(QStringLiteral("syncHyprlandWindowBorders"));
    const auto width = widthValue.toInteger(-1);
    const auto radius = radiusValue.toInteger(-1);
    if (!enabledValue.isBool() || !widthValue.isDouble() ||
        width < ConfigValues::minimumShellBorderWidth ||
        width > ConfigValues::maximumShellBorderWidth ||
        !radiusValue.isDouble() ||
        radius < ConfigValues::minimumShellBorderRadius ||
        radius > ConfigValues::maximumShellBorderRadius ||
        !syncValue.isBool()) {
      return {
          .status = FileStatus::Damaged,
          .error = QStringLiteral("Invalid shared border in %1").arg(path),
      };
    }

    state.shellBorderEnabled = enabledValue.toBool();
    state.shellBorderWidth = static_cast<quint32>(width);
    state.shellBorderRadius = static_cast<quint32>(radius);
    state.syncHyprlandWindowBorders = syncValue.toBool();
  }

  if (version < spacingFormatVersion) {
    state.shellInnerSpacing = ConfigValues::defaultShellInnerSpacing;
    state.shellOuterSpacing = ConfigValues::defaultShellOuterSpacing;
    state.syncHyprlandWindowSpacing = false;
  } else {
    const auto innerValue = object.value(QStringLiteral("shellInnerSpacing"));
    const auto outerValue = object.value(QStringLiteral("shellOuterSpacing"));
    const auto syncValue =
        object.value(QStringLiteral("syncHyprlandWindowSpacing"));
    const auto inner = innerValue.toInteger(-1);
    const auto outer = outerValue.toInteger(-1);
    if (!innerValue.isDouble() || inner < ConfigValues::minimumShellSpacing ||
        inner > ConfigValues::maximumShellSpacing || !outerValue.isDouble() ||
        outer < ConfigValues::minimumShellSpacing ||
        outer > ConfigValues::maximumShellSpacing || !syncValue.isBool()) {
      return {
          .status = FileStatus::Damaged,
          .error = QStringLiteral("Invalid shared spacing in %1").arg(path),
      };
    }
    state.shellInnerSpacing = static_cast<quint32>(inner);
    state.shellOuterSpacing = static_cast<quint32>(outer);
    state.syncHyprlandWindowSpacing = syncValue.toBool();
  }

  if (version < appearanceFormatVersion) {
    state.appearanceMode = ConfigValues::defaultAppearanceMode;
  } else {
    const auto appearanceModeValue =
        object.value(QStringLiteral("appearanceMode"));
    if (!appearanceModeValue.isString() ||
        !ConfigValues::isValidAppearanceMode(appearanceModeValue.toString())) {
      return {
          .status = FileStatus::Damaged,
          .error = QStringLiteral("Invalid appearance mode in %1").arg(path),
      };
    }
    state.appearanceMode = appearanceModeValue.toString();
  }

  if (version >= applicationThemesFormatVersion) {
    const auto enabled = object.value(QStringLiteral("applicationThemesEnabled"));
    if (!enabled.isBool()) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid application themes preference in %1").arg(path)};
    }
    state.applicationThemesEnabled = enabled.toBool();
  }
  if (version >= mapProviderFormatVersion) {
    const auto provider = object.value(QStringLiteral("mapProvider"));
    if (!provider.isString() || !ConfigValues::isValidMapProvider(provider.toString()))
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid map provider in %1").arg(path)};
    state.mapProvider = provider.toString();
  }

  if (version >= controlStyleFormatVersion) {
    const auto style = object.value(QStringLiteral("controlStyle"));
    if (!style.isString() || !ConfigValues::isValidControlStyle(style.toString()))
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid control style in %1").arg(path)};
    state.controlStyle = style.toString();
  }

  if (version >= automationFormatVersion) {
    const auto automationValue =
        object.value(QStringLiteral("appearanceAutomation"));
    const auto nightLightValue = object.value(QStringLiteral("nightLight"));
    if (!automationValue.isObject() || !nightLightValue.isObject()) {
      return {
          .status = FileStatus::Damaged,
          .error =
              QStringLiteral("Invalid appearance automation in %1").arg(path),
      };
    }

    const auto automation = automationValue.toObject();
    const auto source = automation.value(QStringLiteral("source"));
    if (!source.isString() ||
        !ConfigValues::isValidAppearanceAutomationSource(source.toString()) ||
        !parseSchedule(automation.value(QStringLiteral("schedule")),
                       state.appearanceAutomation.schedule)) {
      return {
          .status = FileStatus::Damaged,
          .error =
              QStringLiteral("Invalid appearance automation in %1").arg(path),
      };
    }
    state.appearanceAutomation.source = source.toString();

    const auto nightLight = nightLightValue.toObject();
    const auto enabled = nightLight.value(QStringLiteral("enabled"));
    const auto automatic = nightLight.value(QStringLiteral("automatic"));
    const auto nightTemperature =
        nightLight.value(QStringLiteral("nightTemperature"));
    const auto dayTemperature =
        nightLight.value(QStringLiteral("dayTemperature"));
    const auto gradual = nightLight.value(QStringLiteral("gradual"));
    const auto nightTemperatureValue = nightTemperature.toInteger(-1);
    const auto dayTemperatureValue = dayTemperature.toInteger(-1);
    if (!enabled.isBool() || !automatic.isBool() ||
        !parseSchedule(nightLight.value(QStringLiteral("schedule")),
                       state.nightLight.schedule) ||
        !nightTemperature.isDouble() ||
        nightTemperature.toDouble() != nightTemperatureValue ||
        nightTemperatureValue < ConfigValues::minimumNightLightTemperature ||
        nightTemperatureValue > ConfigValues::maximumNightTemperature ||
        !dayTemperature.isDouble() ||
        dayTemperature.toDouble() != dayTemperatureValue ||
        dayTemperatureValue < nightTemperatureValue ||
        dayTemperatureValue > ConfigValues::maximumNightLightTemperature ||
        !gradual.isBool()) {
      return {
          .status = FileStatus::Damaged,
          .error =
              QStringLiteral("Invalid Night Light settings in %1").arg(path),
      };
    }
    state.nightLight.enabled = enabled.toBool();
    state.nightLight.automatic = automatic.toBool();
    state.nightLight.nightTemperature =
        static_cast<quint32>(nightTemperatureValue);
    state.nightLight.dayTemperature = static_cast<quint32>(dayTemperatureValue);
    state.nightLight.gradual = gradual.toBool();
    if (version >= sunsetRoutineFormatVersion) {
      const auto brightness =
          nightLight.value(QStringLiteral("nightBrightness")).toInteger(-1);
      const auto twilight = nightLight.value(QStringLiteral("twilight"));
      if (brightness < ConfigValues::minimumNightLightBrightness ||
          brightness > ConfigValues::maximumNightLightBrightness ||
          !twilight.isBool()) {
        return {
            .status = FileStatus::Damaged,
            .error =
                QStringLiteral("Invalid Night Light settings in %1").arg(path),
        };
      }
      state.nightLight.nightBrightness = static_cast<quint32>(brightness);
      state.nightLight.twilight = twilight.toBool();
    }
  }

  if (version >= launcherFavoritesFormatVersion) {
    const auto favoritesValue =
        object.value(QStringLiteral("launcherFavoriteDesktopIds"));
    if (!favoritesValue.isArray()) {
      return {
          .status = FileStatus::Damaged,
          .error = QStringLiteral("Invalid Launcher favorites in %1").arg(path),
      };
    }

    QStringList favorites;
    const auto array = favoritesValue.toArray();
    favorites.reserve(array.size());
    for (const auto &value : array) {
      if (!value.isString()) {
        return {
            .status = FileStatus::Damaged,
            .error =
                QStringLiteral("Invalid Launcher favorites in %1").arg(path),
        };
      }
      favorites.append(value.toString());
    }
    if (!LauncherFavorites::isValid(favorites)) {
      return {
          .status = FileStatus::Damaged,
          .error = QStringLiteral("Invalid Launcher favorites in %1").arg(path),
      };
    }
    state.launcherFavoriteDesktopIds = std::move(favorites);
  }
  if (version >= searchFormatVersion &&
      (!parseSearchExperience(object.value(QStringLiteral("searchExperience")),
                              state.searchExperience) ||
       !parseSearchFilesystem(object.value(QStringLiteral("searchFilesystem")),
                              version >= advancedSearchFormatVersion,
                              version >= mediaSearchFormatVersion,
                              state.searchFilesystem))) {
    return {
        .status = FileStatus::Damaged,
        .error = QStringLiteral("Invalid Searchd settings in %1").arg(path),
    };
  }
  if (version >= wallpaperFormatVersion) {
    const auto strict = Components::parseStrictJsonObject(
        bytes, {.maximumBytes = maximumSnapshotBytes});
    QString error;
    const auto wallpaper = strict
        ? wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(
              strict.value->value(QStringLiteral("wallpaper")).toObject())
              .toJson(QJsonDocument::Compact)), error)
        : std::nullopt;
    if (!wallpaper) {
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid wallpaper settings in %1").arg(path)};
    }
    state.wallpaper = *wallpaper;
  }
  if (version >= colorsFormatVersion) {
    QString error;
    const auto colors = object.value(QStringLiteral("colors"));
    const auto recents = object.value(QStringLiteral("recentColors"));
    if (!colors.isObject() || !recents.isArray())
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Missing color settings in %1").arg(path)};
    const auto parsedColors = colorConfigFromJson(QString::fromUtf8(
        QJsonDocument(colors.toObject()).toJson(QJsonDocument::Compact)), error);
    const auto parsedRecents = recentColorsFromJson(QString::fromUtf8(
        QJsonDocument(recents.toArray()).toJson(QJsonDocument::Compact)), error);
    if (!parsedColors || !parsedRecents)
      return {.status = FileStatus::Damaged,
              .error = QStringLiteral("Invalid color settings in %1").arg(path)};
    state.colors = *parsedColors;
    state.recentColors = *parsedRecents;
  }
  state.revision = revision;

  return {
      .status = FileStatus::Valid,
      .state = state,
      .legacyWorkspaceSettings =
          object.contains(QStringLiteral("workspaceSwitcher"))
              ? parseLegacyWorkspaceSettings(
                    object.value(QStringLiteral("workspaceSwitcher")))
              : std::nullopt,
      .hadLegacyWorkspaceBlock =
          object.contains(QStringLiteral("workspaceSwitcher")),
      .requiresMigration = version != formatVersion,
      .requiresTimeSecondsPromotion = version < lockLoginFormatVersion,
  };
}

bool writeSnapshot(
    const QString &path, const ConfigState &state,
    const std::optional<LegacyWorkspaceSettings> &legacyWorkspaceSettings,
    QString &error) {
  const auto parent = QFileInfo(path).absolutePath();
  if (!QDir().mkpath(parent)) {
    error =
        QStringLiteral("Cannot create configuration directory %1").arg(parent);
    return false;
  }

  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly)) {
    error = QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
    return false;
  }

  const auto data = serialize(state, legacyWorkspaceSettings);
  if (data.size() > maximumSnapshotBytes) {
    error =
        QStringLiteral("Configuration exceeds the size limit in %1").arg(path);
    file.cancelWriting();
    return false;
  }
  if (file.write(data) != data.size()) {
    error = QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
    file.cancelWriting();
    return false;
  }

  if (!file.commit()) {
    error =
        QStringLiteral("Cannot commit %1: %2").arg(path, file.errorString());
    return false;
  }

  return true;
}

bool rewriteSnapshots(
    const ConfigPaths &paths, const ConfigState &state,
    const std::optional<LegacyWorkspaceSettings> &legacyWorkspaceSettings,
    QString &error) {
  if (!writeSnapshot(paths.recoveryFile, state, legacyWorkspaceSettings,
                     error)) {
    return false;
  }
  return writeSnapshot(paths.activeFile, state, legacyWorkspaceSettings, error);
}

} // namespace

ConfigPaths ConfigPaths::standard() {
  const auto configRoot =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  const auto stateRoot =
      QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);

  return {
      .activeFile =
          QDir(configRoot).filePath(QStringLiteral("hyprshelld/settings.json")),
      .recoveryFile = QDir(stateRoot).filePath(
          QStringLiteral("hyprshelld/settings.last-good.json")),
  };
}

ConfigStore::ConfigStore(ConfigPaths paths) : paths_(std::move(paths)) {}

ConfigLoadResult ConfigStore::load(const LegacyTimeSecondsReader &legacyTimeSecondsReader) const {
  SnapshotInput activeInput, recoveryInput;
  auto active = readSnapshot(paths_.activeFile, activeInput);
  auto recovery = readSnapshot(paths_.recoveryFile, recoveryInput);

  if (active.status == FileStatus::Unsupported) {
    return {.error = active.error};
  }
  if (active.status == FileStatus::Unreadable) {
    return {.error = active.error};
  }
  if (recovery.status == FileStatus::Unsupported) {
    return {.error = recovery.error};
  }
  if (recovery.status == FileStatus::Unreadable) {
    return {.error = recovery.error};
  }

  std::optional<bool> legacyTimeShowSeconds;
  const bool promoteSeconds = active.status == FileStatus::Valid
      ? active.requiresTimeSecondsPromotion
      : recovery.status == FileStatus::Valid ? recovery.requiresTimeSecondsPromotion
      : !activeInput.hasSeparateTimeChoice() && !recoveryInput.hasSeparateTimeChoice();
  if (promoteSeconds && legacyTimeSecondsReader) {
    QString error;
    legacyTimeShowSeconds = legacyTimeSecondsReader(error);
    if (!error.isEmpty()) return {.error = error};
    if (legacyTimeShowSeconds) {
      if (active.requiresTimeSecondsPromotion) active.state.timeShowSeconds = *legacyTimeShowSeconds;
      if (recovery.requiresTimeSecondsPromotion) recovery.state.timeShowSeconds = *legacyTimeShowSeconds;
    }
  }

  if (active.status == FileStatus::Valid) {
    if (active.requiresMigration) {
      QString error;
      if (!rewriteSnapshots(paths_, active.state,
                            active.legacyWorkspaceSettings, error)) {
        return {.error = error};
      }
    } else if (recovery.status != FileStatus::Valid ||
               recovery.requiresMigration || recovery.state != active.state ||
               recovery.legacyWorkspaceSettings !=
                   active.legacyWorkspaceSettings) {
      QString error;
      if (!writeSnapshot(paths_.recoveryFile, active.state,
                         active.legacyWorkspaceSettings, error)) {
        return {.error = error};
      }
    }

    return {
        .success = true,
        .state = active.state,
        .recoveryState = ConfigRecoveryState::Normal,
        .legacyWorkspaceSettings = active.legacyWorkspaceSettings,
        .legacyWorkspaceRetirementPending = active.hadLegacyWorkspaceBlock,
    };
  }

  // A valid active snapshot was handled above. Preserve every damaged
  // input that recovery will overwrite, before replacing either snapshot.
  QList<SnapshotInput *> damaged;
  if (active.status == FileStatus::Damaged) damaged.append(&activeInput);
  if (recovery.status == FileStatus::Damaged) damaged.append(&recoveryInput);
  if (!damaged.isEmpty() && !preserveDamage(paths_, damaged))
    return {.error = QStringLiteral("Cannot preserve damaged configuration")};

  if (recovery.status == FileStatus::Valid) {
    QString error;
    const auto repaired =
        recovery.requiresMigration
            ? rewriteSnapshots(paths_, recovery.state,
                               recovery.legacyWorkspaceSettings, error)
            : writeSnapshot(paths_.activeFile, recovery.state,
                            recovery.legacyWorkspaceSettings, error);
    if (!repaired) {
      return {.error = error};
    }

    return {
        .success = true,
        .state = recovery.state,
        .recoveryState = ConfigRecoveryState::Recovered,
        .legacyWorkspaceSettings = recovery.legacyWorkspaceSettings,
        .legacyWorkspaceRetirementPending = recovery.hadLegacyWorkspaceBlock,
    };
  }

  ConfigState defaults;
  for (const auto *source : damaged) {
    const auto revision = source->revision();
    if (!revision) continue;
    if (*revision == std::numeric_limits<quint64>::max()) {
      // Both snapshots were unusable and their bytes are already preserved.
      // Start a new baseline without overflowing or adopting the other revision.
      defaults.revision = 0;
      break;
    }
    defaults.revision = std::max(defaults.revision, *revision + 1);
  }
  defaults.timeHourCycle = TimePreferences::systemHourCycle();
  defaults.timeShowSeconds = legacyTimeShowSeconds.value_or(false);
  QString error;
  if (!rewriteSnapshots(paths_, defaults, std::nullopt, error)) {
    return {.error = error};
  }

  const auto firstRun = active.status == FileStatus::Missing &&
                        recovery.status == FileStatus::Missing;
  return {
      .success = true,
      .state = defaults,
      .recoveryState = firstRun ? ConfigRecoveryState::Normal
                                : ConfigRecoveryState::Defaulted,
  };
}

bool ConfigStore::persist(
    const ConfigState &current, const ConfigState &next,
    const std::optional<LegacyWorkspaceSettings> &legacyWorkspaceSettings,
    QString &error) const {
  if (!ConfigValues::isValidNightLightBrightness(current.nightLight.nightBrightness) ||
      !ConfigValues::isValidNightLightBrightness(next.nightLight.nightBrightness)) {
    error = QStringLiteral("Invalid Night Light brightness");
    return false;
  }
  if (!ConfigValues::isValidDockIconSize(current.dockIconSize) ||
      !ConfigValues::isValidDockIconSize(next.dockIconSize)) {
    error = QStringLiteral("Invalid dock icon size");
    return false;
  }
  if (!ConfigValues::isValidDockItemSpacing(current.dockItemSpacing) ||
      !ConfigValues::isValidDockItemSpacing(next.dockItemSpacing)) {
    error = QStringLiteral("Invalid dock item spacing");
    return false;
  }
  if (!current.tray.isValid() || !next.tray.isValid()) {
    error = QStringLiteral("Invalid system tray preferences");
    return false;
  }
  if (!isBluetoothAdapterPreference(current.preferredBluetoothAdapter) ||
      !isBluetoothAdapterPreference(next.preferredBluetoothAdapter)) {
    error = QStringLiteral("Invalid Bluetooth adapter preference");
    return false;
  }
  if (!ConfigValues::isValidFrameRailThickness(current.frameRailThickness) ||
      !ConfigValues::isValidFrameRailThickness(next.frameRailThickness)) {
    error = QStringLiteral("Invalid frame rail thickness");
    return false;
  }
  if (!ConfigValues::isValidFrameInnerRadius(current.frameInnerRadius) ||
      !ConfigValues::isValidFrameInnerRadius(next.frameInnerRadius)) {
    error = QStringLiteral("Invalid frame inner corner radius");
    return false;
  }
  if (!DockPin::isValidList(current.dockPinnedDesktopIds) || !DockPin::isValidList(next.dockPinnedDesktopIds)) {
    error = QStringLiteral("Invalid pinned dock application");
    return false;
  }
  if (!validateDisplayLayout(current, error) || !validateDisplayLayout(next, error))
    return false;
  if (!ConfigValues::isValidBarAttachmentMode(current.barAttachmentMode) ||
      !ConfigValues::isValidBarAttachmentMode(next.barAttachmentMode)) {
    error = QStringLiteral("Invalid bar attachment mode");
    return false;
  }
  if (!ConfigValues::isValidMapProvider(current.mapProvider) ||
      !ConfigValues::isValidMapProvider(next.mapProvider)) {
    error = QStringLiteral("Invalid map provider");
    return false;
  }
  if (!ConfigValues::isValidControlStyle(current.controlStyle) ||
      !ConfigValues::isValidControlStyle(next.controlStyle)) {
    error = QStringLiteral("Invalid control style");
    return false;
  }
  if (!isValidSharedTypographyName(current.fontFamily) || !isValidSharedTypographyName(next.fontFamily) ||
      !isValidSharedTypographyName(current.iconTheme) || !isValidSharedTypographyName(next.iconTheme) ||
      !isValidLockLoginConfig(current.lockLogin) || !isValidLockLoginConfig(next.lockLogin)) {
    error = QStringLiteral("Invalid shared Lock & Login preferences");
    return false;
  }
  if (!isValidIdleLockConfig(current.idleLock) || !isValidIdleLockConfig(next.idleLock)) {
    error = QStringLiteral("Invalid automatic locking preferences");
    return false;
  }
  if (!TimePreferences::isValidHourCycle(current.timeHourCycle) ||
      !TimePreferences::isValidLocale(current.timeLocale) ||
      !TimePreferences::isValidHourCycle(next.timeHourCycle) ||
      !TimePreferences::isValidLocale(next.timeLocale)) {
    error = QStringLiteral("Invalid time preferences");
    return false;
  }
  if (!isValidColorConfig(current.colors) || !isValidColorConfig(next.colors) ||
      !isValidRecentColors(current.recentColors) || !isValidRecentColors(next.recentColors)) {
    error = QStringLiteral("Invalid color settings");
    return false;
  }
  if (!isValidWallpaperConfig(current.wallpaper) ||
      !isValidWallpaperConfig(next.wallpaper)) {
    error = QStringLiteral("Invalid wallpaper settings");
    return false;
  }
  if (!LauncherFavorites::isValid(current.launcherFavoriteDesktopIds) ||
      !LauncherFavorites::isValid(next.launcherFavoriteDesktopIds)) {
    error = QStringLiteral("Invalid Launcher favorites");
    return false;
  }
  SearchFilesystemConfig normalizedCurrentFilesystem;
  SearchFilesystemConfig normalizedNextFilesystem;
  if (!SearchSettings::isValidExperience(current.searchExperience) ||
      !SearchSettings::isValidExperience(next.searchExperience) ||
      !SearchSettings::normalizeFilesystem(current.searchFilesystem,
                                           normalizedCurrentFilesystem) ||
      normalizedCurrentFilesystem != current.searchFilesystem ||
      !SearchSettings::normalizeFilesystem(next.searchFilesystem,
                                           normalizedNextFilesystem) ||
      normalizedNextFilesystem != next.searchFilesystem) {
    error = QStringLiteral("Invalid Searchd settings");
    return false;
  }

  if (!writeSnapshot(paths_.recoveryFile, current, legacyWorkspaceSettings,
                     error)) {
    return false;
  }
  if (!writeSnapshot(paths_.activeFile, next, legacyWorkspaceSettings, error)) {
    return false;
  }

  QString recoveryError;
  if (!writeSnapshot(paths_.recoveryFile, next, legacyWorkspaceSettings,
                     recoveryError)) {
    qWarning().noquote() << QStringLiteral(
                                "Failed to refresh recovery settings: %1")
                                .arg(recoveryError);
  }

  return true;
}

bool ConfigStore::retireLegacyWorkspaceSettings(const ConfigState &state,
                                                QString &error) const {
  if (!DockPin::isValidList(state.dockPinnedDesktopIds)) {
    error = QStringLiteral("Invalid pinned dock application");
    return false;
  }
  if (!state.tray.isValid()) {
    error = QStringLiteral("Invalid system tray preferences");
    return false;
  }
  if (!isBluetoothAdapterPreference(state.preferredBluetoothAdapter)) {
    error = QStringLiteral("Invalid Bluetooth adapter preference");
    return false;
  }
  if (!validateDisplayLayout(state, error))
    return false;
  if (!ConfigValues::isValidBarAttachmentMode(state.barAttachmentMode)) {
    error = QStringLiteral("Invalid bar attachment mode");
    return false;
  }
  if (!ConfigValues::isValidMapProvider(state.mapProvider)) {
    error = QStringLiteral("Invalid map provider");
    return false;
  }
  if (!ConfigValues::isValidControlStyle(state.controlStyle)) {
    error = QStringLiteral("Invalid control style");
    return false;
  }
  if (!TimePreferences::isValidHourCycle(state.timeHourCycle) ||
      !TimePreferences::isValidLocale(state.timeLocale)) {
    error = QStringLiteral("Invalid time preferences");
    return false;
  }
  if (!isValidColorConfig(state.colors) || !isValidRecentColors(state.recentColors)) {
    error = QStringLiteral("Invalid color settings");
    return false;
  }
  if (!isValidWallpaperConfig(state.wallpaper)) {
    error = QStringLiteral("Invalid wallpaper settings");
    return false;
  }
  if (!LauncherFavorites::isValid(state.launcherFavoriteDesktopIds)) {
    error = QStringLiteral("Invalid Launcher favorites");
    return false;
  }
  SearchFilesystemConfig normalizedFilesystem;
  if (!SearchSettings::isValidExperience(state.searchExperience) ||
      !SearchSettings::normalizeFilesystem(state.searchFilesystem,
                                           normalizedFilesystem) ||
      normalizedFilesystem != state.searchFilesystem) {
    error = QStringLiteral("Invalid Searchd settings");
    return false;
  }

  if (!writeSnapshot(paths_.recoveryFile, state, std::nullopt, error)) {
    return false;
  }
  return writeSnapshot(paths_.activeFile, state, std::nullopt, error);
}

} // namespace HyprShelld
