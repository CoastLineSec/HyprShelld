#pragma once

#include <QString>
#include <QStringView>

namespace HyprShelld::Hyprland {

// Only expose semantic shortcuts with a registered shell GlobalShortcut.
// The catalog also preserves actions whose owning features do not exist yet.
[[nodiscard]] inline QString bindingActionGlobalShortcut(
    const QStringView actionType, const QStringView actionId
)
{
    if (actionType != u"hyprshelld") {
        return {};
    }
    if (actionId == u"hyprshelld.launcher") {
        return QStringLiteral("hyprshelld:launcher");
    }
    if (actionId == u"hyprshelld.lock") {
        return QStringLiteral("hyprshelld:lock");
    }
    if (actionId == u"hyprshelld.display.brightnessUp") {
        return QStringLiteral("hyprshelld:brightness-up");
    }
    if (actionId == u"hyprshelld.display.brightnessDown") {
        return QStringLiteral("hyprshelld:brightness-down");
    }
    if (actionId == u"hyprshelld.media.playPause") {
        return QStringLiteral("hyprshelld:media-play-pause");
    }
    if (actionId == u"hyprshelld.media.previous") {
        return QStringLiteral("hyprshelld:media-previous");
    }
    if (actionId == u"hyprshelld.media.next") {
        return QStringLiteral("hyprshelld:media-next");
    }
    if (actionId == u"hyprshelld.media.volumeUp") {
        return QStringLiteral("hyprshelld:volume-up");
    }
    if (actionId == u"hyprshelld.media.volumeDown") {
        return QStringLiteral("hyprshelld:volume-down");
    }
    if (actionId == u"hyprshelld.media.toggleMute") {
        return QStringLiteral("hyprshelld:toggle-mute");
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
