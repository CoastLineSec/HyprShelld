//@ pragma ShellId hyprshelld-surfaced
//@ pragma StateDir $BASE/hyprshelld/surfaced
//@ pragma CacheDir $BASE/hyprshelld/surfaced
//@ pragma DataDir $BASE/hyprshelld/surfaced

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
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
}
