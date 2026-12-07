import QtQuick
import QtTest
import HyprShelld.UI
import "../../src/dockd" as Dock

TestCase {
    id: testCase
    name: "DockPinDrag"
    when: windowShown
    visible: true
    width: 420
    height: 160

    DockGeometry { id: geometry; iconSize: 42 }

    Flickable {
        id: strip
        x: 10
        y: 48
        width: 258
        height: geometry.bodySize
        contentWidth: geometry.contentWidth(area.itemCount)
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds

        Dock.DockPinDragArea {
            id: area
            viewport: strip
            dockGeometry: geometry
            pins: ["editor.desktop", "meter.desktop", "clock.desktop"]
            cornerRadius: 16
            roundBottom: true
            itemCount: pins.length + 2   // fixed Settings and one running-only app
            ready: true
        }
    }

    SignalSpy { id: clicks; target: area; signalName: "pinClicked" }
    SignalSpy { id: drops; target: area; signalName: "dropRequested" }

    function init() {
        geometry.iconSize = 42;
        area.roundBottom = true;
        area.ready = true;
        area.pins = ["editor.desktop", "meter.desktop", "clock.desktop"];
        strip.width = 258;
        strip.contentX = 0;
        clicks.clear();
        drops.clear();
    }

    function beginDrag() {
        mousePress(area, 79, 29, Qt.LeftButton);
        tryCompare(area, "armed", true, 1000);
        mouseMove(area, 91, 29);
        tryCompare(area, "dragging", true);
    }

    function test_oneReleaseMovesAcrossSeveralPins() {
        beginDrag();
        mouseMove(area, 179, 29);
        compare(area.targetIndex, 3);
        compare(area.shiftFor(2), -50);
        compare(area.shiftFor(0), 0);
        compare(area.shiftFor(4), 0);
        compare(drops.count, 0);
        mouseRelease(area, 179, 29);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][0], "editor.desktop");
        compare(drops.signalArguments[0][1], "clock.desktop");
        compare(drops.signalArguments[0][2], area.pins);
        compare(area.pins[0], "editor.desktop");
        compare(clicks.count, 0);
        compare(area.dragging, false);
    }

    function test_invalidDrop_data() {
        return [{tag: "escape", x: 179, y: 29}, {tag: "outside", x: 179, y: -12},
                {tag: "fixed", x: 29, y: 29}, {tag: "running", x: 229, y: 29},
                {tag: "external-order", x: 179, y: 29}, {tag: "authority-loss", x: 179, y: 29}];
    }
    function test_invalidDrop(data) {
        beginDrag();
        mouseMove(area, data.x, data.y);
        if (data.tag === "escape")
            keyClick(Qt.Key_Escape);
        else if (data.tag === "external-order")
            area.pins = [...area.pins].reverse();
        else if (data.tag === "authority-loss")
            area.ready = false;
        mouseRelease(area, data.x, data.y);
        compare(drops.count, 0);
        compare(clicks.count, 0);
        compare(area.dragging, false);
    }

    function test_escapeAfterHoldCancelsPendingClick() {
        mousePress(area, 79, 29);
        tryCompare(area, "armed", true, 1000);
        keyClick(Qt.Key_Escape);
        mouseRelease(area, 79, 29);
        compare(clicks.count, 0);
        compare(drops.count, 0);
    }

    function test_hoverAfterEscapeTracksOriginalSlots() {
        beginDrag();
        mouseMove(area, 179, 29);
        compare(area.shiftFor(3), -50);
        keyClick(Qt.Key_Escape);
        mouseRelease(area, 179, 29);
        compare(area.shiftFor(3), 0);
        compare(area.hoveredIndex, 3);
        mouseMove(area, 29, 29);
        compare(area.hoveredIndex, 0);
        mouseMove(area, 229, 29);
        compare(area.hoveredIndex, 4);
        mouseMove(testCase, 20, 20);
        compare(area.hoveredIndex, -1);
    }

    function test_transparentCornerIsNotADropTarget() {
        // With more pins than visible slots, both outer edges can cover a saved app.
        strip.width = 158;
        strip.contentX = 30;
        compare(area.pinAt(157, 1), -1);
        compare(area.pinAt(157, 57), -1);
        area.roundBottom = false;
        compare(area.pinAt(157, 1), -1);
        compare(area.pinAt(157, 57), 3);
        area.roundBottom = true;
    }

    function test_configuredSlotHitsAndDrag_data() {
        return [{tag: "small standalone", icon: 24, connected: false},
                {tag: "small frame", icon: 24, connected: true},
                {tag: "large standalone", icon: 96, connected: false},
                {tag: "large frame", icon: 96, connected: true}];
    }

    function test_configuredSlotHitsAndDrag(data) {
        geometry.iconSize = data.icon;
        area.roundBottom = !data.connected;
        const step = data.icon + 8;
        const y = (data.icon + 16) / 2;
        // Reach the third pin by scrolling Settings out of the narrow viewport.
        strip.width = 3 * step + 8;
        strip.contentX = step;
        compare(strip.height, data.icon + 16);
        compare(area.slotAt(3, y), 0);
        compare(area.slotAt(4, y), 1);
        compare(area.slotAt(4 + step, y), 2);
        const first = 4 + step / 2;
        const third = first + 2 * step;
        mouseClick(area, third, y);
        compare(clicks.signalArguments[0][0], "clock.desktop");
        mousePress(area, first, y);
        tryCompare(area, "armed", true, 1000);
        mouseMove(area, third, y);
        tryCompare(area, "targetIndex", 3);
        compare(area.shiftFor(2), -step);
        mouseRelease(area, third, y);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][1], "clock.desktop");
        compare(clicks.count, 1);
    }

    function test_shrinkingScrolledDockKeepsButtonsInView() {
        geometry.iconSize = 96;
        strip.width = Qt.binding(() => Math.min(258, strip.contentWidth));
        strip.contentX = strip.contentWidth - strip.width;
        verify(strip.contentX > 0);
        geometry.iconSize = 24;
        tryCompare(strip, "width", 168);
        tryCompare(strip, "contentX", 0, 1000);
        compare(area.slotAt(20, 20), 0);
        compare(area.slotAt(148, 20), 4);
    }

    function test_resizeCancelsHeldDrag() {
        beginDrag();
        mouseMove(area, 179, 29);
        geometry.iconSize = 96;
        mouseRelease(area, 179, 29);
        compare(drops.count, 0);
        compare(clicks.count, 0);
        compare(area.dragging, false);
    }

    function test_clickAndFastMovement() {
        mouseClick(area, 79, 29);
        compare(clicks.count, 1);
        compare(clicks.signalArguments[0][0], "editor.desktop");
        mousePress(area, 79, 29);
        mouseMove(area, 179, 29);
        mouseRelease(area, 179, 29);
        compare(clicks.count, 1);
        compare(drops.count, 0);
    }

    function test_edgeScrollReachesAnOffscreenPin() {
        area.pins = Array.from({length: 10}, (_, i) => "app" + i + ".desktop");
        strip.width = 158;
        beginDrag();
        mouseMove(area, 151, 29);
        tryCompare(strip, "contentX", 396, 2500);
        wait(100);
        compare(area.targetIndex, 10);
        mouseRelease(area, 151, 29);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][1], "app9.desktop");
        compare(clicks.count, 0);
    }
}
