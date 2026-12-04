//@ pragma ShellId hyprshelld-launcherd
//@ pragma StateDir $BASE/hyprshelld/launcherd
//@ pragma CacheDir $BASE/hyprshelld/launcherd
//@ pragma DataDir $BASE/hyprshelld/launcherd

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import HyprShelld.Client
import HyprShelld.UI

ShellRoot {
    id: root

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }

    readonly property var availableOutputNames: {
        const names = [];
        const screens = Quickshell.screens;
        for (let index = 0; index < screens.length; ++index)
            names.push(String(screens[index].name || ""));
        return names.filter(name => name.length > 0);
    }
    readonly property string focusedOutputName:
        Hyprland.focusedMonitor
            ? String(Hyprland.focusedMonitor.name || "")
            : ""

    Component.onDestruction: {
        LauncherController.endSession();
        SearchdController.endSession();
    }

    LauncherSurfaceRouter {
        id: launcherSurfaceRouter

        availableOutputNames: root.availableOutputNames
        focusedOutputName: root.focusedOutputName
        defaultSurfaceMode: ConfigClient.searchDefaultSurfaceMode

        onOpened: {
            LauncherController.beginSession();
            SearchdController.beginSession();
        }
        onClosed: {
            LauncherController.endSession();
            SearchdController.endSession();
        }
    }

    Binding {
        target: SearchdController
        property: "applicationResultsEnabled"
        value: ConfigClient.searchApplicationResultsEnabled
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "launcher"
        description: qsTr("Open the default Searchd interface")

        onPressed: launcherSurfaceRouter.toggle(root.focusedOutputName)
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "full-launcher"
        description: qsTr("Open the Searchd Full launcher")

        onPressed: launcherSurfaceRouter.toggleMode(
            root.focusedOutputName,
            "full-launcher"
        )
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "search-bar"
        description: qsTr("Open the Searchd Search bar")

        onPressed: launcherSurfaceRouter.toggleMode(
            root.focusedOutputName,
            "search-bar"
        )
    }

    Connections {
        target: LauncherController

        function onActivationAccepted(desktopId, actionId) {
            launcherSurfaceRouter.dismiss("activation-accepted");
        }
    }

    Connections {
        target: SearchdController

        function onActivationAccepted(resultId, resultKind, actionId) {
            launcherSurfaceRouter.dismiss("activation-accepted");
        }
    }

    IpcHandler {
        target: "launcher"

        function toggle(outputName: string): bool {
            return launcherSurfaceRouter.toggleOutput(outputName);
        }
    }

    Variants {
        model: Quickshell.screens

        LauncherSurface {
            id: launcherSurface

            presented: launcherSurfaceRouter.presented
                && launcherSurface.outputName
                    === launcherSurfaceRouter.targetOutputName
            surfaceMode: launcherSurfaceRouter.surfaceMode

            onDismissRequested: reason =>
                launcherSurfaceRouter.dismiss(reason)
        }
    }
}
