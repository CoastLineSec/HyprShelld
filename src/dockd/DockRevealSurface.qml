pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property DockSurface dock
    readonly property int depth: dock.visible ? Math.max(3, dock.edgeMargin) : 3
    visible: dock.dynamicVisibility
    screen: dock.modelData
    color: "transparent"
    surfaceFormat.opaque: false
    aboveWindows: true
    anchors { left: dock.edge !== "right"; right: dock.edge !== "left"; top: dock.edge !== "bottom"; bottom: dock.edge !== "top" }
    implicitWidth: dock.vertical ? depth : 0
    implicitHeight: dock.vertical ? 0 : depth
    exclusionMode: dock.connectedFrameEnabled ? ExclusionMode.Ignore : ExclusionMode.Normal
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:dock-reveal"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region { item: target }
    MouseArea {
        id: target
        anchors.centerIn: parent
        width: root.dock.vertical ? parent.width : length
        height: root.dock.vertical ? length : parent.height
        readonly property real length: root.dock.visibleLength(root.dock.vertical ? parent.height : parent.width)
        hoverEnabled: true
        onContainsMouseChanged: root.dock.setEdgeHovered(containsMouse)
        onPressed: root.dock.setEdgeHovered(true)
        onReleased: root.dock.setEdgeHovered(containsMouse)
        onClicked: root.dock.revealOnTap()
        onCanceled: root.dock.setEdgeHovered(false)
    }
    Component.onDestruction: { if (dock) dock.setEdgeHovered(false); }
}
