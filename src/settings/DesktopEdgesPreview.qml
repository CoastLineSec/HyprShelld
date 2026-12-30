pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root

    property var desktop: null
    property string mode: ShellTheme.effectiveMode
    readonly property color surface: desktop ? desktop.colorFor(mode, "floating") : ShellTheme.floating
    readonly property color frameSurface: Qt.alpha(surface, 1)
    readonly property color ink: desktop ? desktop.colorFor(mode, "onSurface") : ShellTheme.onSurface
    required property bool connectedFrame
    property string dockEdge: "bottom"
    property string barEdge: "top"
    readonly property bool verticalDock: FrameGeometry.vertical(dockEdge)
    property real barReservation: 0
    property string visibilityMode: "always"
    property bool windowOverlaps: false
    property bool maximized: false
    readonly property bool dockShown: dockVisible && (visibilityMode === "always" || reveal.hovered
        || (visibilityMode === "dodge" && !windowOverlaps))
    readonly property rect dockRect: dockShown ? Qt.rect(dock.x, dock.y, dock.width, dock.height) : Qt.rect(0, 0, 0, 0)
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

    readonly property real alongBar: (maximized || !connectedFrame) && verticalDock !== FrameGeometry.vertical(barEdge)
        ? (connectedFrame ? Math.max(sideInset, barReservation) : barReservation) : 0
    readonly property real availableLength: Math.max(0, (verticalDock ? height : width) - alongBar)
    readonly property real startInset: barEdge === "top" || barEdge === "left" ? alongBar : 0
    // Settings is open while previewing. A pinned instance already owns its slot.
    readonly property bool settingsPinned: dockPins.some(pin =>
        pin.desktopId === "io.github.CoastLineSec.HyprShelld.Settings.desktop")
    readonly property int iconCount: dockPins.length + (settingsPinned ? 0 : 1)
    readonly property int dockLength: dockGeometry.visibleLength(iconCount,
        desktopScale > 0 ? availableLength / desktopScale : 0,
        connectedFrame ? FrameGeometry.dockLengthInset(railThickness, renderedBarHeight, barEdge, dockEdge) : dockGeometry.standaloneMargin)
    readonly property real sideInset: connectedFrame ? railThickness * desktopScale : 0
    readonly property real dockMargin: maximized ? 0 : (connectedFrame ? railThickness : dockGeometry.standaloneMargin) * desktopScale
    readonly property real dockReservation: connectedFrame
        ? FrameGeometry.frameDockReservation(railThickness, dockGeometry.bodySize, dockShown, maximized, visibilityMode) * desktopScale
        : dockShown && (maximized || visibilityMode === "always") ? dockGeometry.bodySize * desktopScale + dockMargin : 0
    readonly property bool spacingSynced: !!desktop?.bar?.spacingDraftSync
        && desktop?.appearance?.managementState === "managed"
        && desktop?.appearance?.sharedSpacingSyncState === "current"
    function inset(edge: string): real {
        if (connectedFrame && edge === barEdge && barReservation > 0) {
            const inner = desktop?.preferences?.editingGap ?? desktop?.bar?.spacingDraftInner ?? 0;
            return FrameGeometry.frameBarReservation(railThickness, renderedBarHeight, edge,
                maximized, spacingSynced ? inner : 0) * desktopScale;
        }
        return Math.max(sideInset, edge === barEdge ? barReservation : 0, edge === dockEdge ? dockReservation : 0);
    }
    readonly property real leftInset: inset("left")
    readonly property real rightInset: inset("right")
    readonly property real topInset: inset("top")
    readonly property real bottomInset: inset("bottom")

    Accessible.ignored: true

    FrameOutline {
        objectName: "layoutPreviewFrame"
        surfaceColor: root.frameSurface
        visible: root.connectedFrame
        width: root.desktopScale > 0 ? root.width / root.desktopScale : 0
        height: root.desktopScale > 0 ? root.height / root.desktopScale : 0
        railThickness: root.railThickness
        innerRadius: root.innerRadius
        popout: root.popout
        banner: root.banner
        barHeight: root.renderedBarHeight
        barEdge: root.barEdge
        dockEdge: root.dockEdge
        hasDock: root.dockShown
        dockAttached: root.maximized
        dockWidth: root.dockLength
        dockGeometry: root.dockGeometry
        scale: root.desktopScale
        transformOrigin: Item.TopLeft
    }

    Rectangle {
        objectName: "dockPreviewSurface"
        clip: true
        id: dock
        x: root.verticalDock ? (root.dockEdge === "left" ? root.dockMargin : parent.width - width - root.dockMargin)
            : root.startInset + (root.availableLength - width) / 2
        y: !root.verticalDock ? (root.dockEdge === "top" ? root.dockMargin : parent.height - height - root.dockMargin)
            : root.startInset + (root.availableLength - height) / 2
        visible: root.dockShown
        readonly property real along: root.maximized ? root.availableLength : root.dockLength * root.desktopScale
        width: root.verticalDock ? root.dockGeometry.bodySize * root.desktopScale : along
        height: root.verticalDock ? along : root.dockGeometry.bodySize * root.desktopScale
        radius: root.connectedFrame || root.maximized ? 0 : Math.min(root.dockGeometry.bodySize / 2, root.cornerRadius) * root.desktopScale
        color: root.connectedFrame ? (root.maximized ? root.frameSurface : "transparent") : root.surface
        border.width: root.connectedFrame ? 0 : root.borderWidth * root.desktopScale
        border.color: root.desktop ? root.desktop.colorFor(root.mode, "outline") : ShellTheme.shellBorder
        Rectangle {
            visible: root.connectedFrame && !root.maximized
            anchors.centerIn: parent
            readonly property real trim: (root.dockGeometry.bodySize - root.dockGeometry.cutoutSize - 4) * root.desktopScale
            width: parent.width - trim
            height: parent.height - trim
            color: root.frameSurface
            radius: 2 * root.desktopScale
        }
        Grid {
            id: icons
            readonly property bool settingsAtEnd: root.dockPins.length > 0
                && root.dockGeometry.contentLength(root.iconCount) * root.desktopScale <= dock.along
            columns: root.verticalDock ? 1 : root.iconCount
            x: root.maximized && !root.verticalDock ? Math.max(root.dockGeometry.padding * root.desktopScale, (dock.width - width) / 2)
                : root.dockGeometry.padding * root.desktopScale
            y: root.maximized && root.verticalDock ? Math.max(root.dockGeometry.padding * root.desktopScale, (dock.height - height) / 2)
                : root.dockGeometry.padding * root.desktopScale
            spacing: root.dockGeometry.itemSpacing * root.desktopScale

            component SettingsIcon: Image {
                objectName: visible ? "dockPreviewSettings" : ""
                width: root.dockIconSize * root.desktopScale
                height: width
                source: ShellTheme.appIcon("Settings", root.mode)
                fillMode: Image.PreserveAspectFit
                Accessible.ignored: true
            }

            SettingsIcon { visible: !root.settingsPinned && !icons.settingsAtEnd }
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
                        source: ShellTheme.desktopIcon(pin.modelData.desktopId, root.mode)
                            || root.desktop?.themedIcon(pin.modelData.iconName
                                || (pin.modelData.desktopId ?? "").replace(/\.desktop$/, ""), pin.modelData.iconSource || "")
                            || pin.modelData.iconSource || ""
                        fillMode: Image.PreserveAspectFit
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: pinIcon.status !== Image.Ready
                        text: (pin.modelData.name || "").charAt(0).toUpperCase()
                        textFormat: Text.PlainText
                        color: root.ink
                        font.family: root.desktop?.fontFamily ?? ShellTheme.fontFamily
                        font.pixelSize: Math.max(1, parent.height * 0.75)
                    }
                }
            }
            SettingsIcon { visible: !root.settingsPinned && icons.settingsAtEnd }
        }
    }
    Item {
        visible: root.dockVisible && root.visibilityMode !== "always"
        readonly property real reach: root.dockShown ? root.dockGeometry.bodySize * root.desktopScale + root.dockMargin : 4
        x: root.verticalDock ? (root.dockEdge === "right" ? parent.width - width : 0) : dock.x
        y: root.verticalDock ? dock.y : (root.dockEdge === "bottom" ? parent.height - height : 0)
        width: root.verticalDock ? reach : dock.width
        height: root.verticalDock ? dock.height : reach
        HoverHandler { id: reveal }
    }
}
