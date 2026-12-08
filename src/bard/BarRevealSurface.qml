pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland

// A narrow per-output strip reveals a hidden bar without reserving work area.
PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property BarSurface bar
    visible: bar.autoHide
    screen: bar.modelData
    color: "transparent"
    surfaceFormat.opaque: false
    aboveWindows: true
    anchors {
        left: bar.edge !== "right"
        right: bar.edge !== "left"
        top: bar.edge !== "bottom"
        bottom: bar.edge !== "top"
    }
    implicitWidth: bar.vertical ? 3 : 0
    implicitHeight: bar.vertical ? 0 : 3
    exclusionMode: ExclusionMode.Normal
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:bar-reveal"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region { item: target }
    MouseArea {
        id: target
        anchors.fill: parent
        // Leave the corners to perpendicular dock and bar edge strips.
        anchors.topMargin: root.bar.vertical ? 3 : 0
        anchors.bottomMargin: root.bar.vertical ? 3 : 0
        anchors.leftMargin: root.bar.vertical ? 0 : 3
        anchors.rightMargin: root.bar.vertical ? 0 : 3
        hoverEnabled: true
        onContainsMouseChanged: root.bar.setEdgeHovered(containsMouse)
        onPressed: root.bar.setEdgeHovered(true)
        onReleased: root.bar.setEdgeHovered(containsMouse)
        onClicked: root.bar.revealOnTap()
        onCanceled: root.bar.setEdgeHovered(false)
    }
    Component.onDestruction: { if (bar) bar.setEdgeHovered(false); }
}
