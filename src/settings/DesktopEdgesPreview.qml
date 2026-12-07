pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root

    required property bool connectedFrame
    property string standaloneDockEdge: "bottom"
    readonly property bool verticalDock: !connectedFrame && standaloneDockEdge === "left"
    property real standaloneTopInset: 0
    property var dockPins: []
    property int dockIconSize: FrameGeometry.dockIconSize
    property int dockItemSpacing: FrameGeometry.defaultDock.itemSpacing
    readonly property DockGeometry dockGeometry: DockGeometry {
        iconSize: root.dockIconSize
        itemSpacing: root.dockItemSpacing
    }
    required property bool dockVisible
    required property real desktopScale
    required property int railThickness
    required property int innerRadius
    property BarWidgetPopout popout: null
    property FrameNotificationBanner banner: null
    required property int renderedBarHeight
    required property int borderWidth
    required property int cornerRadius

    readonly property real availableLength: verticalDock ? Math.max(0, height - standaloneTopInset) : width
    readonly property int dockLength: dockGeometry.visibleLength(dockPins.length + 1,
        desktopScale > 0 ? availableLength / desktopScale : 0, connectedFrame ? railThickness : 8)
    readonly property real sideInset: connectedFrame ? railThickness * desktopScale : 0
    readonly property real dockReservation: dockVisible
        ? (dockGeometry.bodySize + (connectedFrame ? 0 : 8)) * desktopScale : 0
    readonly property real leftInset: sideInset + (verticalDock ? dockReservation : 0)
    readonly property real bottomInset: sideInset + (verticalDock ? 0 : dockReservation)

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
        dockWidth: root.dockLength
        dockGeometry: root.dockGeometry
        scale: root.desktopScale
        transformOrigin: Item.TopLeft
    }

    Rectangle {
        objectName: "dockPreviewSurface"
        clip: true
        x: root.verticalDock ? 8 * root.desktopScale : (parent.width - width) / 2
        y: root.verticalDock ? root.standaloneTopInset + (root.availableLength - height) / 2
            : parent.height - height - (root.connectedFrame ? root.railThickness : 8) * root.desktopScale
        visible: root.dockVisible
        width: (root.verticalDock ? root.dockGeometry.bodySize : root.dockLength) * root.desktopScale
        height: (root.verticalDock ? root.dockLength : root.dockGeometry.bodySize) * root.desktopScale
        radius: root.connectedFrame ? 0 : Math.min(root.dockGeometry.bodySize / 2, root.cornerRadius) * root.desktopScale
        color: root.connectedFrame ? "transparent" : ShellTheme.floating
        border.width: root.connectedFrame ? 0 : root.borderWidth * root.desktopScale
        border.color: ShellTheme.shellBorder
        Rectangle {
            visible: root.connectedFrame
            anchors.centerIn: parent
            width: parent.width - (root.dockGeometry.bodySize - root.dockGeometry.cutoutSize - 4) * root.desktopScale
            height: (root.dockGeometry.cutoutSize + 4) * root.desktopScale
            color: FrameGeometry.surfaceColor
            radius: 2 * root.desktopScale
        }
        Grid {
            columns: root.verticalDock ? 1 : root.dockPins.length + 1
            x: root.dockGeometry.padding * root.desktopScale
            y: root.dockGeometry.padding * root.desktopScale
            spacing: root.dockGeometry.itemSpacing * root.desktopScale

            Text {
                width: root.dockIconSize * root.desktopScale
                height: width
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: "⚙"
                color: ShellTheme.onSurface
                font.pixelSize: Math.max(1, height)
                Accessible.ignored: true
            }

            Repeater {
                model: root.dockPins
                Item {
                    id: pin
                    required property var modelData
                    required property int index
                    objectName: "dockPreviewPinnedApp" + index
                    width: root.dockIconSize * root.desktopScale
                    height: width

                    Image {
                        id: pinIcon
                        anchors.fill: parent
                        sourceSize.width: width
                        sourceSize.height: height
                        source: pin.modelData.iconSource || ""
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: pinIcon.status !== Image.Ready
                        text: (pin.modelData.name || "").charAt(0).toUpperCase()
                        textFormat: Text.PlainText
                        color: ShellTheme.onSurface
                        font.pixelSize: Math.max(1, parent.height * 0.75)
                    }
                }
            }
        }
    }
}
