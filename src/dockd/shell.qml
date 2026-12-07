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
        if (ConfigClient.initialSnapshotPending)
            return [];
        const selected = ConfigClient.standaloneDockOutput;
        return Quickshell.screens.filter(screen => !selected || screen.name === selected
            || FrameGeometry.appliesToOutput(ConfigClient.connectedFrameEnabled, ConfigClient.connectedFrameOutput, screen.name));
    }

    DockApplications { id: dockApps }

    DockPinMenu { id: menu; applications: dockApps }

    Variants {
        model: root.dockScreens

        DockSurface { applications: dockApps; pinMenu: menu }
    }
}
