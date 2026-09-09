pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property var modelData
    property bool active: false
    property bool capturing: false
    property bool closing: false

    signal dismissed()

    function begin() {
        if (root.active)
            return;
        root.closing = false;
        root.capturing = false;
        root.active = true;
        const seed = ConfigClient.recentColors.length > 0
            ? ColorPalette.valueColor(ConfigClient.recentColors[0]) : ShellTheme.primary;
        Qt.callLater(() => { if (root.active) picker.begin(seed); });
    }

    function closePicker() {
        if (root.closing)
            return;
        root.closing = true;
        root.active = false;
        root.capturing = false;
        capture.cancel();
        picker.close();
        root.dismissed();
    }

    function remember(color) {
        if (ConfigClient.available && ConfigClient.colorsSupported)
            ConfigClient.rememberColor(ColorPalette.colorValue(color));
        else
            picker.errorMessage = qsTr("Color copied, but recent colors cannot be saved while configuration is unavailable.");
    }

    function restoreSample(color, message) {
        if (!root.active || root.closing)
            return;
        root.capturing = false;
        picker.errorMessage = message;
        Qt.callLater(() => {
            if (!root.active || root.closing)
                return;
            if (color !== null)
                picker.applySample(color);
            else
                picker.resume();
        });
    }

    screen: root.modelData
    visible: root.active && !root.capturing
    color: "transparent"
    aboveWindows: true
    focusable: root.active && !root.capturing
    exclusionMode: ExclusionMode.Ignore
    anchors { top: true; bottom: true; left: true; right: true }
    surfaceFormat.opaque: false
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:color-picker"
    WlrLayershell.keyboardFocus: root.active && !root.capturing
        ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None

    mask: Region {
        item: picker.background
        radius: picker.outerCornerRadius
    }

    onClosed: {
        if (root.active && !root.capturing)
            root.closePicker();
    }
    onModelDataChanged: {
        if (root.active)
            root.closePicker();
    }
    Component.onDestruction: capture.cancel()

    HyprlandFocusGrab {
        windows: [root]
        active: root.active && !root.capturing && picker.opened
        onCleared: {
            if (root.active && !root.capturing && picker.opened)
                root.closePicker();
        }
    }

    ScreenColorPicker {
        id: capture
        onPicked: color => root.restoreSample(color, "")
        onCancelled: root.restoreSample(null, "")
        onFailed: message => root.restoreSample(null, message)
    }

    Connections {
        target: ConfigClient
        function onRecentColorMutationFinished(success, revisionToken) {
            if (!success && root.active && !root.closing && picker.opened)
                picker.errorMessage = qsTr("The recent color could not be saved. %1").arg(ConfigClient.lastErrorMessage);
        }
    }

    ColorPicker {
        id: picker
        parent: root.contentItem
        frameWidth: ConfigClient.shellBorderEnabled ? ConfigClient.shellBorderWidth : 0
        frameColor: ShellTheme.shellBorder
        recentColors: ConfigClient.recentColors.map(value => ColorPalette.valueColor(value))
        onColorAccepted: color => root.remember(color)
        onCopyRequested: (text, color) => {
            if (ColorClient.copyText(text)) {
                picker.errorMessage = "";
                root.remember(color);
            } else {
                picker.errorMessage = qsTr("The color could not be copied to the clipboard. Please try again.");
            }
        }
        onScreenPickRequested: {
            root.capturing = true;
            Qt.callLater(() => {
                if (root.active && !root.closing && root.capturing && !capture.start())
                    root.restoreSample(null, qsTr("Screen sampling is already active."));
            });
        }
        onClosed: {
            if (root.active && !picker.sampling)
                root.closePicker();
        }
    }
}
