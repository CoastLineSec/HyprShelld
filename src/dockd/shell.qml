//@ pragma ShellId hyprshelld-dockd
//@ pragma StateDir $BASE/hyprshelld/dockd
//@ pragma CacheDir $BASE/hyprshelld/dockd
//@ pragma DataDir $BASE/hyprshelld/dockd

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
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
        id: trackerLoader
        active: ConfigClient.dockVisibilityMode === "dodge" && root.dockScreens.length > 0
        DockWindowTracker {}
    }
    readonly property DockWindowTracker windowTracker: trackerLoader.item as DockWindowTracker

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
                overlapOutput: root.windowTracker?.outputs[output.modelData.name]
            }
            DockRevealSurface { dock: body }
        }
    }
}
