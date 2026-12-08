pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Dock

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property DockSurface dock
    readonly property int depth: dock.visible ? Math.max(3, dock.edgeMargin) : 3
    // A standalone reveal respects every live perpendicular reservation. While
    // its dock is mapped, reach back across just the dock's own exclusive zone.
    readonly property int edgeOffset: dock.maximized && !dock.connectedFrameEnabled && dock.visible
        ? -dock.dockGeometry.bodySize : 0
    visible: dock.dynamicVisibility && !dock.fullscreen
    screen: dock.modelData
    color: "transparent"
    surfaceFormat.opaque: false
    aboveWindows: true
    anchors { left: dock.edge !== "right"; right: dock.edge !== "left"; top: dock.edge !== "bottom"; bottom: dock.edge !== "top" }
    property margins revealMargins
    revealMargins.left: root.dock.edge === "left" ? root.edgeOffset : 0
    revealMargins.right: root.dock.edge === "right" ? root.edgeOffset : 0
    revealMargins.top: root.dock.edge === "top" ? root.edgeOffset : 0
    revealMargins.bottom: root.dock.edge === "bottom" ? root.edgeOffset : 0
    Binding {
        target: root
        property: "margins"
        value: root.revealMargins
    }
    implicitWidth: dock.vertical ? depth : 0
    implicitHeight: dock.vertical ? 0 : depth
    exclusionMode: dock.connectedFrameEnabled ? ExclusionMode.Ignore : ExclusionMode.Normal
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:dock-reveal"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region { item: target }
    PanelRevealInput {
        id: target
        readonly property real span: root.dock.vertical ? parent.height : parent.width
        readonly property real length: root.dock.maximized ? Math.max(0, span - root.dock.frameCorner)
            : root.dock.visibleLength(span)
        readonly property real along: root.dock.maximized ? root.dock.cornerAtStart : (span - length) / 2
        x: root.dock.vertical ? 0 : along
        y: root.dock.vertical ? along : 0
        width: root.dock.vertical ? parent.width : length
        height: root.dock.vertical ? length : parent.height
        onEdgeHoveredChanged: root.dock.setEdgeHovered(edgeHovered)
        onTouchTapped: root.dock.revealOnTap()
    }
    Component.onDestruction: { if (dock) dock.setEdgeHovered(false); }
}
