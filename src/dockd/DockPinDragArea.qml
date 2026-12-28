pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

MouseArea {
    id: root

    required property DockGeometry dockGeometry
    required property Flickable viewport
    required property var pins
    required property int itemCount
    required property real cornerRadius
    required property string joinedEdge
    required property bool ready
    property bool vertical: false
    signal pinClicked(string desktopId)
    signal dropRequested(string desktopId, string targetId, var expectedPins)

    // Keep ownership of the press even if the live window model rebuilds its delegates.
    x: viewport.contentX
    y: viewport.contentY
    width: viewport.width
    height: viewport.height
    acceptedButtons: Qt.LeftButton
    hoverEnabled: true
    preventStealing: armed
    cursorShape: dragging ? Qt.ClosedHandCursor : armed ? Qt.OpenHandCursor : Qt.ArrowCursor
    focus: armed
    Keys.onEscapePressed: cancel()

    property var expectedPins: []
    property int sourceIndex: -1
    property point pressPoint: Qt.point(0, 0)
    property point pointer: Qt.point(0, 0)
    property real pressContentPosition: 0
    property bool armed: false
    property bool moved: false
    property bool dragging: false
    readonly property int hoveredIndex: containsMouse ? slotAt(mouseX, mouseY) : -1
    readonly property int targetIndex: dragging ? pinAt(pointer.x, pointer.y) : -1
    readonly property real scrollOffset: vertical ? viewport.contentY : viewport.contentX
    readonly property real viewportLength: vertical ? height : width

    // Settings remains model index zero. Put it at the end only when it
    // stays visible without scrolling, keeping all pin offsets stable.
    readonly property bool settingsAtEnd: itemCount > 1 && dockGeometry.contentLength(itemCount) <= viewportLength

    function modelIndex(slot: int): int {
        return settingsAtEnd ? (slot + 1) % itemCount : slot;
    }

    function displayOrder(items) {
        return settingsAtEnd && items.length > 1 ? items.slice(1).concat(items[0]) : items;
    }

    function positionAlongDock(x: real, y: real): real {
        return vertical ? y : x;
    }

    function scrollTo(offset: real) {
        if (vertical)
            viewport.contentY = offset;
        else
            viewport.contentX = offset;
    }

    function slotAt(x: real, y: real): int {
        if (!itemCount || x < 0 || x >= width || y < 0 || y >= height)
            return -1;
        const radius = Math.min(cornerRadius, width / 2, height / 2);
        const dx = Math.max(0, radius - Math.min(x, width - x));
        const dy = Math.max(0, radius - Math.min(y, height - y));
        const squareCorner = (joinedEdge === "top" && y < height / 2) || (joinedEdge === "bottom" && y >= height / 2)
            || (joinedEdge === "left" && x < width / 2) || (joinedEdge === "right" && x >= width / 2);
        if (!squareCorner && dx * dx + dy * dy > radius * radius)
            return -1;
        const slot = Math.max(0, Math.min(itemCount - 1, Math.floor((positionAlongDock(x, y) + scrollOffset
            - root.dockGeometry.edgeAdjustment) / root.dockGeometry.itemStep)));
        return modelIndex(slot);
    }

    function pinAt(x: real, y: real): int {
        const index = slotAt(x, y);
        return index > 0 && index <= pins.length ? index : -1;
    }

    function shiftFor(index: int): real {
        if (targetIndex < 1)
            return 0;
        if (index === sourceIndex)
            return positionAlongDock(pointer.x, pointer.y) + scrollOffset - pressContentPosition;
        if (sourceIndex < index && index <= targetIndex)
            return -root.dockGeometry.itemStep;
        if (targetIndex <= index && index < sourceIndex)
            return root.dockGeometry.itemStep;
        return 0;
    }

    function cancel() {
        hold.stop();
        sourceIndex = -1;
        expectedPins = [];
        dragging = false;
        armed = false;
        moved = false;
    }

    function track(x: real, y: real) {
        pointer = Qt.point(x, y);
        if (!moved && Math.hypot(x - pressPoint.x, y - pressPoint.y) > 5) {
            moved = true;
            if (armed)
                dragging = true;
            else
                hold.stop();
        }
    }

    onPressed: mouse => {
        const index = pinAt(mouse.x, mouse.y);
        if (!ready || pins.length < 2 || index < 1) {
            mouse.accepted = false;
            return;
        }
        expectedPins = pins.slice();
        sourceIndex = index;
        pointer = pressPoint = Qt.point(mouse.x, mouse.y);
        pressContentPosition = positionAlongDock(mouse.x, mouse.y) + scrollOffset;
        hold.restart();
    }
    onPositionChanged: mouse => {
        if (sourceIndex >= 1)
            track(mouse.x, mouse.y);
    }
    onReleased: mouse => {
        if (sourceIndex < 1)
            return;
        track(mouse.x, mouse.y);
        const original = expectedPins;
        const source = original[sourceIndex - 1];
        const target = targetIndex > 0 ? original[targetIndex - 1] : "";
        const click = !moved && pinAt(mouse.x, mouse.y) === sourceIndex;
        cancel();
        if (target && source !== target)
            dropRequested(source, target, original);
        else if (click)
            pinClicked(source);
    }
    onCanceled: cancel()
    Connections {
        target: root.dockGeometry
        function onIconSizeChanged() { root.cancel(); }
        function onItemSpacingChanged() { root.cancel(); }
    }
    onPinsChanged: { if (sourceIndex >= 1) cancel(); }
    onSettingsAtEndChanged: { if (sourceIndex >= 1) cancel(); }
    onVerticalChanged: { if (sourceIndex >= 1) cancel(); }
    onReadyChanged: { if (!ready) cancel(); }

    Timer {
        id: hold
        interval: 500
        onTriggered: {
            root.armed = true;
            root.forceActiveFocus();
        }
    }

    Timer {
        readonly property real pointerPosition: root.positionAlongDock(root.pointer.x, root.pointer.y)
        readonly property int direction: pointerPosition < 18 ? -1
            : pointerPosition > root.viewportLength - 18 ? 1 : 0
        // Stop with the last saved launcher visible instead of scrolling into running-only apps.
        readonly property real savedEnd: root.dockGeometry.contentLength(root.pins.length + 1)
            - (root.itemCount > root.pins.length + 1 ? root.dockGeometry.edgeAdjustment : 0)
        readonly property real contentLength: root.vertical ? root.viewport.contentHeight : root.viewport.contentWidth
        readonly property real limit: Math.max(0, Math.min(contentLength, savedEnd) - root.viewportLength)
        interval: 32
        repeat: true
        running: root.targetIndex > 0 && (direction < 0 ? root.scrollOffset > 0
            : direction > 0 && root.scrollOffset < limit)
        onTriggered: root.scrollTo(direction < 0 ? Math.max(0, root.scrollOffset - 10)
            : Math.min(limit, root.scrollOffset + 10))
    }
}
