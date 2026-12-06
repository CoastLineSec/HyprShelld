pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.UI

Scope {
    id: root

    required property ShellScreen targetScreen
    required property int barHeight
    required property bool hasDock
    required property int railThickness
    required property int innerRadius
    readonly property int bottomInset: root.railThickness + (root.hasDock ? FrameGeometry.dockBodySize : 0)

    PanelWindow { // qmllint disable uncreatable-type
        id: frame

        screen: root.targetScreen
        color: "transparent"
        surfaceFormat.opaque: false
        anchors { top: true; bottom: true; left: true; right: true }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "hyprshelld:frame"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        mask: Region {}

        FrameOutline {
            anchors.fill: parent
            barHeight: root.barHeight
            hasDock: root.hasDock
            railThickness: root.railThickness
            innerRadius: root.innerRadius
        }
    }

    // Exactly one layer requests a nonzero zone on each edge, including
    // when Dockd is stopped or is mapping a surface on a newly added output.
    Variants {
        model: ["top", "bottom", "left", "right"]

        PanelWindow { // qmllint disable uncreatable-type
            id: reserve
            required property string modelData

            screen: root.targetScreen
            color: "transparent"
            mask: Region {}
            implicitWidth: 1
            implicitHeight: 1
            anchors {
                top: reserve.modelData !== "bottom"
                bottom: reserve.modelData !== "top"
                left: reserve.modelData !== "right"
                right: reserve.modelData !== "left"
            }
            exclusiveZone: reserve.modelData === "top" ? Math.max(root.barHeight, root.railThickness)
                : reserve.modelData === "bottom" ? root.bottomInset : root.railThickness
            WlrLayershell.namespace: "hyprshelld:frame-reserve-" + reserve.modelData
            WlrLayershell.layer: WlrLayer.Top
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        }
    }
}
