//@ pragma ShellId hyprshelld-dockd
//@ pragma StateDir $BASE/hyprshelld/dockd
//@ pragma CacheDir $BASE/hyprshelld/dockd
//@ pragma DataDir $BASE/hyprshelld/dockd

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import HyprShelld.Client
import HyprShelld.Dock
import HyprShelld.UI

ShellRoot {
    id: root

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }

    // Wait for the initial read before reserving any output.
    readonly property var dockScreens: {
        if (ConfigClient.initialSnapshotPending || (!ConfigClient.dockEnabled && (ConfigClient.dockSupported || !ConfigClient.available)))
            return [];
        const selected = ConfigClient.standaloneDockOutput;
        return Quickshell.screens.filter(screen => !selected || screen.name === selected
            || FrameGeometry.appliesToOutput(ConfigClient.connectedFrameEnabled, ConfigClient.connectedFrameOutput, screen.name));
    }

    DockApplications { id: dockApps }

    LazyLoader {
        id: workspaceLoader
        active: root.dockScreens.length > 0
        PanelWorkspaceSource {
            requestSocketPath: Hyprland.requestSocketPath
            eventSocketPath: Hyprland.eventSocketPath
        }
    }
    readonly property PanelWorkspaceSource workspaces: workspaceLoader.item as PanelWorkspaceSource

    function coveringMode(outputName: string): int {
        return workspaces?.available ? workspaces.coveringModeForOutput(outputName) : 0;
    }

    LazyLoader {
        id: trackerLoader
        active: ConfigClient.dockVisibilityMode === "dodge"
            && root.dockScreens.some(screen => root.coveringMode(screen.name) === 0)
        PanelWindowTracker {}
    }
    readonly property PanelWindowTracker windowTracker: trackerLoader.item as PanelWindowTracker

    DockPinMenu { id: menu; applications: dockApps }

    Variants {
        model: root.dockScreens

        Scope {
            id: output
            required property var modelData
            DockSurface {
                id: body
                modelData: output.modelData
                applications: dockApps
                pinMenu: menu
                windowTracker: root.windowTracker
                coveringMode: root.coveringMode(output.modelData.name)
            }
            DockRevealSurface { dock: body }
        }
    }
}
