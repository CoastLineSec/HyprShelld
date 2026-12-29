pragma ComponentBehavior: Bound

import QtQuick
import "FrameOutlinePath.js" as Outline

FocusScope {
    id: root

    enum Kind { NoPanel, Sample, Notifications, Calendar, Tray, Audio, Microphone, ApproximateLocation, UnitConverter, Network, Power, Bluetooth, Media, ActiveWindow, SystemMonitor, KeyboardLayout, NightLight, KeepAwake, ScratchPad, Weather, PrivacyIndicator, ControlCenter }

    property string barEdge: "top"
    property string dockEdge: "bottom"
    property bool dockAttached: false
    readonly property int alongExtent: FrameGeometry.vertical(barEdge) ? preferredPanelHeight : preferredPanelWidth
    readonly property int inwardExtent: FrameGeometry.vertical(barEdge) ? preferredPanelWidth : preferredPanelHeight
    required property real anchorX
    required property real barEdgeY
    property real anchorWidth: 40
    property bool requestedOpen: false
    property bool reducedMotion: false
    readonly property int travelDuration: reducedMotion ? 0 : !ControlMetrics.active ? 300
        : !ControlMetrics.motionEnabled ? 0 : ControlMetrics.fluid ? 320 : ControlMetrics.structured ? 210 : 260
    property real bannerProgress: 0
    property string bannerSide: "right"
    property string attachment: "center"
    readonly property bool cornerAttached: connectedFrame && (attachment === "left" || attachment === "right")
    property bool connectedFrame: false
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property bool hasDock: false
    // The mapped standalone dock body in this item's along/inward coordinates.
    property rect standaloneDockRect: Qt.rect(0, 0, 0, 0)
    property DockGeometry dockGeometry: FrameGeometry.defaultDock
    property int dockWidth: dockGeometry.bodySize
    readonly property var opening: Outline.openingMetrics(width, height, barEdgeY, railThickness, innerRadius,
        hasDock ? FrameGeometry.relativeEdge(barEdge, dockEdge) : "", dockAttached, dockWidth, dockGeometry.bodySize,
        FrameGeometry.dockShoulderRadius)
    property Component contentComponent: Component {
        WidgetPopoutSample { onDismissRequested: root.dismissRequested() }
    }

    property int preferredPanelWidth: FrameGeometry.widgetPanelWidth
    property int preferredPanelHeight: FrameGeometry.widgetPanelHeight
    readonly property bool hasPanelSpace: motion.fullWidth > 0 && motion.fullHeight > 0
    readonly property real progress: motion.progress
    readonly property alias panelItem: panel
    readonly property rect panelRect: Qt.rect(panel.x, panel.y, panel.width, panel.height)
    // Reserve the final detached position from the first animation frame.
    readonly property rect detachedRect: Qt.rect(motion.fitX(motion.area, motion.fullWidth),
        motion.area.y + motion.gap, motion.fullWidth, motion.fullHeight)
    readonly property int shoulderRadius: connectedFrame
        ? Math.min(motion.maxShoulder, Math.floor(panel.height / 2)) : 0
    // FrameOutline owns the connected contour. Detached corners also define the input mask.
    readonly property int panelRadius: connectedFrame || !ControlMetrics.active ? 14
        : ControlMetrics.fluid ? 20 : ControlMetrics.structured ? 8 : ControlMetrics.precise ? 4 : 14
    readonly property real bottomRadius: Math.min(panelRadius, Math.floor(panel.width / 2), Math.floor(panel.height / 2))
    readonly property real topRadius: Math.round(bottomRadius * motion.separation)

    signal dismissRequested()

    // The native input region uses this same rectangle and its four radii.
    // An overlay covering a whole output never needs to claim the space below the bar.
    QtObject {
        id: motion

        property bool ready: false
        property real progress: 0
        readonly property int detachedGap: 8

        function fitX(area: rect, panelWidth: real): real {
            return Math.max(area.x, Math.min(area.right - panelWidth, Math.round(root.anchorX - panelWidth / 2)));
        }

        function fittedHeight(available: real): real {
            return Math.min(root.inwardExtent, available - Math.min(detachedGap, Math.floor(available / 4)));
        }

        function standaloneArea(): rect {
            const width = Math.max(0, Math.floor(root.width));
            const bottom = Math.max(0, Math.floor(root.height));
            const top = Math.max(0, Math.min(bottom, Math.round(root.barEdgeY)));
            const whole = Qt.rect(0, top, width, bottom - top);
            const dock = root.standaloneDockRect;
            const panelWidth = Math.min(width, root.alongExtent);
            const panelX = fitX(whole, panelWidth);
            if (dock.width <= 0 || dock.height <= 0 || dock.bottom <= top || dock.y >= bottom
                    || panelX + panelWidth <= dock.x - detachedGap || panelX >= dock.right + detachedGap
                    || top + Math.min(whole.height, root.inwardExtent + detachedGap) <= dock.y - detachedGap)
                return whole;

            // Every candidate starts at the same bar. Prefer a full-size panel;
            // when several positions fit, stay closest to the invoking widget.
            const beside = Math.min(width, Math.max(0, Math.ceil(dock.right + detachedGap)));
            const candidates = [
                Qt.rect(0, top, width, Math.max(0, Math.min(whole.height, Math.floor(dock.y - detachedGap) - top))),
                Qt.rect(0, top, Math.max(0, Math.min(width, Math.floor(dock.x - detachedGap))), whole.height),
                Qt.rect(beside, top, width - beside, whole.height)
            ];
            let best = whole;
            let bestSize = -1;
            let bestDistance = Infinity;
            for (const candidate of candidates) {
                const fittedWidth = Math.min(candidate.width, root.alongExtent);
                const size = fittedWidth * fittedHeight(candidate.height);
                const distance = Math.abs(fitX(candidate, fittedWidth) + fittedWidth / 2 - root.anchorX);
                if (size > bestSize || (size === bestSize && distance < bestDistance)) {
                    best = candidate;
                    bestSize = size;
                    bestDistance = distance;
                }
            }
            return best;
        }
        readonly property rect area: {
            if (root.cornerAttached)
                return Outline.cornerArea(root.opening, root.alongExtent, root.innerRadius);
            if (root.connectedFrame)
                return Outline.popoutArea(root.opening);
            return standaloneArea();
        }
        readonly property int maxShoulder: root.connectedFrame
            ? Math.min(16, Math.floor(area.width / 4), Math.floor(area.height / 2)) : 0
        readonly property real gap: root.connectedFrame ? 0 : Math.min(detachedGap, Math.floor(area.height / 4))
        // When a second row is needed, share limited height as the banner opens.
        readonly property real bannerRoom: root.connectedFrame && (root.attachment === root.bannerSide
            || Outline.needsSecondRow(root.opening, root.innerRadius, root.anchorX,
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

        function standaloneX(panelWidth: real, depth: real): real {
            const target = fitX(area, panelWidth);
            const anchored = fitX(Qt.rect(0, 0, Math.floor(root.width), 0), panelWidth);
            if (target === anchored)
                return target;
            // Approach the displaced position as the panel reaches the dock.
            // At zero height the contour contracts onto the original widget.
            const runway = Math.max(1, root.standaloneDockRect.y - detachedGap - area.y);
            const approach = Math.min(1, depth / runway);
            return Math.round(anchored + (target - anchored) * approach);
        }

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
        if (travelDuration === 0 || motion.progress === goal) {
            motion.progress = goal;
            return;
        }
        // A reversal follows exactly the same path back to the widget.
        travel.from = motion.progress;
        travel.to = goal;
        travel.duration = Math.max(1, Math.round(travelDuration * Math.abs(goal - motion.progress)));
        travel.start();
    }

    Component.onCompleted: {
        motion.ready = true;
        updateMotion();
    }
    onRequestedOpenChanged: updateMotion()
    onTravelDurationChanged: updateMotion()
    Keys.onEscapePressed: event => {
        event.accepted = root.requestedOpen;
        if (event.accepted)
            root.dismissRequested();
    }

    Rectangle {
        id: panel

        x: !root.connectedFrame ? motion.standaloneX(width, height + y - motion.area.y)
            : root.cornerAttached ? (root.attachment === "left" ? motion.area.x : motion.area.right - width)
            : Math.max(motion.area.x + root.shoulderRadius,
            Math.min(motion.area.x + motion.area.width - root.shoulderRadius - width, Math.round(root.anchorX - width / 2)))
        y: motion.area.y + Math.round(motion.gap * motion.separation)
        width: root.cornerAttached ? motion.fullWidth : Math.round(motion.startWidth + (motion.fullWidth - motion.startWidth) * motion.growth)
        height: Math.round(motion.fullHeight * motion.growth)
        visible: root.progress > 0 && width > 0 && height > 0
        color: root.connectedFrame ? "transparent" : ShellTheme.floating
        gradient: !root.connectedFrame && ControlMetrics.active && ControlMetrics.fluid
            && !ControlMetrics.highContrast ? wash : null
        Gradient {
            id: wash
            GradientStop { position: 0; color: ShellTheme.overlay(ShellTheme.primary, 0.09, ShellTheme.card) }
            GradientStop { position: 0.65; color: ShellTheme.card }
        }
        border.color: ControlMetrics.active && ControlMetrics.highContrast ? ShellTheme.onSurface
            : ControlMetrics.active && ControlMetrics.precise
                ? ShellTheme.overlay(ShellTheme.onSurface, 0.35, ShellTheme.card) : ShellTheme.divider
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
                // Capture the first keystroke even if the pad is still unfolding.
                enabled: root.requestedOpen && (opacity === 1 || item instanceof ScratchPadPanel)
                focus: true
                sourceComponent: root.contentComponent
            }
        }
    }
}
