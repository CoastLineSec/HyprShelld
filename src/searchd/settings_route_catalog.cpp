#include "settings_route_catalog.h"

#include <QChar>
#include <QSet>

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace HyprShelld::Searchd {
namespace {

using Scalars = QList<uint>;

struct Candidate final {
  const SettingsRouteEntry *entry = nullptr;
  SettingsRouteMatchClass matchClass = SettingsRouteMatchClass::Browse;
  SettingsRouteMatchField matchField = SettingsRouteMatchField::None;
  qsizetype position = 0;
  qsizetype span = 0;
  qsizetype fieldLength = 0;
  qsizetype keywordOrdinal = std::numeric_limits<qsizetype>::max();
  qsizetype authoredOrdinal = 0;
};

[[nodiscard]] bool hasWellFormedUtf16(const QStringView text) {
  for (qsizetype index = 0; index < text.size(); ++index) {
    const auto unit = text.at(index).unicode();
    if (unit >= 0xd800U && unit <= 0xdbffU) {
      if (index + 1 >= text.size())
        return false;
      const auto next = text.at(index + 1).unicode();
      if (next < 0xdc00U || next > 0xdfffU)
        return false;
      ++index;
      continue;
    }
    if (unit >= 0xdc00U && unit <= 0xdfffU)
      return false;
  }
  return true;
}

[[nodiscard]] bool isUnsafeControl(const uint scalar) {
  if (scalar == 0U)
    return true;
  const auto category = QChar::category(static_cast<char32_t>(scalar));
  return category == QChar::Other_Control &&
         !QChar::isSpace(static_cast<char32_t>(scalar));
}

[[nodiscard]] bool hasUnsafeControl(const QStringView text) {
  if (!hasWellFormedUtf16(text))
    return true;
  for (const auto scalar : text.toString().toUcs4()) {
    if (isUnsafeControl(scalar))
      return true;
  }
  return false;
}

[[nodiscard]] bool isSingleLineDisplayText(const QStringView text) {
  if (text.isEmpty() || hasUnsafeControl(text))
    return false;
  for (const auto scalar : text.toString().toUcs4()) {
    const auto category = QChar::category(static_cast<char32_t>(scalar));
    if (QChar::isSpace(static_cast<char32_t>(scalar)) && scalar != U' ')
      return false;
    if (category == QChar::Separator_Line ||
        category == QChar::Separator_Paragraph) {
      return false;
    }
  }
  return text == text.trimmed();
}

[[nodiscard]] bool isAsciiAlphaNumeric(const QChar character) {
  const auto value = character.unicode();
  return (value >= 'a' && value <= 'z') || (value >= '0' && value <= '9');
}

[[nodiscard]] bool isLowerAsciiIdentifier(const QStringView text,
                                          const bool allowDot) {
  if (text.isEmpty())
    return false;
  bool previousWasSeparator = true;
  for (const auto character : text) {
    if (isAsciiAlphaNumeric(character)) {
      previousWasSeparator = false;
      continue;
    }
    const auto value = character.unicode();
    const bool separator = value == '-' || (allowDot && value == '.');
    if (!separator || previousWasSeparator)
      return false;
    previousWasSeparator = true;
  }
  return !previousWasSeparator;
}

[[nodiscard]] bool isRouteId(const QStringView value) {
  return value.startsWith(u"settings.") &&
         value.size() <= maximumSettingsRouteIdCodeUnits &&
         isLowerAsciiIdentifier(value, true);
}

[[nodiscard]] bool isAnchorId(const QStringView value) {
  return value.size() <= maximumSettingsRouteAnchorIdCodeUnits &&
         isLowerAsciiIdentifier(value, false);
}

[[nodiscard]] bool isIconName(const QStringView value) {
  return value.size() <= maximumSettingsRouteIconNameCodeUnits &&
         isLowerAsciiIdentifier(value, false);
}

[[nodiscard]] bool isKnownDestination(const SettingsRouteDestination value) {
  switch (value) {
  case SettingsRouteDestination::Home:
  case SettingsRouteDestination::Services:
  case SettingsRouteDestination::Network:
  case SettingsRouteDestination::Authentication:
  case SettingsRouteDestination::ScreenSharing:
  case SettingsRouteDestination::Bluetooth:
  case SettingsRouteDestination::Power:
  case SettingsRouteDestination::Audio:
  case SettingsRouteDestination::Notifications:
  case SettingsRouteDestination::Frame:
  case SettingsRouteDestination::Dock:
  case SettingsRouteDestination::Bar:
  case SettingsRouteDestination::Wallpaper:
  case SettingsRouteDestination::Time:
  case SettingsRouteDestination::LockLogin:
  case SettingsRouteDestination::OnlineAccounts:
  case SettingsRouteDestination::Searchd:
  case SettingsRouteDestination::Appearance:
  case SettingsRouteDestination::Input:
  case SettingsRouteDestination::Displays:
  case SettingsRouteDestination::Windows:
  case SettingsRouteDestination::Workspaces:
  case SettingsRouteDestination::Bindings:
  case SettingsRouteDestination::Rules:
  case SettingsRouteDestination::Advanced:
  case SettingsRouteDestination::Components:
  case SettingsRouteDestination::HyprlandOverview:
  case SettingsRouteDestination::HyprlandCatalog:
  case SettingsRouteDestination::InputDevices:
  case SettingsRouteDestination::Environment:
  case SettingsRouteDestination::Permissions:
    return true;
  }
  return false;
}

[[nodiscard]] QStringView expectedAnchorId(const SettingsRouteAnchor anchor) {
  switch (anchor) {
  case SettingsRouteAnchor::None:
    return {};
  case SettingsRouteAnchor::LockNotificationPrivacy:
    return u"notification-privacy";
  case SettingsRouteAnchor::NetworkCredentials:
    return u"credentials";
  case SettingsRouteAnchor::ComponentsWeather:
    return u"weather";
  case SettingsRouteAnchor::BarWidgets:
    return u"widgets";
  case SettingsRouteAnchor::BarTray:
    return u"tray";
  case SettingsRouteAnchor::AppearanceTypography:
    return u"typography";
  case SettingsRouteAnchor::DisplayBrightness:
    return u"brightness";
  case SettingsRouteAnchor::InputLayouts:
    return u"layouts";
  case SettingsRouteAnchor::CatalogWindowsLayers:
    return u"catalog-windows-layers";
  case SettingsRouteAnchor::NetworkIp:
    return u"ip";
  case SettingsRouteAnchor::NetworkFirewall:
    return u"firewall";
  case SettingsRouteAnchor::NetworkTraffic:
    return u"traffic";
  case SettingsRouteAnchor::NetworkVpn:
    return u"vpn";
  case SettingsRouteAnchor::ComponentsFiles:
    return u"files";
  case SettingsRouteAnchor::ComponentsMaps:
    return u"maps";
  case SettingsRouteAnchor::NetworkHotspot:
    return u"hotspot";
  case SettingsRouteAnchor::SearchdExperience:
    return u"experience";
  case SettingsRouteAnchor::SearchdOpenFullLauncher:
    return u"open-full-launcher";
  case SettingsRouteAnchor::SearchdOpenSearchBar:
    return u"open-search-bar";
  case SettingsRouteAnchor::SearchdApplications:
    return u"applications";
  case SettingsRouteAnchor::SearchdFilesAndFolders:
    return u"files-and-folders";
  case SettingsRouteAnchor::SearchdWeb:
    return u"web";
  case SettingsRouteAnchor::AppearanceVisuals:
    return u"visuals";
  case SettingsRouteAnchor::AppearanceAnimations:
    return u"animations";
  case SettingsRouteAnchor::AppearanceColors:
    return u"colors";
  case SettingsRouteAnchor::AppearanceNightLight:
    return u"night-light";
  case SettingsRouteAnchor::InputGlobal:
    return u"global";
  case SettingsRouteAnchor::InputDevices:
    return u"devices";
  case SettingsRouteAnchor::InputGestures:
    return u"gestures";
  case SettingsRouteAnchor::WindowsDwindle:
    return u"dwindle";
  case SettingsRouteAnchor::WindowsMaster:
    return u"master";
  case SettingsRouteAnchor::WindowsScrolling:
    return u"scrolling";
  case SettingsRouteAnchor::WorkspacesBehavior:
    return u"behavior";
  case SettingsRouteAnchor::WorkspaceRules:
    return u"workspace-rules";
  case SettingsRouteAnchor::BindingsShortcuts:
    return u"shortcuts";
  case SettingsRouteAnchor::BindingsSubmaps:
    return u"submaps";
  case SettingsRouteAnchor::RulesWindow:
    return u"window-rules";
  case SettingsRouteAnchor::RulesLayer:
    return u"layer-rules";
  case SettingsRouteAnchor::CatalogAppearance:
    return u"catalog-appearance";
  case SettingsRouteAnchor::CatalogAppearanceAnimations:
    return u"catalog-appearance-animations";
  case SettingsRouteAnchor::CatalogAppearanceDecoration:
    return u"catalog-appearance-decoration";
  case SettingsRouteAnchor::CatalogAppearanceCursor:
    return u"catalog-appearance-cursor";
  case SettingsRouteAnchor::CatalogInput:
    return u"catalog-input";
  case SettingsRouteAnchor::CatalogInputDefaults:
    return u"catalog-input-defaults";
  case SettingsRouteAnchor::CatalogInputGestures:
    return u"catalog-input-gestures";
  case SettingsRouteAnchor::CatalogWindows:
    return u"catalog-windows";
  case SettingsRouteAnchor::CatalogWindowsGeneral:
    return u"catalog-windows-general";
  case SettingsRouteAnchor::CatalogWindowsLayout:
    return u"catalog-windows-layout";
  case SettingsRouteAnchor::CatalogWindowsDwindle:
    return u"catalog-windows-dwindle";
  case SettingsRouteAnchor::CatalogWindowsMaster:
    return u"catalog-windows-master";
  case SettingsRouteAnchor::CatalogWindowsScrolling:
    return u"catalog-windows-scrolling";
  case SettingsRouteAnchor::CatalogWindowsGroup:
    return u"catalog-windows-group";
  case SettingsRouteAnchor::CatalogShortcuts:
    return u"catalog-shortcuts";
  case SettingsRouteAnchor::CatalogShortcutsBinds:
    return u"catalog-shortcuts-binds";
  case SettingsRouteAnchor::CatalogSystem:
    return u"catalog-system";
  case SettingsRouteAnchor::CatalogSystemMisc:
    return u"catalog-system-misc";
  case SettingsRouteAnchor::CatalogSystemRender:
    return u"catalog-system-render";
  case SettingsRouteAnchor::CatalogSystemXWayland:
    return u"catalog-system-xwayland";
  case SettingsRouteAnchor::CatalogSystemOpenGl:
    return u"catalog-system-opengl";
  case SettingsRouteAnchor::CatalogSystemQuirks:
    return u"catalog-system-quirks";
  case SettingsRouteAnchor::CatalogSystemDebug:
    return u"catalog-system-debug";
  case SettingsRouteAnchor::CatalogSystemExperimental:
    return u"catalog-system-experimental";
  case SettingsRouteAnchor::CatalogSession:
    return u"catalog-session";
  case SettingsRouteAnchor::CatalogSessionEcosystem:
    return u"catalog-session-ecosystem";
  }
  return {};
}

[[nodiscard]] bool anchorAllowed(const SettingsRouteDestination destination,
                                 const SettingsRouteAnchor anchor) {
  if (anchor == SettingsRouteAnchor::None)
    return true;
  switch (destination) {
  case SettingsRouteDestination::Bar:
    return anchor == SettingsRouteAnchor::BarWidgets ||
           anchor == SettingsRouteAnchor::BarTray;
  case SettingsRouteDestination::Searchd:
    return anchor >= SettingsRouteAnchor::SearchdExperience &&
           anchor <= SettingsRouteAnchor::SearchdWeb;
  case SettingsRouteDestination::Appearance:
    return anchor >= SettingsRouteAnchor::AppearanceVisuals &&
           anchor <= SettingsRouteAnchor::AppearanceTypography;
  case SettingsRouteDestination::Input:
    return anchor >= SettingsRouteAnchor::InputGlobal &&
           anchor <= SettingsRouteAnchor::InputLayouts;
  case SettingsRouteDestination::Displays:
    return anchor == SettingsRouteAnchor::DisplayBrightness;
  case SettingsRouteDestination::Windows:
    return anchor >= SettingsRouteAnchor::WindowsDwindle &&
           anchor <= SettingsRouteAnchor::WindowsScrolling;
  case SettingsRouteDestination::Workspaces:
    return anchor >= SettingsRouteAnchor::WorkspacesBehavior &&
           anchor <= SettingsRouteAnchor::WorkspaceRules;
  case SettingsRouteDestination::Bindings:
    return anchor >= SettingsRouteAnchor::BindingsShortcuts &&
           anchor <= SettingsRouteAnchor::BindingsSubmaps;
  case SettingsRouteDestination::Rules:
    return anchor >= SettingsRouteAnchor::RulesWindow &&
           anchor <= SettingsRouteAnchor::RulesLayer;
  case SettingsRouteDestination::HyprlandCatalog:
    return anchor >= SettingsRouteAnchor::CatalogAppearance &&
           anchor <= SettingsRouteAnchor::CatalogSessionEcosystem;
  case SettingsRouteDestination::Components:
    return anchor >= SettingsRouteAnchor::ComponentsMaps &&
           anchor <= SettingsRouteAnchor::ComponentsWeather;
  case SettingsRouteDestination::LockLogin:
    return anchor == SettingsRouteAnchor::LockNotificationPrivacy;
  case SettingsRouteDestination::Network:
    return anchor >= SettingsRouteAnchor::NetworkIp &&
           anchor <= SettingsRouteAnchor::NetworkCredentials;
  case SettingsRouteDestination::Home:
  case SettingsRouteDestination::Services:
  case SettingsRouteDestination::Authentication:
  case SettingsRouteDestination::ScreenSharing:
  case SettingsRouteDestination::Bluetooth:
  case SettingsRouteDestination::Power:
  case SettingsRouteDestination::Audio:
  case SettingsRouteDestination::Notifications:
  case SettingsRouteDestination::Frame:
  case SettingsRouteDestination::Dock:
  case SettingsRouteDestination::Wallpaper:
  case SettingsRouteDestination::Time:
  case SettingsRouteDestination::OnlineAccounts:
  case SettingsRouteDestination::Advanced:
  case SettingsRouteDestination::HyprlandOverview:
  case SettingsRouteDestination::InputDevices:
  case SettingsRouteDestination::Environment:
  case SettingsRouteDestination::Permissions:
    return false;
  }
  return false;
}

[[nodiscard]] SettingsRouteEntry
entry(QString routeId, QString anchorId, QString title, QString subtitle,
      QString iconName, QStringList keywords,
      const SettingsRouteDestination destination,
      const SettingsRouteAnchor anchor, QString module) {
  return {
      .routeId = std::move(routeId),
      .anchorId = std::move(anchorId),
      .title = std::move(title),
      .subtitle = std::move(subtitle),
      .iconName = std::move(iconName),
      .keywords = std::move(keywords),
      .destination = destination,
      .anchor = anchor,
      .hyprlandModule = std::move(module),
  };
}

[[nodiscard]] QVector<SettingsRouteEntry> authoredEntries() {
  using D = SettingsRouteDestination;
  using A = SettingsRouteAnchor;
  QVector<SettingsRouteEntry> result;
  result.reserve(maximumSettingsRouteCatalogEntries);

  const auto add = [&result](const char *routeId, const char *anchorId,
                             const char *title, const char *subtitle,
                             const char *iconName,
                             std::initializer_list<const char *> keywords,
                             const D destination, const A anchor = A::None,
                             const char *module = "") {
    QStringList keywordList;
    keywordList.reserve(static_cast<qsizetype>(keywords.size()));
    for (const auto *keyword : keywords)
      keywordList.append(QString::fromUtf8(keyword));
    result.append(entry(QString::fromLatin1(routeId),
                        QString::fromLatin1(anchorId), QString::fromUtf8(title),
                        QString::fromUtf8(subtitle),
                        QString::fromLatin1(iconName), std::move(keywordList),
                        destination, anchor, QString::fromLatin1(module)));
  };

  // Sidebar destinations and the four dedicated Hyprland subpages reachable
  // from Main.qml. The former legacy reference page is intentionally omitted:
  // it is not a current visible navigation destination.
  add("settings.bar", "", "Bar",
      "Choose bar placement, spacing, border, and workspace preferences.",
      "preferences-desktop",
      {"panel", "shell border", "spacing", "bar attachment", "bar visibility",
       "always attached", "floating bar", "auto hide bar", "autohide bar"},
      D::Bar);
  add("settings.dock", "", "Dock",
      "Choose a display, edge, visibility and pinned applications.",
      "preferences-desktop", {"show dock", "bottom dock", "pin", "pinned apps",
       "auto hide", "autohide", "auto-hide", "hide dock", "dock visibility",
       "dock position", "maximized", "taskbar"}, D::Dock);
  add("settings.frame", "", "Frame",
      "Join the bar and dock around each display.",
      "preferences-desktop", {"connected frame", "screen edges", "rail thickness", "inner corner radius"}, D::Frame);
  add("settings.notifications", "", "Notifications",
      "Choose whether to keep expired notifications for this session.",
      "preferences-desktop-notification", {"session history", "notification history", "expired notifications", "alerts"}, D::Notifications);
  add("settings.network", "", "Network",
      "Manage Wi-Fi, Ethernet and network profiles.",
      "network-wireless", {"wifi", "wi-fi", "wireless", "ethernet", "internet", "connections", "radio", "hidden network", "saved network", "auto-connect", "forget", "firewall", "firewalld", "IPv4", "IPv6", "DNS", "DHCP", "static address", "gateway", "routes", "network connections", "ssh"},
      D::Network);
  add("settings.network.ip", "ip", "IP and DNS",
      "Set addresses, DNS servers and routes.", "network-wired",
      {"DHCP", "gateway"}, D::Network, A::NetworkIp);
  add("settings.network.firewall", "firewall", "Firewall",
      "Manage incoming services and application access.", "security-high",
      {"firewalld", "incoming connections"}, D::Network, A::NetworkFirewall);
  add("settings.network.traffic", "traffic", "Network performance and usage",
      "See live traffic and manage usage history.", "network-transmit-receive",
      {"bandwidth", "statistics"}, D::Network, A::NetworkTraffic);
  add("settings.network.vpn", "vpn", "VPN connections",
      "Connect to or configure a virtual private network.", "network-vpn",
      {"wireguard", "tunnel"}, D::Network, A::NetworkVpn);
  add("settings.network.hotspot", "hotspot", "Wi-Fi hotspot",
      "Share a connection over Wi-Fi.", "network-wireless",
      {"tethering", "access point"}, D::Network, A::NetworkHotspot);
  add("settings.bluetooth", "", "Bluetooth",
      "Choose a Bluetooth adapter and pair, connect, rename or forget devices.", "preferences-system-bluetooth",
      {"bluetooth adapter", "bluetooth radio", "bluez", "paired devices", "connect bluetooth device",
       "disconnect bluetooth device", "pair a new device", "pair bluetooth device", "bluetooth discovery",
       "scan for devices", "bluetooth power", "rename bluetooth device", "forget bluetooth device",
       "unpair", "bluetooth battery", "trust bluetooth device", "trusted devices", "revoke trust",
       "block bluetooth device", "unblock bluetooth device", "blocked devices", "discoverable",
       "bluetooth visibility", "bluetooth name"}, D::Bluetooth);
  add("settings.screen-sharing", "", "Screen sharing",
      "Check screen sharing, screenshots and file dialogs.", "video-display",
      {"screencast", "screen capture", "screenshot", "desktop portal", "xdg-desktop-portal-hyprland",
       "share screen", "file chooser", "screen recording", "video call"}, D::ScreenSharing);
  add("settings.authentication", "", "Authentication",
      "Check Polkit and the graphical authentication agent. Fingerprint enrollment is unavailable here.", "security-high",
      {"polkit", "hyprpolkitagent", "authentication agent", "authorization", "password prompt", "fingerprint"},
      D::Authentication);
  add("settings.power", "", "Power",
      "Manage battery health, charging and power profiles.", "system-shutdown",
      {"battery", "power profile", "power saver", "balanced", "performance", "low battery", "critical battery",
       "battery warnings", "battery notifications", "battery charge limit", "charging threshold",
       "battery health", "design capacity", "cycle count", "shutdown", "shut down",
       "log out", "logout", "restart", "reboot", "suspend", "hibernate", "power menu", "hyprshutdown"}, D::Power);
  add("settings.audio", "", "Audio",
      "Manage speakers, microphones, device names and playback levels.",
      "preferences-desktop-sound", {"sound", "volume", "microphone", "speakers", "mono", "hide device", "rename device"},
      D::Audio);
  add("settings.searchd", "", "Search & launcher",
      "Shape the Full launcher and Search bar providers and preferences.",
      "system-search", {"launcher", "search bar", "favorites", "web search", "searchd"},
      D::Searchd);
  add("settings.appearance", "", "Appearance",
      "Choose shell colors and configure Hyprland window visuals and motion.",
      "preferences-desktop-theme",
      {"theme", "application themes", "system theme", "desktop preference",
       "dark mode", "light mode", "night light", "light and dark", "control style", "hyprtoolkit"},
      D::Appearance);
  add("settings.time", "", "Date & time",
      "Set the clock, time zone, seconds and regional defaults, or share time format with compatible apps.",
      "preferences-system-time",
      {"clock", "12 hour", "24 hour", "AM PM", "leading zero",
       "hour format", "show seconds",
       "time zone", "timezone", "automatic time zone", "daylight saving", "world map",
       "network time", "set time automatically", "clock synchronization", "NTP",
       "set time manually", "set date", "change date and time", "manual clock",
       "system date and time format", "regional time format", "system locale", "LC_TIME"},
      D::Time);
  add("settings.lock-login", "", "Lock & Login",
      "Arrange lock/login, choose automatic locking, and manage public login appearance and startup.",
      "system-lock-screen", {"lock screen", "login", "hyprlock", "hyprlogin", "password", "unlock", "greeter", "lock layout",
                             "hypridle", "automatic locking", "inactivity", "lock before sleep", "system controls",
                             "login appearance", "published login", "share automatically", "share manually",
                             "display manager", "restore login"},
      D::LockLogin);
  add("settings.online-accounts", "", "Online Accounts",
      "Add accounts and manage email, contacts, calendars, notes and file sync.",
      "preferences-system-users",
      {"account", "nextcloud", "sign in", "keyring", "reconnect", "connection",
       "fastmail", "gmail", "google", "icloud", "outlook", "microsoft",
       "exchange", "proton", "email", "mail", "calendar", "caldav", "carddav",
       "onedrive", "imap", "sync", "google drive", "icloud drive"},
      D::OnlineAccounts);
  add("settings.wallpaper", "", "Wallpaper",
      "Choose display wallpapers, light/dark images, and scheduled folder rotation.",
      "preferences-desktop-wallpaper",
      {"background", "hyprpaper", "image", "monitor wallpaper", "cover", "contain", "tile",
       "wallpaper folders", "thumbnails", "light dark images", "wallpaper rotation",
       "daily wallpaper", "wallpaper interval", "pause wallpaper"},
      D::Wallpaper);
  add("settings.input", "", "Input & Gestures",
      "Configure global keyboard, pointer, touchpad, tablet, and gestures.",
      "preferences-desktop-peripherals",
      {"input devices", "peripherals", "tablet", "cursor", "gestures"},
      D::Input);
  add("settings.displays", "", "Displays",
      "Arrange outputs and configure resolution, scaling, brightness, VRR and HDR.",
      "video-display",
      {"monitor", "output", "resolution", "refresh rate", "hdr", "scaling",
       "display scaling", "scale",
       "rotation", "orientation", "fractional scaling", "display scale"}, D::Displays);
  add("settings.windows", "", "Windows & Layout",
      "Configure window behavior, focus, groups, and layout engines.",
      "preferences-system-windows",
      {"tiling", "window layout", "focus", "groups", "dwindle", "master", "scrolling",
       "fullscreen", "full screen", "floating", "snapping", "maximize"},
      D::Windows);
  add("settings.workspaces", "", "Workspaces",
      "Configure workspace behavior and ordered workspace rules.",
      "preferences-desktop-workspaces",
      {"workspace rules", "persistent workspaces", "monitor placement"},
      D::Workspaces);
  add("settings.bindings", "", "Shortcuts & Submaps",
      "Edit active Hyprland keybindings and modal shortcut layers.",
      "preferences-desktop-keyboard-shortcuts",
      {"keyboard shortcuts", "keybinds", "bindings", "hotkeys", "submaps"},
      D::Bindings);
  add("settings.rules", "", "Rules",
      "Create ordered Window Rules and Layer Rules.", "view-list-details",
      {"window rules", "layer rules", "matching", "placement"}, D::Rules);
  add("settings.advanced", "", "Advanced",
      "Review rendering, XWayland, session security, capture, and "
      "compatibility controls.",
      "preferences-system",
      {"rendering", "xwayland compatibility", "session", "security", "compatibility",
       "capture"},
      D::Advanced);
  add("settings.components", "", "Components",
      "Manage trusted shell components, packages, placement, and runtime "
      "health.",
      "applications-system", {"component management", "extensions", "packages", "plugins", "plugin permissions"},
      D::Components);
  add("settings.components.files", "files", "Files",
      "Choose folder views, split panes, startup tabs and thumbnail limits.",
      "system-file-manager", {"file manager", "split view", "file thumbnails", "folders", "network shares",
       "nas", "smb", "samba", "pinned shares", "secret folder"},
      D::Components, A::ComponentsFiles);
  add("settings.components.maps", "maps", "Maps",
      "Choose the map provider for addresses and directions across HyprShelld.",
      "mark-location", {"apple maps", "google maps", "directions", "locations", "location", "default maps", "maps provider"},
      D::Components, A::ComponentsMaps);
  add("settings.hyprland", "", "Hyprland Settings",
      "Browse every reviewed Hyprland category and generated Lua setting.",
      "preferences-system", {"compositor", "lua config", "option catalog", "all hyprland options"},
      D::HyprlandOverview);
  add("settings.hyprland.input-devices", "", "Per-device Input",
      "Create ordered typed overrides for named input devices.",
      "input-keyboard",
      {"device profiles", "keyboard profiles", "pointer", "tablet", "switch"},
      D::InputDevices);
  add("settings.hyprland.environment", "", "Environment Variables",
      "Manage ordered Hyprland-owned startup environment variables.",
      "utilities-terminal", {"environment", "env", "uwsm", "startup variables"},
      D::Environment);
  add("settings.hyprland.permissions", "", "Permissions",
      "Manage ordered executable capability policies for Hyprland.",
      "security-high",
      {"security policy", "capabilities", "screencopy", "input capture", "re2", "app permissions"},
      D::Permissions);

  add("settings.home", "", "Home",
      "Browse settings and common tasks.", "go-home",
      {"overview", "settings home"}, D::Home);
  add("settings.services", "", "Desktop services",
      "Inspect service health and review available controls.",
      "preferences-system", {"services", "restart shell", "service status", "daemons"},
      D::Services);
  add("settings.lock-login.notification-privacy", "notification-privacy",
      "Lock screen privacy", "Choose whether to hide notifications on the lock screen.",
      "system-lock-screen", {"lock screen notifications", "hide notifications",
       "lock screen previews", "notification privacy", "lock-screen notifications"},
      D::LockLogin, A::LockNotificationPrivacy);
  add("settings.network.credentials", "credentials", "Saved share logins",
      "Manage saved sign-ins for network shares.", "dialog-password",
      {"credential", "credentials", "saved passwords", "passwords", "share logins",
       "network credentials", "saved credentials", "saved network credentials",
       "secret service"}, D::Network, A::NetworkCredentials);
  add("settings.components.weather", "weather", "Weather",
      "Find preferences for the Weather application.", "weather-clear",
      {"weather settings", "forecast", "weatherd"}, D::Components, A::ComponentsWeather);
  add("settings.bar.widgets", "widgets", "Widgets",
      "Choose widgets, adjust placement and edit individual copies.",
      "preferences-desktop", {"bar widgets", "widget order", "widget settings",
       "scratch pad", "scratchpad", "weather widget", "system monitor", "date widget",
       "time widget", "media player", "active window", "workspace switcher",
       "microphone widget", "audio widget", "keep awake"}, D::Bar, A::BarWidgets);
  add("settings.bar.tray", "tray", "System tray",
      "Arrange the tray and choose which icons to show.",
      "preferences-desktop", {"tray", "tray icons", "status icons"}, D::Bar, A::BarTray);
  add("settings.input.layouts", "layouts", "Keyboard layouts",
      "Choose layouts, variants, switching shortcuts and Num Lock defaults.",
      "input-keyboard", {"keyboard", "keyboard layout", "num lock", "numlock", "xkb",
       "layout switching", "keyboard language", "input language", "variants"},
      D::Input, A::InputLayouts);
  add("settings.displays.brightness", "brightness", "Display brightness",
      "Adjust the built-in display backlight when available.",
      "display-brightness", {"brightness", "backlight", "screen brightness"},
      D::Displays, A::DisplayBrightness);
  add("settings.appearance.typography", "typography", "Text & icons",
      "Choose a shared font family and icon theme. Display scaling also affects text size.",
      "preferences-desktop-font", {"font", "typography", "icon theme", "text size",
       "font size", "accessibility", "typeface"}, D::Appearance, A::AppearanceTypography);

  // Launcher selectors and the locations of the two launch buttons.
  add("settings.searchd.experience", "experience", "Launcher experience",
      "Choose the default Full launcher or Search bar interface.",
      "preferences-system",
      {"default interface", "full launcher", "search bar", "searchd experience"}, D::Searchd,
      A::SearchdExperience);
  add("settings.searchd.open-full-launcher", "open-full-launcher",
      "Full launcher button",
      "Find the button for opening the Full launcher on the focused display.",
      "view-grid-symbolic",
      {"launch", "applications", "categories", "control panel", "open full launcher"}, D::Searchd,
      A::SearchdOpenFullLauncher);
  add("settings.searchd.open-search-bar", "open-search-bar", "Search bar button",
      "Find the button for opening the compact Search bar on the focused display.",
      "system-search", {"search", "compact", "files", "folders", "web", "open search bar"},
      D::Searchd, A::SearchdOpenSearchBar);
  add("settings.searchd.applications", "applications", "Application search",
      "Control application results and ordered Favorites.",
      "applications-other", {"apps", "favorites", "desktop entries", "gio", "searchd applications"},
      D::Searchd, A::SearchdApplications);
  add("settings.searchd.files-and-folders", "files-and-folders",
      "File and folder search",
      "Choose local indexing roots, exclusions, and traversal privacy.",
      "folder-saved-search",
      {"filesystem", "index", "roots", "exclusions", "hidden", "symlinks",
       "mounts", "searchd files & folders", "indexing"},
      D::Searchd, A::SearchdFilesAndFolders);
  add("settings.searchd.web", "web", "Web search",
      "Choose the fixed browser search provider used after explicit "
      "activation.",
      "web-browser", {"search engine", "duckduckgo", "google search", "browser", "searchd web"},
      D::Searchd, A::SearchdWeb);

  // Visible guided-page tabs.
  add("settings.appearance.visuals", "visuals", "Appearance Visuals",
      "Window spacing, style, effects, shadows, glow, blur, opacity, and "
      "dimming.",
      "preferences-desktop-theme",
      {"gaps", "borders", "corners", "blur", "shadows", "opacity", "spacing",
       "window gaps", "rounding", "corner radius", "window effects"}, D::Appearance,
      A::AppearanceVisuals);
  add("settings.appearance.animations", "animations", "Appearance Animations",
      "Edit compositor animation curves and ordered animation rules.",
      "preferences-desktop-effects",
      {"motion", "curves", "bezier", "animation rules", "animations"}, D::Appearance,
      A::AppearanceAnimations);
  add("settings.appearance.colors", "colors", "Colors",
      "Generate light and dark palettes from wallpapers, presets or custom colors.",
      "preferences-desktop-color", {"palette", "colord", "color picker", "companion", "accent", "eyedropper", "contrast"},
      D::Appearance, A::AppearanceColors);
  add("settings.appearance.night-light", "night-light", "Night Light",
      "Set display warmth, sunset dimming and the light and dark schedule.",
      "weather-clear-night", {"blue light", "hyprsunset", "sunrise", "sunset", "temperature"},
      D::Appearance, A::AppearanceNightLight);
  add("settings.input.global", "global", "Global Input",
      "Configure global keyboard, pointer, touchpad, touch, and tablet "
      "defaults.",
      "preferences-desktop-peripherals",
      {"mouse", "keyboard defaults", "touchpad settings", "tablet", "pointer speed"}, D::Input, A::InputGlobal);
  add("settings.input.devices", "devices", "Connected Input Devices",
      "Inspect connected keyboard, pointer, touch, and tablet devices.",
      "input-keyboard", {"device diagnostics", "hardware", "connected devices"},
      D::Input, A::InputDevices);
  add("settings.input.gestures", "gestures", "Input Gestures",
      "Configure ordered touchpad and touchscreen gesture bindings.",
      "input-touchpad", {"gesture", "touchpad", "swipe", "pinch", "hold", "gesture bindings"},
      D::Input, A::InputGestures);
  add("settings.windows.dwindle", "dwindle", "Dwindle Layout",
      "Configure Hyprland's recursive split tiling engine.",
      "view-split-left-right", {"pseudotile", "split ratio", "smart split"},
      D::Windows, A::WindowsDwindle);
  add("settings.windows.master", "master", "Master Layout",
      "Configure master-stack orientation, factors, and placement.",
      "view-split-top-bottom", {"master stack", "orientation", "master factor"},
      D::Windows, A::WindowsMaster);
  add("settings.windows.scrolling", "scrolling", "Scrolling Layout",
      "Configure scrolling columns, focus, gaps, and visible-column behavior.",
      "view-more-symbolic", {"scrolling columns", "column width", "focus"},
      D::Windows, A::WindowsScrolling);
  add("settings.workspaces.behavior", "behavior", "Workspace Behavior",
      "Configure switching, history, pointer placement, launch, and swipe "
      "behavior.",
      "preferences-desktop-workspaces",
      {"switching", "history", "swipe", "launch"}, D::Workspaces,
      A::WorkspacesBehavior);
  add("settings.workspaces.rules", "workspace-rules", "Workspace Rules",
      "Create ordered persistent workspace placement and layout rules.",
      "view-list-details",
      {"monitor placement", "persistent", "gaps", "default layout"},
      D::Workspaces, A::WorkspaceRules);
  add("settings.bindings.shortcuts", "shortcuts", "Keyboard Shortcuts",
      "Create and order active reviewed Hyprland bindings.",
      "preferences-desktop-keyboard-shortcuts",
      {"keybinds", "bindings", "hotkeys", "dispatchers", "actions"},
      D::Bindings, A::BindingsShortcuts);
  add("settings.bindings.submaps", "submaps", "Shortcut Submaps",
      "Create modal shortcut layers and reviewed reset targets.",
      "view-list-tree", {"modal bindings", "shortcut modes", "reset target"},
      D::Bindings, A::BindingsSubmaps);
  add("settings.rules.window", "window-rules", "Window Rules",
      "Match application windows and control placement, appearance, and "
      "behavior.",
      "preferences-system-windows",
      {"windowrule", "class", "title", "workspace"}, D::Rules, A::RulesWindow);
  add("settings.rules.layer", "layer-rules", "Layer Rules",
      "Match layer-shell namespaces and control layer behavior.", "view-layers",
      {"layerrule", "namespace", "blur", "layer shell"}, D::Rules,
      A::RulesLayer);

  // The exact category and module selectors authored by
  // HyprlandOverviewPage.qml and HyprlandCatalogPage.qml.
  add("settings.hyprland.catalog.appearance", "catalog-appearance",
      "Appearance & Motion Catalog",
      "Browse Animation, Cursor, and Decoration options from the complete "
      "catalog.",
      "preferences-desktop-theme", {"animation catalog", "cursor", "decoration"},
      D::HyprlandCatalog, A::CatalogAppearance);
  add("settings.hyprland.catalog.appearance.animations",
      "catalog-appearance-animations", "Animation Options",
      "Browse every reviewed scalar option in Hyprland's animations module.",
      "preferences-desktop-effects", {"hyprland animations", "motion"},
      D::HyprlandCatalog, A::CatalogAppearanceAnimations, "animations");
  add("settings.hyprland.catalog.appearance.decoration",
      "catalog-appearance-decoration", "Decoration Options",
      "Browse every reviewed scalar option in Hyprland's decoration module.",
      "preferences-desktop-theme", {"blur", "shadow", "rounding", "opacity", "glass", "refraction", "acrylic", "wobble"},
      D::HyprlandCatalog, A::CatalogAppearanceDecoration, "decoration");
  add("settings.hyprland.catalog.appearance.cursor",
      "catalog-appearance-cursor", "Cursor Options",
      "Browse every reviewed scalar option in Hyprland's cursor module.",
      "input-mouse", {"pointer", "cursor behavior", "cursor theme"},
      D::HyprlandCatalog, A::CatalogAppearanceCursor, "cursor");
  add("settings.hyprland.catalog.input", "catalog-input",
      "Input & Gestures Catalog",
      "Browse Input and Gestures options from the complete catalog.",
      "preferences-desktop-peripherals",
      {"keyboard settings", "pointer", "touchpad settings", "gestures"}, D::HyprlandCatalog,
      A::CatalogInput);
  add("settings.hyprland.catalog.input.defaults", "catalog-input-defaults",
      "Input Options",
      "Browse every reviewed scalar option in Hyprland's input module.",
      "preferences-desktop-peripherals",
      {"keyboard options", "mouse options", "touchpad options", "tablet"}, D::HyprlandCatalog,
      A::CatalogInputDefaults, "input");
  add("settings.hyprland.catalog.input.gestures", "catalog-input-gestures",
      "Gesture Options",
      "Browse every reviewed scalar option in Hyprland's gestures module.",
      "input-touchpad", {"workspace swipe", "gesture defaults"}, D::HyprlandCatalog,
      A::CatalogInputGestures, "gestures");
  add("settings.hyprland.catalog.windows", "catalog-windows",
      "Windows & Layouts Catalog",
      "Browse General, Layout, Dwindle, Master, Scrolling, and Group options.",
      "preferences-system-windows",
      {"tiling", "focus", "groups", "layout engines"}, D::HyprlandCatalog,
      A::CatalogWindows);
  add("settings.hyprland.catalog.windows.general", "catalog-windows-general",
      "General Window Options",
      "Browse every reviewed scalar option in Hyprland's general module.",
      "preferences-system-windows", {"window gaps", "borders", "window layout", "resize"},
      D::HyprlandCatalog, A::CatalogWindowsGeneral, "general");
  add("settings.hyprland.catalog.windows.layout", "catalog-windows-layout",
      "Layout Options",
      "Browse every reviewed scalar option in Hyprland's layout module.",
      "view-grid", {"layout engine", "tiling", "workspace layout"},
      D::HyprlandCatalog, A::CatalogWindowsLayout, "layout");
  add("settings.hyprland.catalog.windows.dwindle", "catalog-windows-dwindle",
      "Dwindle Options",
      "Browse every reviewed scalar option in Hyprland's dwindle module.",
      "view-split-left-right", {"pseudotile", "split", "smart split"},
      D::HyprlandCatalog, A::CatalogWindowsDwindle, "dwindle");
  add("settings.hyprland.catalog.windows.master", "catalog-windows-master",
      "Master Options",
      "Browse every reviewed scalar option in Hyprland's master module.",
      "view-split-top-bottom", {"master stack", "orientation", "factor"},
      D::HyprlandCatalog, A::CatalogWindowsMaster, "master");
  add("settings.hyprland.catalog.windows.scrolling",
      "catalog-windows-scrolling", "Scrolling Options",
      "Browse every reviewed scalar option in Hyprland's scrolling module.",
      "view-more-symbolic", {"columns", "column width", "scrolling layout"},
      D::HyprlandCatalog, A::CatalogWindowsScrolling, "scrolling");
  add("settings.hyprland.catalog.windows.group", "catalog-windows-group",
      "Window Group Options",
      "Browse every reviewed scalar option in Hyprland's group module.",
      "view-group", {"tabbed windows", "groups", "group bar"},
      D::HyprlandCatalog, A::CatalogWindowsGroup, "group");
  add("settings.hyprland.catalog.windows.layers", "catalog-windows-layers",
      "Layer Options", "Review layer behavior on supported Hyprland versions.",
      "view-layers", {"layers", "layer focus", "top layers"},
      D::HyprlandCatalog, A::CatalogWindowsLayers, "layers");
  add("settings.hyprland.catalog.shortcuts", "catalog-shortcuts",
      "Shortcuts & Submaps Catalog",
      "Browse global binding behavior and the dedicated shortcut editor guide.",
      "preferences-desktop-keyboard-shortcuts",
      {"binds", "keybinds", "submaps"}, D::HyprlandCatalog,
      A::CatalogShortcuts);
  add("settings.hyprland.catalog.shortcuts.binds", "catalog-shortcuts-binds",
      "Binding Options",
      "Browse every reviewed scalar option in Hyprland's binds module.",
      "preferences-desktop-keyboard-shortcuts",
      {"keybind behavior", "shortcuts"}, D::HyprlandCatalog,
      A::CatalogShortcutsBinds, "binds");
  add("settings.hyprland.catalog.system", "catalog-system",
      "System & Compatibility Catalog",
      "Browse rendering, XWayland, OpenGL, quirks, diagnostics, and "
      "experimental options.",
      "preferences-system", {"render", "xwayland support", "opengl", "debug", "quirks"},
      D::HyprlandCatalog, A::CatalogSystem);
  add("settings.hyprland.catalog.system.misc", "catalog-system-misc",
      "Miscellaneous Options",
      "Browse every reviewed scalar option in Hyprland's misc module.",
      "preferences-other", {"misc", "compatibility", "session lock"},
      D::HyprlandCatalog, A::CatalogSystemMisc, "misc");
  add("settings.hyprland.catalog.system.render", "catalog-system-render",
      "Rendering Options",
      "Browse every reviewed scalar option in Hyprland's render module.",
      "video-display", {"renderer", "direct scanout", "textures", "fp16"},
      D::HyprlandCatalog, A::CatalogSystemRender, "render");
  add("settings.hyprland.catalog.system.xwayland", "catalog-system-xwayland",
      "XWayland Options",
      "Browse every reviewed scalar option in Hyprland's xwayland module.",
      "application-x-executable", {"x11", "legacy applications", "xwayland scaling"},
      D::HyprlandCatalog, A::CatalogSystemXWayland, "xwayland");
  add("settings.hyprland.catalog.system.opengl", "catalog-system-opengl",
      "OpenGL Options",
      "Browse every reviewed scalar option in Hyprland's opengl module.",
      "video-display", {"gpu", "graphics", "renderer"}, D::HyprlandCatalog,
      A::CatalogSystemOpenGl, "opengl");
  add("settings.hyprland.catalog.system.quirks", "catalog-system-quirks",
      "Hardware Quirk Options",
      "Browse every reviewed scalar option in Hyprland's quirks module.",
      "preferences-system", {"hardware workarounds", "compatibility"},
      D::HyprlandCatalog, A::CatalogSystemQuirks, "quirks");
  add("settings.hyprland.catalog.system.debug", "catalog-system-debug",
      "Diagnostics Options",
      "Browse every reviewed scalar option in Hyprland's debug module.",
      "tools-report-bug", {"debug", "diagnostics", "logs", "damage tracking"},
      D::HyprlandCatalog, A::CatalogSystemDebug, "debug");
  add("settings.hyprland.catalog.system.experimental",
      "catalog-system-experimental", "Experimental Options",
      "Browse every reviewed scalar option in Hyprland's experimental module.",
      "applications-science", {"laboratory", "unstable", "experimental"},
      D::HyprlandCatalog, A::CatalogSystemExperimental, "experimental");
  add("settings.hyprland.catalog.session", "catalog-session",
      "Session & Security Catalog",
      "Browse session safeguards, permission enforcement, and ecosystem "
      "policy.",
      "security-high", {"security", "permissions", "session lock", "ecosystem"},
      D::HyprlandCatalog, A::CatalogSession);
  add("settings.hyprland.catalog.session.ecosystem",
      "catalog-session-ecosystem", "Hyprland Ecosystem Options",
      "Browse every reviewed scalar option in Hyprland's ecosystem module.",
      "security-high",
      {"permission enforcement", "update news", "startup policy"},
      D::HyprlandCatalog, A::CatalogSessionEcosystem, "ecosystem");

  return result;
}

[[nodiscard]] QString
validateEntries(const QVector<SettingsRouteEntry> &entries) {
  if (entries.isEmpty() ||
      entries.size() > maximumSettingsRouteCatalogEntries) {
    return QStringLiteral("catalog-size");
  }

  QSet<QString> routeIds;
  QSet<QString> modules;
  for (const auto &candidate : entries) {
    if (!isRouteId(candidate.routeId))
      return QStringLiteral("route-id");
    if (routeIds.contains(candidate.routeId))
      return QStringLiteral("duplicate-route-id");
    routeIds.insert(candidate.routeId);

    if (!candidate.hyprlandModule.isEmpty()) {
      if (candidate.destination != SettingsRouteDestination::HyprlandCatalog ||
          !isLowerAsciiIdentifier(candidate.hyprlandModule, false) ||
          modules.contains(candidate.hyprlandModule))
        return QStringLiteral("module");
      modules.insert(candidate.hyprlandModule);
    }
    if (!isKnownDestination(candidate.destination))
      return QStringLiteral("destination");
    const auto expectedAnchor = expectedAnchorId(candidate.anchor);
    if (candidate.anchor == SettingsRouteAnchor::None) {
      if (!candidate.anchorId.isEmpty())
        return QStringLiteral("unexpected-anchor-id");
    } else if (expectedAnchor.isEmpty() ||
               candidate.anchorId != expectedAnchor ||
               !isAnchorId(candidate.anchorId) ||
               !anchorAllowed(candidate.destination, candidate.anchor)) {
      return QStringLiteral("anchor");
    }

    if (candidate.title.size() > maximumSettingsRouteTitleCodeUnits ||
        !isSingleLineDisplayText(candidate.title)) {
      return QStringLiteral("title");
    }
    if (candidate.subtitle.size() > maximumSettingsRouteSubtitleCodeUnits ||
        !isSingleLineDisplayText(candidate.subtitle)) {
      return QStringLiteral("subtitle");
    }
    if (!isIconName(candidate.iconName))
      return QStringLiteral("icon");
    if (candidate.keywords.isEmpty() ||
        candidate.keywords.size() > maximumSettingsRouteKeywords) {
      return QStringLiteral("keyword-count");
    }
    QSet<QString> normalizedKeywords;
    for (const auto &keyword : candidate.keywords) {
      if (keyword.size() > maximumSettingsRouteKeywordCodeUnits ||
          !isSingleLineDisplayText(keyword)) {
        return QStringLiteral("keyword");
      }
      const auto normalized = normalizeSettingsRouteQuery(keyword);
      if (normalized.isEmpty() || normalizedKeywords.contains(normalized))
        return QStringLiteral("duplicate-keyword");
      normalizedKeywords.insert(normalized);
    }
  }
  return {};
}

[[nodiscard]] uint previousScalar(const QStringView text,
                                  const qsizetype position) {
  if (position <= 0 || position > text.size())
    return 0U;
  const auto last = text.at(position - 1).unicode();
  if (last >= 0xdc00U && last <= 0xdfffU && position >= 2) {
    const auto first = text.at(position - 2).unicode();
    if (first >= 0xd800U && first <= 0xdbffU) {
      return 0x10000U + ((first - 0xd800U) << 10U) + (last - 0xdc00U);
    }
  }
  return last;
}

[[nodiscard]] bool isWordScalar(const uint scalar) {
  if (scalar == 0U)
    return false;
  const auto category = QChar::category(static_cast<char32_t>(scalar));
  return QChar::isLetterOrNumber(static_cast<char32_t>(scalar)) ||
         category == QChar::Mark_NonSpacing ||
         category == QChar::Mark_SpacingCombining ||
         category == QChar::Mark_Enclosing;
}

[[nodiscard]] std::optional<qsizetype>
wordPrefixPosition(const QStringView field, const QStringView query) {
  auto position = field.indexOf(query, 1, Qt::CaseSensitive);
  while (position >= 0) {
    if (!isWordScalar(previousScalar(field, position)))
      return position;
    position = field.indexOf(query, position + 1, Qt::CaseSensitive);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<std::pair<qsizetype, qsizetype>>
subsequencePosition(const QStringView field, const QStringView query,
                    const std::stop_token stopToken) {
  const Scalars fieldScalars = field.toString().toUcs4();
  const Scalars queryScalars = query.toString().toUcs4();
  if (queryScalars.size() < 2 || queryScalars.size() > 64 ||
      fieldScalars.size() > 256 || queryScalars.size() > fieldScalars.size()) {
    return std::nullopt;
  }
  for (qsizetype start = 0; start < fieldScalars.size(); ++start) {
    if (stopToken.stop_requested())
      return std::nullopt;
    if (fieldScalars.at(start) != queryScalars.first())
      continue;
    qsizetype cursor = start + 1;
    qsizetype queryIndex = 1;
    while (queryIndex < queryScalars.size() && cursor < fieldScalars.size()) {
      if (fieldScalars.at(cursor) == queryScalars.at(queryIndex))
        ++queryIndex;
      ++cursor;
    }
    if (queryIndex == queryScalars.size())
      return std::pair{start, cursor - start};
  }
  return std::nullopt;
}

[[nodiscard]] Candidate makeCandidate(
    const SettingsRouteEntry &candidate, const qsizetype authoredOrdinal,
    const SettingsRouteMatchClass matchClass,
    const SettingsRouteMatchField matchField, const qsizetype position,
    const qsizetype span, const qsizetype fieldLength,
    const qsizetype keywordOrdinal = std::numeric_limits<qsizetype>::max()) {
  return {
      .entry = &candidate,
      .matchClass = matchClass,
      .matchField = matchField,
      .position = position,
      .span = span,
      .fieldLength = fieldLength,
      .keywordOrdinal = keywordOrdinal,
      .authoredOrdinal = authoredOrdinal,
  };
}

[[nodiscard]] std::optional<Candidate>
matchEntry(const SettingsRouteEntry &candidate, const qsizetype authoredOrdinal,
           const QStringView query, const std::stop_token stopToken) {
  // Searchd can route a Lua path to its module without loading the
  // compositor or passing arbitrary text to the Settings executable.
  if (!candidate.hyprlandModule.isEmpty()) {
    auto key = query;
    if (key.startsWith(u"hyprland."))
      key = key.sliced(9);
    const auto module = QStringView(candidate.hyprlandModule);
    const bool inputCapture = module == u"input" &&
        (key.startsWith(u"input_capture.") || key.startsWith(u"input-capture:") ||
         key.startsWith(u"input-capture."));
    if ((key.startsWith(module) && key.size() > module.size() &&
         (key.at(module.size()) == u'.' || key.at(module.size()) == u':')) ||
        inputCapture) {
      return makeCandidate(candidate, authoredOrdinal,
                           SettingsRouteMatchClass::KeywordPrefix,
                           SettingsRouteMatchField::Keyword, 0,
                           module.size(), module.size());
    }
  }
  const auto title = normalizeSettingsRouteQuery(candidate.title);
  if (title == query) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::ExactTitle,
        SettingsRouteMatchField::Title, 0, query.size(), title.size());
  }
  // Prefer an exact task name such as "keyboard" to a title prefix
  // such as "Keyboard Shortcuts".
  std::optional<Candidate> bestKeyword;
  for (qsizetype index = 0; index < candidate.keywords.size(); ++index) {
    if (stopToken.stop_requested())
      return std::nullopt;
    const auto keyword =
        normalizeSettingsRouteQuery(candidate.keywords.at(index));
    SettingsRouteMatchClass matchClass;
    qsizetype position = -1;
    if (keyword == query)
      return makeCandidate(candidate, authoredOrdinal,
                           SettingsRouteMatchClass::KeywordExact,
                           SettingsRouteMatchField::Keyword, 0,
                           query.size(), query.size(), index);
    if (keyword.startsWith(query)) {
      matchClass = SettingsRouteMatchClass::KeywordPrefix;
      position = 0;
    } else {
      position = keyword.indexOf(query);
      if (position < 0)
        continue;
      matchClass = SettingsRouteMatchClass::KeywordSubstring;
    }
    auto found = makeCandidate(candidate, authoredOrdinal, matchClass,
                               SettingsRouteMatchField::Keyword, position,
                               query.size(), keyword.size(), index);
    if (!bestKeyword ||
        std::tie(found.matchClass, found.position, found.fieldLength,
                 found.keywordOrdinal) <
            std::tie(bestKeyword->matchClass, bestKeyword->position,
                     bestKeyword->fieldLength, bestKeyword->keywordOrdinal)) {
      bestKeyword = std::move(found);
    }
  }
  if (title.startsWith(query)) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::TitlePrefix,
        SettingsRouteMatchField::Title, 0, query.size(), title.size());
  }
  if (const auto position = wordPrefixPosition(title, query)) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::TitleWordPrefix,
        SettingsRouteMatchField::Title, *position, query.size(), title.size());
  }
  if (const auto position = title.indexOf(query); position >= 0) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::TitleSubstring,
        SettingsRouteMatchField::Title, position, query.size(), title.size());
  }

  if (bestKeyword)
    return bestKeyword;

  const auto subtitle = normalizeSettingsRouteQuery(candidate.subtitle);
  if (subtitle.startsWith(query)) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::SubtitleWordPrefix,
        SettingsRouteMatchField::Subtitle, 0, query.size(), subtitle.size());
  }
  if (const auto position = wordPrefixPosition(subtitle, query)) {
    return makeCandidate(candidate, authoredOrdinal,
                         SettingsRouteMatchClass::SubtitleWordPrefix,
                         SettingsRouteMatchField::Subtitle, *position,
                         query.size(), subtitle.size());
  }
  if (const auto position = subtitle.indexOf(query); position >= 0) {
    return makeCandidate(candidate, authoredOrdinal,
                         SettingsRouteMatchClass::SubtitleSubstring,
                         SettingsRouteMatchField::Subtitle, position,
                         query.size(), subtitle.size());
  }

  const auto routeId = normalizeSettingsRouteQuery(candidate.routeId);
  if (routeId.startsWith(query)) {
    return makeCandidate(
        candidate, authoredOrdinal, SettingsRouteMatchClass::RouteIdPrefix,
        SettingsRouteMatchField::RouteId, 0, query.size(), routeId.size());
  }
  if (const auto position = routeId.indexOf(query); position >= 0) {
    return makeCandidate(candidate, authoredOrdinal,
                         SettingsRouteMatchClass::RouteIdSubstring,
                         SettingsRouteMatchField::RouteId, position,
                         query.size(), routeId.size());
  }

  if (const auto match = subsequencePosition(title, query, stopToken)) {
    return makeCandidate(candidate, authoredOrdinal,
                         SettingsRouteMatchClass::OrderedSubsequence,
                         SettingsRouteMatchField::Title, match->first,
                         match->second, title.toUcs4().size());
  }
  return std::nullopt;
}

[[nodiscard]] bool candidateLess(const Candidate &left,
                                 const Candidate &right) {
  const auto leftGaps = left.span;
  const auto rightGaps = right.span;
  return std::tie(left.matchClass, left.matchField, left.position, leftGaps,
                  left.fieldLength, left.keywordOrdinal, left.authoredOrdinal,
                  left.entry->routeId) <
         std::tie(right.matchClass, right.matchField, right.position, rightGaps,
                  right.fieldLength, right.keywordOrdinal,
                  right.authoredOrdinal, right.entry->routeId);
}

} // namespace

QString normalizeSettingsRouteQuery(const QStringView query) {
  if (query.size() > maximumSettingsRouteQueryCodeUnits ||
      hasUnsafeControl(query)) {
    return {};
  }
  const auto folded =
      query.toString().normalized(QString::NormalizationForm_KC).toCaseFolded();
  if (folded.size() > maximumSettingsRouteQueryCodeUnits ||
      hasUnsafeControl(folded)) {
    return {};
  }

  QString result;
  result.reserve(folded.size());
  bool pendingSpace = false;
  for (const auto scalar : folded.toUcs4()) {
    if (QChar::isSpace(static_cast<char32_t>(scalar))) {
      pendingSpace = !result.isEmpty();
      continue;
    }
    if (pendingSpace) {
      result.append(QLatin1Char(' '));
      pendingSpace = false;
    }
    const auto character = static_cast<char32_t>(scalar);
    result.append(QString::fromUcs4(&character, 1));
  }
  return result;
}

bool isValidSettingsRouteQuery(const QStringView query) {
  if (query.size() > maximumSettingsRouteQueryCodeUnits ||
      hasUnsafeControl(query)) {
    return false;
  }
  const auto normalized =
      query.toString().normalized(QString::NormalizationForm_KC).toCaseFolded();
  return normalized.size() <= maximumSettingsRouteQueryCodeUnits &&
         !hasUnsafeControl(normalized);
}

SettingsRouteCatalog::SettingsRouteCatalog(QVector<SettingsRouteEntry> entries)
    : entries_(std::move(entries)),
      validationError_(validateEntries(entries_)) {
  status_ = validationError_.isEmpty()
                ? SettingsRouteCatalogStatus::Ready
                : SettingsRouteCatalogStatus::InvalidManifest;
  if (status_ != SettingsRouteCatalogStatus::Ready)
    entries_.clear();
}

const SettingsRouteCatalog &SettingsRouteCatalog::builtIn() {
  static const SettingsRouteCatalog catalog(authoredEntries());
  return catalog;
}

SettingsRouteCatalogStatus SettingsRouteCatalog::status() const {
  return status_;
}

QString SettingsRouteCatalog::validationError() const {
  return validationError_;
}

const QVector<SettingsRouteEntry> &SettingsRouteCatalog::entries() const {
  return entries_;
}

std::optional<SettingsRouteEntry>
SettingsRouteCatalog::exactRoute(const QStringView routeId,
                                 const QStringView anchorId) const {
  if (status_ != SettingsRouteCatalogStatus::Ready || !isRouteId(routeId) ||
      (!anchorId.isEmpty() && !isAnchorId(anchorId))) {
    return std::nullopt;
  }
  const auto found = std::ranges::find_if(
      entries_, [routeId, anchorId](const SettingsRouteEntry &candidate) {
        return candidate.routeId == routeId && candidate.anchorId == anchorId;
      });
  if (found == entries_.end())
    return std::nullopt;
  return *found;
}

SettingsRouteQueryResult
SettingsRouteCatalog::query(const QStringView queryText, const qsizetype limit,
                            const std::stop_token stopToken) const {
  if (status_ != SettingsRouteCatalogStatus::Ready)
    return {.status = SettingsRouteQueryStatus::InvalidCatalog, .matches = {}};
  if (limit <= 0 || limit > maximumSettingsRouteResults)
    return {.status = SettingsRouteQueryStatus::InvalidLimit, .matches = {}};
  if (!isValidSettingsRouteQuery(queryText))
    return {.status = SettingsRouteQueryStatus::InvalidQuery, .matches = {}};
  if (stopToken.stop_requested())
    return {.status = SettingsRouteQueryStatus::Cancelled, .matches = {}};

  const auto normalizedQuery = normalizeSettingsRouteQuery(queryText);
  QVector<Candidate> candidates;
  candidates.reserve(entries_.size());
  for (qsizetype index = 0; index < entries_.size(); ++index) {
    if (stopToken.stop_requested())
      return {.status = SettingsRouteQueryStatus::Cancelled, .matches = {}};
    const auto &candidate = entries_.at(index);
    if (normalizedQuery.isEmpty()) {
      candidates.append(makeCandidate(candidate, index,
                                      SettingsRouteMatchClass::Browse,
                                      SettingsRouteMatchField::None, 0, 0, 0));
      continue;
    }
    if (auto match = matchEntry(candidate, index, normalizedQuery, stopToken))
      candidates.append(std::move(*match));
    if (stopToken.stop_requested())
      return {.status = SettingsRouteQueryStatus::Cancelled, .matches = {}};
  }

  // Fuzzy abbreviations help when no words match. Once a word does
  // match, discard incidental substrings ("maps" in "Submaps").
  const auto partial = [](const Candidate &entry) {
    switch (entry.matchClass) {
    case SettingsRouteMatchClass::TitleSubstring:
    case SettingsRouteMatchClass::KeywordSubstring:
    case SettingsRouteMatchClass::SubtitleSubstring:
    case SettingsRouteMatchClass::RouteIdSubstring:
    case SettingsRouteMatchClass::OrderedSubsequence:
      return true;
    default:
      return false;
    }
  };
  if (!std::ranges::all_of(candidates, partial))
    candidates.removeIf(partial);
  std::ranges::sort(candidates, candidateLess);
  const auto resultSize = std::min(limit, candidates.size());
  QVector<SettingsRouteMatch> matches;
  matches.reserve(resultSize);
  for (qsizetype index = 0; index < resultSize; ++index) {
    const auto &candidate = candidates.at(index);
    matches.append({
        .route = *candidate.entry,
        .matchClass = candidate.matchClass,
        .matchField = candidate.matchField,
        .matchPosition = candidate.position,
        .matchSpan = candidate.span,
    });
  }
  return {.status = SettingsRouteQueryStatus::Ready,
          .matches = std::move(matches)};
}

} // namespace HyprShelld::Searchd
