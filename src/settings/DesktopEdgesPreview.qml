pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root

    required property bool connectedFrame
    required property bool dockVisible
    required property real desktopScale
    required property int railThickness
    required property int innerRadius
    property BarWidgetPopout popout: null
    property FrameNotificationBanner banner: null
    required property int renderedBarHeight
    required property int borderWidth
    required property int cornerRadius

    readonly property real sideInset: connectedFrame ? root.railThickness * desktopScale : 0
    readonly property real bottomInset: sideInset + (dockVisible
        ? (FrameGeometry.dockBodySize + (connectedFrame ? 0 : 8)) * desktopScale : 0)

    Accessible.ignored: true

    FrameOutline {
        objectName: "layoutPreviewFrame"
        visible: root.connectedFrame
        width: root.desktopScale > 0 ? root.width / root.desktopScale : 0
        height: root.desktopScale > 0 ? root.height / root.desktopScale : 0
        railThickness: root.railThickness
        innerRadius: root.innerRadius
        popout: root.popout
        banner: root.banner
        barHeight: root.renderedBarHeight
        hasDock: root.dockVisible
        scale: root.desktopScale
        transformOrigin: Item.TopLeft
    }

    Rectangle {
        objectName: "dockPreviewSurface"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: (root.connectedFrame ? root.railThickness : 8) * root.desktopScale
        visible: root.dockVisible
        width: FrameGeometry.dockBodySize * root.desktopScale
        height: width
        radius: root.connectedFrame ? 0 : Math.min(width / 2, root.cornerRadius * root.desktopScale)
        color: root.connectedFrame ? "transparent" : ShellTheme.floating
        border.width: root.connectedFrame ? 0 : root.borderWidth * root.desktopScale
        border.color: ShellTheme.shellBorder
        Rectangle {
            visible: root.connectedFrame
            anchors.centerIn: parent
            width: (FrameGeometry.dockCutoutSize + 4) * root.desktopScale
            height: width
            color: FrameGeometry.surfaceColor
            radius: 2 * root.desktopScale
        }
        Text {
            anchors.centerIn: parent
            text: "⚙"
            color: ShellTheme.onSurface
            font.pixelSize: Math.max(1, FrameGeometry.dockIconSize * root.desktopScale)
            Accessible.ignored: true
        }
    }
}
