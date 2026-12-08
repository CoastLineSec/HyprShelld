pragma ComponentBehavior: Bound

import QtQuick

// Keep a revealed bar open while the pointer moves from the screen edge to a
// floating bar. Only that crossing gets extra time; normal dismissal stays
// at the same 250ms delay as an attached bar.
Item {
    id: root

    property bool autoHideEnabled: false
    property bool edgeHovered: false
    property bool bodyHovered: false
    property bool popoutActive: false
    property int floatingGap: 0
    readonly property bool interacting: edgeHovered || bodyHovered || popoutActive
    readonly property bool revealed: hoverLease || interacting
    readonly property int delayInterval: hideDelay.interval
    property bool hoverLease: false
    property bool crossingFromEdge: false

    visible: false
    width: 0
    height: 0

    function setEdgeHovered(hovered: bool) {
        if (edgeHovered && !hovered && !bodyHovered && !popoutActive)
            crossingFromEdge = true;
        edgeHovered = hovered;
    }

    function reset() {
        hideDelay.stop();
        hoverLease = false;
        crossingFromEdge = false;
        edgeHovered = false;
    }

    onInteractingChanged: {
        if (interacting) {
            hideDelay.stop();
            hoverLease = true;
            if (bodyHovered || popoutActive)
                crossingFromEdge = false;
        } else {
            const gap = Math.max(0, Math.min(32, floatingGap));
            hideDelay.interval = 250 + (crossingFromEdge ? gap * 20 : 0);
            crossingFromEdge = false;
            hideDelay.restart();
        }
    }
    onAutoHideEnabledChanged: { if (!autoHideEnabled) reset(); }

    Timer {
        id: hideDelay
        interval: 250
        onTriggered: { if (!root.interacting) root.hoverLease = false; }
    }
}
