pragma ComponentBehavior: Bound

import QtQuick

FocusScope {
    id: root

    required property real anchorX
    required property real barEdgeY
    property real anchorWidth: 40
    property bool requestedOpen: false
    property bool reducedMotion: false
    property Component contentComponent: Component {
        WidgetPopoutSample { onDismissRequested: root.dismissRequested() }
    }

    readonly property real progress: motion.progress
    readonly property alias panelItem: panel
    readonly property real bottomRadius: Math.min(14, Math.floor(panel.width / 2), Math.floor(panel.height / 2))
    readonly property real topRadius: Math.round(bottomRadius * motion.separation)

    signal dismissRequested()

    // The native input region uses this same rectangle and its four radii.
    // An overlay covering a whole output never needs to claim the space below the bar.
    QtObject {
        id: motion

        property bool ready: false
        property real progress: 0
        readonly property real edgeY: Math.max(0, Math.min(Math.floor(root.height), Math.round(root.barEdgeY)))
        readonly property real availableHeight: Math.max(0, Math.floor(root.height) - edgeY)
        readonly property real gap: Math.min(8, Math.floor(availableHeight / 4))
        readonly property real fullHeight: Math.min(88, availableHeight - gap)
        readonly property real fullWidth: Math.max(0, Math.min(224, Math.floor(root.width)))
        readonly property real startWidth: Math.max(0, Math.min(fullWidth, root.anchorWidth))
        readonly property real growth: ease(progress / 0.68)
        readonly property real separation: ease((progress - 0.68) / 0.32)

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

        x: Math.max(0, Math.min(Math.floor(root.width) - width, Math.round(root.anchorX - width / 2)))
        y: motion.edgeY + Math.round(motion.gap * motion.separation)
        width: Math.round(motion.startWidth + (motion.fullWidth - motion.startWidth) * motion.growth)
        height: Math.round(motion.fullHeight * motion.growth)
        visible: root.progress > 0 && width > 0 && height > 0
        color: ShellTheme.card
        border.color: ShellTheme.outline
        border.width: 1
        topLeftRadius: root.topRadius
        topRightRadius: root.topRadius
        bottomLeftRadius: root.bottomRadius
        bottomRightRadius: root.bottomRadius
        clip: true

        Loader {
            anchors.fill: parent
            opacity: motion.ease((motion.growth - 0.65) / 0.35)
            enabled: root.requestedOpen && opacity === 1
            sourceComponent: root.contentComponent
        }
    }
}
