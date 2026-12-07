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
        if (ConfigClient.connectedFrameEnabled || !ConfigClient.standaloneDockOutput)
            return Quickshell.screens;
        return Quickshell.screens.filter(screen => screen.name === ConfigClient.standaloneDockOutput);
    }

    DockApplications { id: dockApps }

    DockPinMenu { id: menu; applications: dockApps }

    Variants {
        model: root.dockScreens

        DockSurface { applications: dockApps; pinMenu: menu }
    }
}
