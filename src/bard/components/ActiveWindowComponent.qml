pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import HyprShelld.Client
import HyprShelld.UI
import "../WorkspaceProjection.js" as Projection
import "../HyprlandWorkspaceProtocol.js" as Protocol

ActiveWindowWidget {
    id: root

    required property var workspaceSource
    required property string outputName
    signal panelRequested()

    readonly property var current: SessionLockState.desktopVisible && workspaceSource?.available
            && workspaceSource.live
        ? Projection.activeWindow(workspaceSource.snapshot, outputName,
            displaySettings.scope, displaySettings.showTitle) : null

    active: !!current
    appName: entry?.name || current?.applicationId || current?.initialApplicationId || ""
    iconSource: ShellTheme.desktopIcon(entry?.id || current?.applicationId)
        || (entry?.icon ? Quickshell.iconPath(entry.icon, true) : "")
    windowTitle: current?.title ?? ""

    property var entry: resolveEntry()
    function resolveEntry() {
        if (!current) return null;
        for (const appId of [current.applicationId, current.initialApplicationId]) {
            if (!appId) continue;
            const match = DesktopEntries.byId(appId) || DesktopEntries.heuristicLookup(appId);
            if (match) return match;
        }
        return null;
    }
    Connections {
        target: DesktopEntries
        function onApplicationsChanged() {
            root.entry = Qt.binding(root.resolveEntry);
        }
    }

    property var menuTarget: null
    property var destinations: []
    readonly property bool targetValid: enabled && visible && active
        && Projection.sameWindowTarget(current?.target, menuTarget)
    menuAvailable: enabled && active && Protocol.validStableId(current?.target?.stableId)
    onMenuRequested: openMenu(current?.target)

    // A right press can itself move focus to another display. Capture before
    // release and refuse to open on a different window under the pointer.
    TapHandler {
        enabled: root.menuAvailable
        acceptedButtons: Qt.RightButton
        property var pressedTarget: null
        onPressedChanged: if (pressed) pressedTarget = root.current?.target
        onTapped: root.openMenu(pressedTarget)
    }

    function waylandFor(address: string): var {
        const matches = Hyprland.toplevels.values.filter(item =>
            Protocol.normalizeAddress(item.address) === address);
        return matches.length === 1 ? matches[0].wayland : null;
    }

    function openMenu(target: var) {
        if (!menuAvailable || !workspaceSource.windowActionsAvailable
                || !Projection.sameWindowTarget(current?.target, target))
            return;
        const handle = target.usingLua ? null : waylandFor(target.address);
        menuTarget = Object.assign({}, target, {
            wayland: handle, canMaximize: target.usingLua || !!handle,
            canFloat: true, canClose: true
        });
        destinations = Projection.windowDestinations(workspaceSource.snapshot, target);
        panelRequested();
    }

    function perform(action: string, destination: var) {
        if (!selected || !targetValid || !workspaceSource.windowActionsAvailable)
            return;
        const target = menuTarget;
        if (!target.usingLua && (action === "maximize" || action === "restore")) {
            // Legacy fullscreen dispatchers cannot select a window. A Wayland
            // toplevel is safe only while it is the very same captured handle.
            const handle = waylandFor(target.address);
            if (!handle || handle !== target.wayland || (action === "maximize") !== (target.fullscreenMode === 0))
                return;
            if (target.fullscreenMode === 2)
                handle.fullscreen = false;
            else
                handle.maximized = action === "maximize";
            workspaceSource.refreshNow();
            return;
        }
        workspaceSource.performWindowAction(outputName, displaySettings.scope, target, action, destination);
    }
}
