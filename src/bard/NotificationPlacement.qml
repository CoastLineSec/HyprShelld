pragma ComponentBehavior: Bound

import QtQuick

// All rectangles are in logical coordinates on the receiving output.
// Keep the bar's side choice independent of any temporary obstacles.
QtObject {
    required property bool enabled
    required property bool outputAvailable
    required property var notification
    required property rect area
    required property size cardSize
    property bool framed: false
    property bool fullscreen: false
    property bool centerOpen: false
    property rect panel
    readonly property bool permitted: enabled && outputAvailable && !fullscreen && (framed || !centerOpen)
    readonly property var cornerNotice: permitted && !framed ? notification : null
    readonly property int gap: 12

    readonly property bool panelOpen: panel.width > 0 && panel.height > 0
    readonly property bool left: notification?.side === "left"
    readonly property real rightX: area.right - cardSize.width
    readonly property real normalX: left ? area.x : rightX
    property var held: null

    function overlaps(x: real, y: real): bool {
        return panelOpen && x < panel.right && x + cardSize.width > panel.x
            && y < panel.bottom && y + cardSize.height > panel.y;
    }

    readonly property point position: {
        const x = normalX;
        const y = area.y;
        if (!panelOpen && held && held.id === notification?.id
                && held.x >= area.x && held.x <= rightX && held.y >= y
                && held.y + cardSize.height <= area.bottom)
            return Qt.point(held.x, held.y);
        if (!overlaps(x, y))
            return Qt.point(x, y);
        const beside = left ? Math.ceil(panel.right + gap) : Math.floor(panel.x - gap - cardSize.width);
        if (beside >= area.x && beside <= rightX)
            return Qt.point(beside, y);
        const opposite = left ? rightX : area.x;
        if (!overlaps(opposite, y))
            return Qt.point(opposite, y);
        const below = Math.ceil(panel.bottom + gap);
        if (below + cardSize.height <= area.bottom)
            return Qt.point(x, below);
        // No free rectangle. Keep the notice visible and shield the panel.
        return Qt.point(x, y);
    }
    readonly property bool blockBody: overlaps(position.x, position.y)

    // Reaching for dismiss may itself close the panel. Keep that button
    // still until the current notice goes away or another panel opens.
    function remember() {
        if (!cornerNotice)
            held = null;
        else if (panelOpen)
            held = {id: cornerNotice.id, x: position.x, y: position.y};
    }
    onPositionChanged: remember()
    onCornerNoticeChanged: remember()
    onPanelOpenChanged: { if (panelOpen) remember(); }
}
