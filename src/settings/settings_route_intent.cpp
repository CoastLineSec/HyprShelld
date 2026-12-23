#include "settings_route_intent.h"

#include "component/component_configuration.h"

#include <QCommandLineOption>
#include <QCommandLineParser>

#include <utility>

namespace HyprShelld::Settings {
namespace {

[[nodiscard]] std::optional<QString>
destinationToken(const Searchd::SettingsRouteDestination destination) {
  using Destination = Searchd::SettingsRouteDestination;
  switch (destination) {
  case Destination::Home:
    return QStringLiteral("home");
  case Destination::Services:
    return QStringLiteral("services");
  case Destination::Authentication:
    return QStringLiteral("authentication");
  case Destination::ScreenSharing:
    return QStringLiteral("screen-sharing");
  case Destination::Bluetooth:
    return QStringLiteral("bluetooth");
  case Destination::Power:
    return QStringLiteral("power");
  case Destination::Network:
    return QStringLiteral("network");
  case Destination::Audio:
    return QStringLiteral("audio");
  case Destination::Notifications:
    return QStringLiteral("notifications");
  case Destination::Frame:
    return QStringLiteral("frame");
  case Destination::Dock:
    return QStringLiteral("dock");
  case Destination::Bar:
    return QStringLiteral("bar");
  case Destination::Searchd:
    return QStringLiteral("searchd");
  case Destination::Appearance:
    return QStringLiteral("appearance");
  case Destination::Wallpaper:
    return QStringLiteral("wallpaper");
  case Destination::Time:
    return QStringLiteral("time");
  case Destination::LockLogin:
    return QStringLiteral("lock-login");
  case Destination::OnlineAccounts:
    return QStringLiteral("online-accounts");
  case Destination::Input:
    return QStringLiteral("input");
  case Destination::Displays:
    return QStringLiteral("displays");
  case Destination::Windows:
    return QStringLiteral("windows");
  case Destination::Workspaces:
    return QStringLiteral("workspaces");
  case Destination::Bindings:
    return QStringLiteral("bindings");
  case Destination::Rules:
    return QStringLiteral("rules");
  case Destination::Advanced:
    return QStringLiteral("advanced");
  case Destination::Components:
    return QStringLiteral("components");
  case Destination::HyprlandOverview:
    return QStringLiteral("hyprland-overview");
  case Destination::HyprlandCatalog:
    return QStringLiteral("hyprland-catalog");
  case Destination::InputDevices:
    return QStringLiteral("input-devices");
  case Destination::Environment:
    return QStringLiteral("environment");
  case Destination::Permissions:
    return QStringLiteral("permissions");
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<QString>
anchorToken(const Searchd::SettingsRouteAnchor anchor) {
  using Anchor = Searchd::SettingsRouteAnchor;
  switch (anchor) {
  case Anchor::None:
    return QString{};
  case Anchor::LockNotificationPrivacy:
    return QStringLiteral("notification-privacy");
  case Anchor::NetworkCredentials:
    return QStringLiteral("credentials");
  case Anchor::ComponentsWeather:
    return QStringLiteral("weather");
  case Anchor::BarWidgets:
    return QStringLiteral("widgets");
  case Anchor::BarTray:
    return QStringLiteral("tray");
  case Anchor::AppearanceTypography:
    return QStringLiteral("typography");
  case Anchor::DisplayBrightness:
    return QStringLiteral("brightness");
  case Anchor::InputLayouts:
    return QStringLiteral("layouts");
  case Anchor::CatalogWindowsLayers:
    return QStringLiteral("catalog-windows-layers");
  case Anchor::NetworkIp:
    return QStringLiteral("ip");
  case Anchor::NetworkFirewall:
    return QStringLiteral("firewall");
  case Anchor::NetworkTraffic:
    return QStringLiteral("traffic");
  case Anchor::NetworkVpn:
    return QStringLiteral("vpn");
  case Anchor::ComponentsFiles:
    return QStringLiteral("files");
  case Anchor::ComponentsMaps:
    return QStringLiteral("maps");
  case Anchor::NetworkHotspot:
    return QStringLiteral("hotspot");
  case Anchor::SearchdExperience:
    return QStringLiteral("experience");
  case Anchor::SearchdOpenFullLauncher:
    return QStringLiteral("open-full-launcher");
  case Anchor::SearchdOpenSearchBar:
    return QStringLiteral("open-search-bar");
  case Anchor::SearchdApplications:
    return QStringLiteral("applications");
  case Anchor::SearchdFilesAndFolders:
    return QStringLiteral("files-and-folders");
  case Anchor::SearchdWeb:
    return QStringLiteral("web");
  case Anchor::AppearanceVisuals:
    return QStringLiteral("visuals");
  case Anchor::AppearanceAnimations:
    return QStringLiteral("animations");
  case Anchor::AppearanceColors:
    return QStringLiteral("colors");
  case Anchor::AppearanceNightLight:
    return QStringLiteral("night-light");
  case Anchor::InputGlobal:
    return QStringLiteral("global");
  case Anchor::InputDevices:
    return QStringLiteral("devices");
  case Anchor::InputGestures:
    return QStringLiteral("gestures");
  case Anchor::WindowsDwindle:
    return QStringLiteral("dwindle");
  case Anchor::WindowsMaster:
    return QStringLiteral("master");
  case Anchor::WindowsScrolling:
    return QStringLiteral("scrolling");
  case Anchor::WorkspacesBehavior:
    return QStringLiteral("behavior");
  case Anchor::WorkspaceRules:
    return QStringLiteral("workspace-rules");
  case Anchor::BindingsShortcuts:
    return QStringLiteral("shortcuts");
  case Anchor::BindingsSubmaps:
    return QStringLiteral("submaps");
  case Anchor::RulesWindow:
    return QStringLiteral("window-rules");
  case Anchor::RulesLayer:
    return QStringLiteral("layer-rules");
  case Anchor::CatalogAppearance:
    return QStringLiteral("catalog-appearance");
  case Anchor::CatalogAppearanceAnimations:
    return QStringLiteral("catalog-appearance-animations");
  case Anchor::CatalogAppearanceDecoration:
    return QStringLiteral("catalog-appearance-decoration");
  case Anchor::CatalogAppearanceCursor:
    return QStringLiteral("catalog-appearance-cursor");
  case Anchor::CatalogInput:
    return QStringLiteral("catalog-input");
  case Anchor::CatalogInputDefaults:
    return QStringLiteral("catalog-input-defaults");
  case Anchor::CatalogInputGestures:
    return QStringLiteral("catalog-input-gestures");
  case Anchor::CatalogWindows:
    return QStringLiteral("catalog-windows");
  case Anchor::CatalogWindowsGeneral:
    return QStringLiteral("catalog-windows-general");
  case Anchor::CatalogWindowsLayout:
    return QStringLiteral("catalog-windows-layout");
  case Anchor::CatalogWindowsDwindle:
    return QStringLiteral("catalog-windows-dwindle");
  case Anchor::CatalogWindowsMaster:
    return QStringLiteral("catalog-windows-master");
  case Anchor::CatalogWindowsScrolling:
    return QStringLiteral("catalog-windows-scrolling");
  case Anchor::CatalogWindowsGroup:
    return QStringLiteral("catalog-windows-group");
  case Anchor::CatalogShortcuts:
    return QStringLiteral("catalog-shortcuts");
  case Anchor::CatalogShortcutsBinds:
    return QStringLiteral("catalog-shortcuts-binds");
  case Anchor::CatalogSystem:
    return QStringLiteral("catalog-system");
  case Anchor::CatalogSystemMisc:
    return QStringLiteral("catalog-system-misc");
  case Anchor::CatalogSystemRender:
    return QStringLiteral("catalog-system-render");
  case Anchor::CatalogSystemXWayland:
    return QStringLiteral("catalog-system-xwayland");
  case Anchor::CatalogSystemOpenGl:
    return QStringLiteral("catalog-system-opengl");
  case Anchor::CatalogSystemQuirks:
    return QStringLiteral("catalog-system-quirks");
  case Anchor::CatalogSystemDebug:
    return QStringLiteral("catalog-system-debug");
  case Anchor::CatalogSystemExperimental:
    return QStringLiteral("catalog-system-experimental");
  case Anchor::CatalogSession:
    return QStringLiteral("catalog-session");
  case Anchor::CatalogSessionEcosystem:
    return QStringLiteral("catalog-session-ecosystem");
  }
  return std::nullopt;
}

[[nodiscard]] SettingsCommandLineResult errorResult(QString message) {
  return {
      .action = SettingsCommandLineAction::Error,
      .route = std::nullopt,
      .message = std::move(message),
  };
}

} // namespace

std::optional<SettingsRouteIntent>
resolveSettingsRouteIntent(const QStringView routeId,
                           const QStringView anchorId) {
  const auto &catalog = Searchd::SettingsRouteCatalog::builtIn();
  const auto route = catalog.exactRoute(routeId, anchorId);
  if (!route)
    return std::nullopt;

  const auto destination = destinationToken(route->destination);
  const auto anchor = anchorToken(route->anchor);
  if (!destination || !anchor || *anchor != route->anchorId)
    return std::nullopt;

  return SettingsRouteIntent{
      .destination = route->destination,
      .anchor = route->anchor,
      .destinationToken = *destination,
      .anchorToken = *anchor,
      .powerWidgetId = {},
  };
}

SettingsCommandLineResult
parseSettingsCommandLine(const QStringList &arguments) {
  if (arguments.isEmpty())
    return errorResult(QStringLiteral("The executable name is missing."));

  QCommandLineParser parser;
  parser.setApplicationDescription(
      QStringLiteral("Configure HyprShelld and managed Hyprland settings."));
  const auto helpOption = parser.addHelpOption();
  const QCommandLineOption routeOption(
      QStringList{QStringLiteral("route")},
      QStringLiteral("Open an authored Settings route."),
      QStringLiteral("routeId"));
  const QCommandLineOption anchorOption(
      QStringList{QStringLiteral("anchor")},
      QStringLiteral("Select the route's exact authored anchor."),
      QStringLiteral("anchorId"));
  parser.addOption(routeOption);
  parser.addOption(anchorOption);
  const QCommandLineOption powerWidgetOption(
      QStringLiteral("power-widget"), QStringLiteral("Select a Power widget placement."),
      QStringLiteral("instanceId"));
  parser.addOption(powerWidgetOption);

  if (!parser.parse(arguments))
    return errorResult(parser.errorText());
  if (parser.isSet(helpOption)) {
    return {
        .action = SettingsCommandLineAction::ShowHelp,
        .route = std::nullopt,
        .message = parser.helpText(),
    };
  }
  if (!parser.positionalArguments().isEmpty()) {
    return errorResult(
        QStringLiteral("Unexpected positional arguments are not supported."));
  }

  const auto routeValues = parser.values(routeOption);
  const auto anchorValues = parser.values(anchorOption);
  const auto widgetIds = parser.values(powerWidgetOption);
  if (!widgetIds.isEmpty()
      && (widgetIds.size() != 1 || routeValues != QStringList{QStringLiteral("settings.power")}
          || widgetIds.first().size() != 36 || !Components::isLowercaseUuidV4(widgetIds.first()))) {
    return errorResult(QStringLiteral("--power-widget requires settings.power and one lowercase version 4 UUID."));
  }
  if (routeValues.size() > 1)
    return errorResult(QStringLiteral("The --route option may be used once."));
  if (anchorValues.size() > 1) {
    return errorResult(QStringLiteral("The --anchor option may be used once."));
  }
  if (routeValues.isEmpty()) {
    if (!anchorValues.isEmpty()) {
      return errorResult(
          QStringLiteral("The --anchor option requires --route."));
    }
    return {
        .action = SettingsCommandLineAction::Launch,
        .route = std::nullopt,
        .message = {},
    };
  }

  const QString anchor =
      anchorValues.isEmpty() ? QString{} : anchorValues.constFirst();
  auto intent =
      resolveSettingsRouteIntent(routeValues.constFirst(), anchor);
  if (!intent) {
    return errorResult(
        QStringLiteral("Unknown Settings route or anchor pair."));
  }
  intent->powerWidgetId = widgetIds.value(0);
  return {
      .action = SettingsCommandLineAction::Launch,
      .route = intent,
      .message = {},
  };
}

} // namespace HyprShelld::Settings
