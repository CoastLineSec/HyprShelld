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
    property bool cardVisible: false
    property bool fullscreen: false
    property bool centerOpen: false
    property bool panelRequested: true
    property rect panel
    property rect firewall
    // A shrinking layer stretches its last row during compositor animations.
    // Reserve room for both body lines and actions. Grow for taller fonts,
    // but only the visible card participates in placement and hit testing.
    property int surfaceHeight: 192
    onCardSizeChanged: {
        if (cardSize.height > surfaceHeight)
            surfaceHeight = Math.ceil(cardSize.height);
    }
    readonly property bool permitted: enabled && outputAvailable && !fullscreen && (framed || !centerOpen)
    readonly property var cornerNotice: permitted && !framed ? notification : null
    readonly property int gap: 12

    // During retraction the panel loses its dock offset before unmapping.
    // Its transient bounds must not move the dismiss button.
    readonly property bool panelOpen: panelRequested && panel.width > 0 && panel.height > 0
    // The compositor can change reservations without mapping a new layer.
    // Use the known area immediately. A text replacement has the same ID.
    signal workAreaRequested()
    readonly property double cornerId: cornerNotice?.id ?? 0
    onCornerIdChanged: { if (cornerId) workAreaRequested(); }

    // Freeze only geometry during the slide out. A replacement, even
    // with a reused ID, is placed from its own side and current obstacles.
    property var lastGeometry: null
    readonly property bool left: cornerNotice ? cornerNotice.side === "left" : cardVisible && !!lastGeometry?.left
    onCardVisibleChanged: { if (!cardVisible) lastGeometry = null; }
    readonly property real rightX: area.right - cardSize.width
    readonly property real normalX: left ? area.x : rightX
    property var held: null

    function overlaps(rectangle: rect, x: real, y: real): bool {
        return rectangle.width > 0 && rectangle.height > 0
            && x < rectangle.right && x + cardSize.width > rectangle.x
            && y < rectangle.bottom && y + cardSize.height > rectangle.y;
    }

    function clearPrompt(x: real, y: real): real {
        return overlaps(firewall, x, y) ? Math.ceil(firewall.bottom + gap) : y;
    }

    readonly property point position: {
        if (!cornerNotice && cardVisible && lastGeometry)
            return lastGeometry.position;
        const x = normalX;
        const y = clearPrompt(x, area.y);
        const lastY = area.bottom - cardSize.height;
        if (!panelOpen && held && held.id === cornerNotice?.id
                && held.x >= area.x && held.x <= rightX) {
            const kept = clearPrompt(held.x, Math.max(area.y, held.y));
            if (kept <= lastY)
                return Qt.point(held.x, kept);
        }
        if (!panelOpen || !overlaps(panel, x, y))
            return Qt.point(x, y);
        const beside = left ? Math.ceil(panel.right + gap) : Math.floor(panel.x - gap - cardSize.width);
        const sideY = clearPrompt(beside, area.y);
        if (beside >= area.x && beside <= rightX && sideY <= lastY)
            return Qt.point(beside, sideY);
        const opposite = left ? rightX : area.x;
        const otherY = clearPrompt(opposite, area.y);
        if (otherY <= lastY && !overlaps(panel, opposite, otherY))
            return Qt.point(opposite, otherY);
        const below = clearPrompt(x, Math.ceil(panel.bottom + gap));
        if (below <= lastY)
            return Qt.point(x, below);
        // No free rectangle. Keep the notice visible and shield the panel.
        return Qt.point(x, y);
    }
    readonly property bool blockBody: !!cornerNotice && overlaps(panel, position.x, position.y)

    // Choose the layer before the popout maps. Its geometry becomes
    // available after mapping, when an overlap can be ruled out.
    readonly property bool shieldPanel: !!cornerNotice && (!panelOpen || blockBody)

    // Reaching for dismiss may itself close the panel. Keep that button
    // still until the current notice goes away or another panel opens.
    function remember() {
        if (!cornerNotice) {
            held = null;
            return;
        }
        lastGeometry = {left: cornerNotice.side === "left", position};
        if (panelOpen) {
            const x = position.x;
            const y = position.y;
            held = x === normalX && y === clearPrompt(x, area.y) ? null
                : {id: cornerNotice.id, x, y: y === clearPrompt(x, area.y) ? area.y : y};
        }
    }
    onPositionChanged: remember()
    onCornerNoticeChanged: remember()
    onPanelOpenChanged: {
        if (panelOpen && cornerNotice) {
            remember();
            workAreaRequested();
        }
    }
}
