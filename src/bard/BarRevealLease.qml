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
    property bool revealed: false
    readonly property int delayInterval: hideDelay.interval

    visible: false

    function updateReveal(gap: int) {
        if (!autoHideEnabled)
            return;
        if (edgeHovered || bodyHovered || popoutActive) {
            hideDelay.stop();
            revealed = true;
        } else if (revealed) {
            hideDelay.interval = 250 + 20 * Math.max(0, Math.min(32, gap));
            hideDelay.restart();
        }
    }

    function reset() {
        edgeHovered = false;
        hideDelay.stop();
        revealed = autoHideEnabled && (bodyHovered || popoutActive);
    }

    onEdgeHoveredChanged: updateReveal(floatingGap)
    onBodyHoveredChanged: updateReveal(0)
    onPopoutActiveChanged: updateReveal(0)
    onAutoHideEnabledChanged: {
        if (autoHideEnabled)
            updateReveal(0);
        else
            reset();
    }

    Timer {
        id: hideDelay
        interval: 250
        onTriggered: root.revealed = false
    }
}
