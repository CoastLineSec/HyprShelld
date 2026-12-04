//@ pragma ShellId hyprshelld-surfaced
//@ pragma StateDir $BASE/hyprshelld/surfaced
//@ pragma CacheDir $BASE/hyprshelld/surfaced
//@ pragma DataDir $BASE/hyprshelld/surfaced

pragma ComponentBehavior: Bound

// Quickshell 0.3's Hyprland GlobalShortcut tooling metadata references its
// PostReloadHook base without declaring that cross-module dependency.
// qmllint disable import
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

    property string colorPickerOutput: ""
    readonly property var colorPickerScreen: Quickshell.screens.find(screen => screen.name === root.colorPickerOutput) || null
    onColorPickerScreenChanged: {
        if (!root.colorPickerScreen)
            root.colorPickerOutput = "";
    }
    function toggleColorPicker() {
        if (root.colorPickerOutput.length > 0) {
            root.colorPickerOutput = "";
            return;
        }
        if (root.availableOutputNames.includes(root.focusedOutputName))
            root.colorPickerOutput = root.focusedOutputName;
    }
    Loader {
        active: root.colorPickerScreen !== null
        sourceComponent: ColorPickerSurface {
            id: standalonePicker
            modelData: root.colorPickerScreen
            onDismissed: root.colorPickerOutput = ""
            Component.onCompleted: standalonePicker.begin()
        }
    }

    WallpaperTransitionRouter {}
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

    // Quickshell exports this through Quickshell.Hyprland at runtime, but its
    // 0.3 tooling metadata does not resolve the re-export for qmllint.
    // qmllint disable unresolved-type
    GlobalShortcut {
        appid: "hyprshelld"
        name: "lock"
        description: qsTr("Lock the session with Hyprlock")
        onPressed: LockClient.requestLock()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "color-picker"
        description: qsTr("Open the color picker")
        onPressed: root.toggleColorPicker()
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
    // qmllint enable unresolved-type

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
