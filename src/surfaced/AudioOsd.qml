pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property var modelData
    required property string focusedOutputName
    screen: modelData
    visible: indicator.active
    color: "transparent"
    surfaceFormat.opaque: false
    aboveWindows: true
    focusable: false
    anchors.bottom: true
    property margins osdMargins
    osdMargins.bottom: 28
    Binding { target: root; property: "margins"; value: root.osdMargins }
    implicitWidth: Math.max(1, Math.min(indicator.implicitWidth, (modelData?.width ?? 0) - 24))
    implicitHeight: indicator.implicitHeight
    exclusionMode: ExclusionMode.Normal
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:audio-osd"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    mask: Region {}

    onClosed: indicator.dismiss()
    VolumeIndicator {
        id: indicator
        anchors.fill: parent
        audio: AudioClient
        presentationAllowed: SessionLockState.desktopVisible && root.focusedOutputName !== ""
            && root.focusedOutputName === root.modelData?.name && root.screen === root.modelData
        reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
    }
}
