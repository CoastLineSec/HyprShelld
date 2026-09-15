#pragma once

#include <QString>
#include <QStringView>

namespace HyprShelld::Hyprland {

// Only expose semantic shortcuts with an existing surfaced GlobalShortcut.
// The catalog also preserves actions whose owning features do not exist yet.
[[nodiscard]] inline QString bindingActionGlobalShortcut(
    const QStringView actionType, const QStringView actionId
)
{
    if (actionType == u"hyprshelld" && actionId == u"hyprshelld.launcher") {
        return QStringLiteral("hyprshelld:launcher");
    }
    if (actionType == u"hyprshelld" && actionId == u"hyprshelld.lock") {
        return QStringLiteral("hyprshelld:lock");
    }
    return {};
}

[[nodiscard]] inline QString bindingActionUnavailableReason(
    const QStringView actionType, const QStringView actionId
)
{
    if (actionType == u"dispatcher"
        || !bindingActionGlobalShortcut(actionType, actionId).isEmpty()) {
        return {};
    }
    if (actionType == u"defaultApp") {
        return QStringLiteral("Default-application shortcuts do not yet have an activation service.");
    }
    return QStringLiteral("This HyprShelld action does not yet have a shortcut handler.");
}

} // namespace HyprShelld::Hyprland
