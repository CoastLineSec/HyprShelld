#pragma once

#include "searchd/settings_route_catalog.h"

#include <QString>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace HyprShelld::Settings {

enum class SettingsCommandLineAction {
  Launch,
  ShowHelp,
  Error,
};

struct SettingsRouteIntent final {
  Searchd::SettingsRouteDestination destination =
      Searchd::SettingsRouteDestination::Bar;
  Searchd::SettingsRouteAnchor anchor = Searchd::SettingsRouteAnchor::None;
  QString destinationToken;
  QString anchorToken;
  QString powerWidgetId;

  friend bool operator==(const SettingsRouteIntent &,
                         const SettingsRouteIntent &) = default;
};

struct SettingsCommandLineResult final {
  SettingsCommandLineAction action = SettingsCommandLineAction::Error;
  std::optional<SettingsRouteIntent> route;
  QString message;
};

// Resolves only exact route/anchor pairs authored by SettingsRouteCatalog.
// Tokens are a closed internal navigation vocabulary and never contain a QML
// filename, object path, URL, command, or caller-supplied target.
[[nodiscard]] std::optional<SettingsRouteIntent>
resolveSettingsRouteIntent(QStringView routeId, QStringView anchorId = {});

[[nodiscard]] SettingsCommandLineResult
parseSettingsCommandLine(const QStringList &arguments);

} // namespace HyprShelld::Settings
