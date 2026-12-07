pragma ComponentBehavior: Bound

import QtQuick
import "FrameOutlinePath.js" as Outline

FocusScope {
    id: root

    property string barEdge: "top"
    property string dockEdge: "bottom"
    readonly property bool oppositeDock: hasDock && FrameGeometry.relativeEdge(barEdge, dockEdge) === "bottom"
    readonly property int alongExtent: FrameGeometry.vertical(barEdge) ? preferredPanelHeight : preferredPanelWidth
    readonly property int inwardExtent: FrameGeometry.vertical(barEdge) ? preferredPanelWidth : preferredPanelHeight
    required property real anchorX
    required property real barEdgeY
    property real anchorWidth: 40
    property bool requestedOpen: false
    property bool reducedMotion: false
    property real bannerProgress: 0
    property string bannerSide: "right"
    property string attachment: "center"
    readonly property bool cornerAttached: connectedFrame && (attachment === "left" || attachment === "right")
    property bool connectedFrame: false
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property bool hasDock: false
    property DockGeometry dockGeometry: FrameGeometry.defaultDock
    property int dockWidth: dockGeometry.bodySize
    property Component contentComponent: Component {
        WidgetPopoutSample { onDismissRequested: root.dismissRequested() }
    }

    property int preferredPanelWidth: FrameGeometry.widgetPanelWidth
    property int preferredPanelHeight: FrameGeometry.widgetPanelHeight
    readonly property bool hasPanelSpace: motion.fullWidth > 0 && motion.fullHeight > 0
    readonly property real progress: motion.progress
    readonly property alias panelItem: panel
    readonly property rect panelRect: Qt.rect(panel.x, panel.y, panel.width, panel.height)
    readonly property int shoulderRadius: connectedFrame
        ? Math.min(motion.maxShoulder, Math.floor(panel.height / 2)) : 0
    readonly property real bottomRadius: Math.min(14, Math.floor(panel.width / 2), Math.floor(panel.height / 2))
    readonly property real topRadius: Math.round(bottomRadius * motion.separation)

    signal dismissRequested()

    // The native input region uses this same rectangle and its four radii.
    // An overlay covering a whole output never needs to claim the space below the bar.
    QtObject {
        id: motion

        property bool ready: false
        property real progress: 0
        readonly property rect area: {
            if (root.cornerAttached)
                return Outline.cornerArea(root.width, root.height, root.barEdgeY, root.railThickness,
                    root.innerRadius, root.oppositeDock ? root.dockWidth : 0, root.oppositeDock ? root.dockGeometry.bodySize : 0, FrameGeometry.dockShoulderRadius, root.alongExtent);
            if (root.connectedFrame)
                return Outline.popoutArea(root.width, root.height, root.barEdgeY, root.railThickness,
                    root.innerRadius, root.oppositeDock ? root.dockWidth : 0, root.oppositeDock ? root.dockGeometry.bodySize : 0, FrameGeometry.dockShoulderRadius);
            const top = Math.max(0, Math.min(Math.floor(root.height), Math.round(root.barEdgeY)));
            return Qt.rect(0, top, Math.max(0, Math.floor(root.width)), Math.max(0, Math.floor(root.height) - top));
        }
        readonly property int maxShoulder: root.connectedFrame
            ? Math.min(16, Math.floor(area.width / 4), Math.floor(area.height / 2)) : 0
        readonly property real gap: root.connectedFrame ? 0 : Math.min(8, Math.floor(area.height / 4))
        // When a second row is needed, share limited height as the banner opens.
        readonly property real bannerRoom: root.connectedFrame && (root.attachment === root.bannerSide
            || Outline.needsSecondRow(root.width, root.railThickness, root.innerRadius, root.anchorX,
                root.attachment, root.bannerSide, root.alongExtent))
            ? root.bannerProgress : 0
        readonly property real usableHeight: Math.max(0, area.height - gap)
        readonly property real fullHeight: Math.min(root.inwardExtent, usableHeight
            - bannerRoom * Math.min(FrameGeometry.widgetPanelHeight, usableHeight / 2))
        readonly property real fullWidth: root.cornerAttached ? Outline.cornerWidth(area.width, root.alongExtent, root.innerRadius)
            : Math.min(root.alongExtent, area.width - 2 * maxShoulder)
        readonly property real startWidth: Math.max(0, Math.min(fullWidth, root.anchorWidth))
        readonly property real growth: root.connectedFrame ? ease(progress) : ease(progress / 0.68)
        readonly property real separation: root.connectedFrame ? 0 : ease((progress - 0.68) / 0.32)

        function ease(value: real): real {
            const t = Math.max(0, Math.min(1, value));
            return t * t * (3 - 2 * t);
        }
    }

    NumberAnimation {
        id: travel
        target: motion
        property: "progress"
        easing.type: Easing.Linear
    }

    function resetMotion() {
        travel.stop();
        motion.progress = requestedOpen ? 1 : 0;
    }

    function updateMotion() {
        if (!motion.ready)
            return;
        travel.stop();
        const goal = requestedOpen ? 1 : 0;
        if (reducedMotion || motion.progress === goal) {
            motion.progress = goal;
            return;
        }
        // A reversal follows exactly the same path back to the widget.
        travel.from = motion.progress;
        travel.to = goal;
        travel.duration = Math.max(1, Math.round(300 * Math.abs(goal - motion.progress)));
        travel.start();
    }

    Component.onCompleted: {
        motion.ready = true;
        updateMotion();
    }
    onRequestedOpenChanged: updateMotion()
    onReducedMotionChanged: updateMotion()
    Keys.onEscapePressed: event => {
        event.accepted = root.requestedOpen;
        if (event.accepted)
            root.dismissRequested();
    }

    Rectangle {
        id: panel

        x: root.cornerAttached ? (root.attachment === "left" ? motion.area.x : motion.area.right - width)
            : Math.max(motion.area.x + root.shoulderRadius,
            Math.min(motion.area.x + motion.area.width - root.shoulderRadius - width, Math.round(root.anchorX - width / 2)))
        y: motion.area.y + Math.round(motion.gap * motion.separation)
        width: root.cornerAttached ? motion.fullWidth : Math.round(motion.startWidth + (motion.fullWidth - motion.startWidth) * motion.growth)
        height: Math.round(motion.fullHeight * motion.growth)
        visible: root.progress > 0 && width > 0 && height > 0
        color: root.connectedFrame ? "transparent" : ShellTheme.card
        border.color: ShellTheme.outline
        border.width: root.connectedFrame ? 0 : 1
        topLeftRadius: root.topRadius
        topRightRadius: root.topRadius
        bottomLeftRadius: root.bottomRadius
        bottomRightRadius: root.bottomRadius
        clip: true

        EdgePlane {
            anchors.fill: parent
            edge: root.barEdge
            inverse: true
            Loader {
                // Clip the fitted content as the panel moves. Relaying the
                // animated side-panel width to wrapped text can stall layout.
                anchors.centerIn: parent
                width: Math.max(0, Math.round(FrameGeometry.vertical(root.barEdge) ? motion.fullHeight : motion.fullWidth))
                height: Math.max(0, Math.round(FrameGeometry.vertical(root.barEdge) ? motion.fullWidth : motion.fullHeight))
                opacity: motion.ease((motion.growth - 0.65) / 0.35)
                enabled: root.requestedOpen && opacity === 1
                focus: true
                sourceComponent: root.contentComponent
            }
        }
    }
}
