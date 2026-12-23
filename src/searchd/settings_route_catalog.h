#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVector>

#include <cstdint>
#include <optional>
#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr qsizetype maximumSettingsRouteCatalogEntries = 96;
inline constexpr qsizetype maximumSettingsRouteQueryCodeUnits = 256;
inline constexpr qsizetype maximumSettingsRouteResults = maximumSettingsRouteCatalogEntries;
inline constexpr qsizetype maximumSettingsRouteIdCodeUnits = 96;
inline constexpr qsizetype maximumSettingsRouteAnchorIdCodeUnits = 64;
inline constexpr qsizetype maximumSettingsRouteTitleCodeUnits = 96;
inline constexpr qsizetype maximumSettingsRouteSubtitleCodeUnits = 256;
inline constexpr qsizetype maximumSettingsRouteIconNameCodeUnits = 64;
inline constexpr qsizetype maximumSettingsRouteKeywords = 24;
inline constexpr qsizetype maximumSettingsRouteKeywordCodeUnits = 64;

// These values are the complete activation boundary. A consumer maps them to
// its own trusted navigation implementation; the catalog never transports a
// QML filename, object path, command, URL, or other executable/free-form
// destination.
enum class SettingsRouteDestination : std::uint8_t {
  Bar,
  Searchd,
  Appearance,
  Input,
  Displays,
  Windows,
  Workspaces,
  Bindings,
  Rules,
  Advanced,
  Components,
  HyprlandOverview,
  HyprlandCatalog,
  InputDevices,
  Environment,
  Permissions,
  Wallpaper,
  Time,
  LockLogin,
  OnlineAccounts,
  Dock,
  Frame,
  Notifications,
  Audio,
  Network,
  Power,
  Bluetooth,
  ScreenSharing,
  Authentication,
  Home,
  Services,
};

// Anchors are closed navigation states, not arbitrary scroll identifiers.
// The UI integration must switch over this enum and reject unknown values.
enum class SettingsRouteAnchor : std::uint8_t {
  None,
  BarWidgets,
  BarTray,
  NetworkIp,
  NetworkFirewall,
  NetworkTraffic,
  NetworkVpn,
  NetworkHotspot,
  NetworkCredentials,
  LockNotificationPrivacy,
  ComponentsMaps,
  ComponentsFiles,
  ComponentsWeather,
  SearchdExperience,
  SearchdOpenFullLauncher,
  SearchdOpenSearchBar,
  SearchdApplications,
  SearchdFilesAndFolders,
  SearchdWeb,
  AppearanceVisuals,
  AppearanceAnimations,
  AppearanceColors,
  AppearanceNightLight,
  AppearanceTypography,
  InputGlobal,
  InputDevices,
  InputGestures,
  InputLayouts,
  DisplayBrightness,
  WindowsDwindle,
  WindowsMaster,
  WindowsScrolling,
  WorkspacesBehavior,
  WorkspaceRules,
  BindingsShortcuts,
  BindingsSubmaps,
  RulesWindow,
  RulesLayer,
  CatalogAppearance,
  CatalogAppearanceAnimations,
  CatalogAppearanceDecoration,
  CatalogAppearanceCursor,
  CatalogInput,
  CatalogInputDefaults,
  CatalogInputGestures,
  CatalogWindows,
  CatalogWindowsGeneral,
  CatalogWindowsLayout,
  CatalogWindowsDwindle,
  CatalogWindowsMaster,
  CatalogWindowsScrolling,
  CatalogWindowsGroup,
  CatalogWindowsLayers,
  CatalogShortcuts,
  CatalogShortcutsBinds,
  CatalogSystem,
  CatalogSystemMisc,
  CatalogSystemRender,
  CatalogSystemXWayland,
  CatalogSystemOpenGl,
  CatalogSystemQuirks,
  CatalogSystemDebug,
  CatalogSystemExperimental,
  CatalogSession,
  CatalogSessionEcosystem,
};

enum class SettingsRouteCatalogStatus : std::uint8_t {
  Ready,
  InvalidManifest,
};

enum class SettingsRouteQueryStatus : std::uint8_t {
  Ready,
  InvalidCatalog,
  InvalidQuery,
  InvalidLimit,
  Cancelled,
};

enum class SettingsRouteMatchClass : std::uint8_t {
  ExactTitle,
  KeywordExact,
  TitlePrefix,
  TitleWordPrefix,
  TitleSubstring,
  KeywordPrefix,
  KeywordSubstring,
  SubtitleWordPrefix,
  SubtitleSubstring,
  RouteIdPrefix,
  RouteIdSubstring,
  OrderedSubsequence,
  Browse,
};

enum class SettingsRouteMatchField : std::uint8_t {
  Title,
  Keyword,
  Subtitle,
  RouteId,
  None,
};

struct SettingsRouteEntry final {
  QString routeId;
  QString anchorId;
  QString title;
  QString subtitle;
  QString iconName;
  QStringList keywords;
  SettingsRouteDestination destination = SettingsRouteDestination::Bar;
  SettingsRouteAnchor anchor = SettingsRouteAnchor::None;
  QString hyprlandModule;

  friend bool operator==(const SettingsRouteEntry &,
                         const SettingsRouteEntry &) = default;
};

struct SettingsRouteMatch final {
  SettingsRouteEntry route;
  SettingsRouteMatchClass matchClass = SettingsRouteMatchClass::Browse;
  SettingsRouteMatchField matchField = SettingsRouteMatchField::None;
  qsizetype matchPosition = 0;
  qsizetype matchSpan = 0;

  friend bool operator==(const SettingsRouteMatch &,
                         const SettingsRouteMatch &) = default;
};

struct SettingsRouteQueryResult final {
  SettingsRouteQueryStatus status = SettingsRouteQueryStatus::Ready;
  QVector<SettingsRouteMatch> matches;

  friend bool operator==(const SettingsRouteQueryResult &,
                         const SettingsRouteQueryResult &) = default;
};

// NFKC + Unicode case folding with whitespace collapsed to one ASCII space.
// An empty return is also the normalized form of a valid blank query; use
// isValidSettingsRouteQuery() when validity must be distinguished.
[[nodiscard]] QString normalizeSettingsRouteQuery(QStringView query);
[[nodiscard]] bool isValidSettingsRouteQuery(QStringView query);

class SettingsRouteCatalog final {
public:
  [[nodiscard]] static const SettingsRouteCatalog &builtIn();

  [[nodiscard]] SettingsRouteCatalogStatus status() const;
  [[nodiscard]] QString validationError() const;
  [[nodiscard]] const QVector<SettingsRouteEntry> &entries() const;

  // Route IDs and anchors are exact, case-sensitive authored identifiers.
  // Supplying no anchor only resolves a top-level entry whose anchor is None.
  [[nodiscard]] std::optional<SettingsRouteEntry>
  exactRoute(QStringView routeId, QStringView anchorId = {}) const;

  // Blank normalized text is a deterministic authored-order browse. Search
  // is entirely local and checks cancellation before and during matching.
  [[nodiscard]] SettingsRouteQueryResult
  query(QStringView query, qsizetype limit = 32,
        std::stop_token stopToken = {}) const;

private:
  explicit SettingsRouteCatalog(QVector<SettingsRouteEntry> entries);

  QVector<SettingsRouteEntry> entries_;
  SettingsRouteCatalogStatus status_ =
      SettingsRouteCatalogStatus::InvalidManifest;
  QString validationError_;

  friend class SettingsRouteCatalogTestAccess;
};

} // namespace HyprShelld::Searchd
