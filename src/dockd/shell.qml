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
    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }

    DockApplications { id: dockApps }

    DockPinMenu { id: menu; applications: dockApps }

    Variants {
        model: Quickshell.screens

        DockSurface { applications: dockApps; pinMenu: menu }
    }
}
