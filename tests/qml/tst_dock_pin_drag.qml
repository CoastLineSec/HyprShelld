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
    height: 420

    DockGeometry { id: geometry; iconSize: 42 }

    Flickable {
        id: strip
        property bool vertical: false
        property real span: 257
        x: 10
        y: 48
        width: vertical ? geometry.bodySize : span
        height: vertical ? span : geometry.bodySize
        contentWidth: vertical ? width : geometry.contentLength(area.itemCount)
        contentHeight: vertical ? geometry.contentLength(area.itemCount) : height
        boundsBehavior: Flickable.StopAtBounds

        Dock.DockPinDragArea {
            id: area
            viewport: strip
            vertical: strip.vertical
            dockGeometry: geometry
            pins: ["editor.desktop", "meter.desktop", "clock.desktop"]
            cornerRadius: 16
            joinedEdge: ""
            itemCount: pins.length + 2   // fixed Settings and one running-only app
            ready: true
        }
    }

    SignalSpy { id: clicks; target: area; signalName: "pinClicked" }
    SignalSpy { id: drops; target: area; signalName: "dropRequested" }

    function init() {
        geometry.iconSize = 42;
        geometry.itemSpacing = 8;
        area.joinedEdge = "";
        area.ready = true;
        area.pins = ["editor.desktop", "meter.desktop", "clock.desktop"];
        strip.vertical = false;
        strip.span = 257;  // One pixel short of showing all five icons.
        strip.contentX = 0;
        strip.contentY = 0;
        clicks.clear();
        drops.clear();
    }

    function test_framedCorner_data() {
        return ["left", "right", "top", "bottom"].map(edge => ({tag: edge, edge: edge}));
    }

    function test_framedCorner(data) {
        area.joinedEdge = data.edge;
        for (const x of [1, area.width - 1]) {
            for (const y of [1, area.height - 1]) {
                const touchesRail = (data.edge === "left" && x === 1) || (data.edge === "right" && x !== 1)
                    || (data.edge === "top" && y === 1) || (data.edge === "bottom" && y !== 1);
                compare(area.slotAt(x, y) >= 0, touchesRail);
            }
        }
    }

    function beginDrag() {
        const start = localPoint(79, 29);
        mousePress(area, start.x, start.y, Qt.LeftButton);
        tryCompare(area, "armed", true, 1000);
        const next = localPoint(91, 29);
        mouseMove(area, next.x, next.y);
        tryCompare(area, "dragging", true);
    }

    function localPoint(along, across) {
        return strip.vertical ? Qt.point(across, along) : Qt.point(along, across);
    }

    function slotAt(along, across) {
        const point = localPoint(along, across);
        return area.slotAt(point.x, point.y);
    }

    function test_fittedDock_data() {
        return ["bottom", "left", "right", "top"].map(edge => ({tag: edge, edge: edge}));
    }

    function test_fittedDock(data) {
        strip.vertical = data.edge === "left" || data.edge === "right";
        area.joinedEdge = data.edge;
        const model = ["settings", ...area.pins, "running"];
        compare(area.displayOrder(model), model);
        compare(slotAt(29, 29), 0);
        strip.span = geometry.contentLength(area.itemCount);
        compare(area.displayOrder(model), [...area.pins, "running", "settings"]);
        for (let i = 0; i < area.itemCount; i++)
            compare(model[slotAt(29 + 50 * i, 29)], area.displayOrder(model)[i]);
        for (const x of [179, 229]) {
            const point = localPoint(x, 29);
            compare(area.pinAt(point.x, point.y), -1);
        }
        const first = localPoint(29, 29);
        const last = localPoint(129, 29);
        mouseClick(area, first.x, first.y);
        compare(clicks.signalArguments[0][0], "editor.desktop");
        mousePress(area, last.x, last.y);
        tryCompare(area, "armed", true, 1000);
        mouseMove(area, first.x, first.y);
        tryCompare(area, "targetIndex", 1);
        compare(area.shiftFor(2), 50);
        compare(area.shiftFor(0), 0);
        compare(area.shiftFor(4), 0);
        mouseRelease(area, first.x, first.y);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][0], "clock.desktop");
        compare(drops.signalArguments[0][1], "editor.desktop");
        compare(drops.signalArguments[0][2], area.pins);
        compare(model[0], "settings");
    }

    function test_fittingDuringDragCancels() {
        beginDrag();
        strip.span = geometry.contentLength(area.itemCount);
        mouseRelease(area, 129, 29);
        compare(area.dragging, false);
        compare(drops.count, 0);
        compare(clicks.count, 0);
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
        strip.span = 158;
        strip.contentX = 30;
        compare(area.pinAt(157, 1), -1);
        compare(area.pinAt(157, 57), -1);
        area.joinedEdge = "bottom";
        compare(area.pinAt(157, 1), -1);
        compare(area.pinAt(157, 57), 3);
        area.joinedEdge = "";
    }

    function test_configuredSlotHitsAndDrag_data() {
        const cases = [];
        for (const icon of [24, 96]) {
            for (const gap of [0, 5, 8, 32]) {
                for (const layout of ["bottom", "left", "frame"]) {
                    cases.push({tag: layout + "-" + icon + "-" + gap, icon, gap, layout});
                }
            }
        }
        return cases;
    }

    function test_configuredSlotHitsAndDrag(data) {
        geometry.iconSize = data.icon;
        geometry.itemSpacing = data.gap;
        strip.vertical = data.layout === "left";
        area.joinedEdge = data.layout === "frame" ? "bottom" : "";
        const step = data.icon + data.gap;
        const y = (data.icon + 16) / 2;
        strip.span = 16 + 3 * data.icon + 2 * data.gap;
        compare(strip.vertical ? strip.width : strip.height, data.icon + 16);
        const split = 8 + data.icon + data.gap / 2;
        compare(slotAt(split - 0.01, y), 0);
        compare(slotAt(split, y), 1);
        // Reach the third pin by scrolling Settings out of the narrow viewport.
        area.scrollTo(step);
        compare(slotAt(split - 0.01, y), 1);
        compare(slotAt(split, y), 2);
        const first = localPoint(8 + data.icon / 2, y);
        const third = localPoint(8 + data.icon / 2 + 2 * step, y);
        mouseClick(area, third.x, third.y);
        compare(clicks.signalArguments[0][0], "clock.desktop");
        mousePress(area, first.x, first.y);
        tryCompare(area, "armed", true, 1000);
        mouseMove(area, third.x, third.y);
        tryCompare(area, "targetIndex", 3);
        compare(area.shiftFor(2), -step);
        mouseRelease(area, third.x, third.y);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][1], "clock.desktop");
        compare(clicks.count, 1);
    }

    function test_shrinkingScrolledDockKeepsButtonsInView_data() {
        return [{tag: "bottom", vertical: false}, {tag: "left", vertical: true}];
    }
    function test_shrinkingScrolledDockKeepsButtonsInView(data) {
        strip.vertical = data.vertical;
        geometry.iconSize = 96;
        strip.span = Qt.binding(() => Math.min(258, geometry.contentLength(area.itemCount)));
        area.scrollTo(geometry.contentLength(area.itemCount) - strip.span);
        verify(area.scrollOffset > 0);
        geometry.iconSize = 24;
        tryCompare(strip, "span", 168);
        tryCompare(area, "scrollOffset", 0, 1000);
        compare(slotAt(20, 20), 1);
        compare(slotAt(148, 20), 0);
    }

    function test_changingEdgeCancelsHeldDrag() {
        strip.vertical = true;
        beginDrag();
        strip.vertical = false;
        mouseRelease(area, 179, 29);
        verify(!area.dragging);
        compare(drops.count, 0);
        compare(clicks.count, 0);
    }

    function test_resizeCancelsHeldDrag_data() {
        return [{tag: "icon size", property: "iconSize", value: 96},
                {tag: "spacing", property: "itemSpacing", value: 0}];
    }

    function test_resizeCancelsHeldDrag(data) {
        beginDrag();
        mouseMove(area, 179, 29);
        geometry[data.property] = data.value;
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

    function test_edgeScrollReachesAnOffscreenPin_data() {
        const cases = [0, 5, 8, 32].map(gap => ({tag: "standalone-" + gap, gap, connected: false}));
        for (const gap of [0, 5, 8, 32])
            cases.push({tag: "left-" + gap, gap, vertical: true});
        for (const gap of [0, 32])
            cases.push({tag: "frame-" + gap, gap, connected: true});
        return cases;
    }

    function test_edgeScrollReachesAnOffscreenPin(data) {
        geometry.itemSpacing = data.gap;
        strip.vertical = !!data.vertical;
        area.joinedEdge = data.connected ? "bottom" : "";
        area.pins = Array.from({length: 10}, (_, i) => "app" + i + ".desktop");
        strip.span = 158;
        beginDrag();
        const end = localPoint(151, 29);
        mouseMove(area, end.x, end.y);
        // Stop at the midpoint between the last pin and the running app.
        tryCompare(area, "scrollOffset", 8 + 11 * 42 + 10.5 * data.gap - 158, 3500);
        wait(100);
        compare(area.targetIndex, 10);
        mouseRelease(area, end.x, end.y);
        compare(drops.count, 1);
        compare(drops.signalArguments[0][1], "app9.desktop");
        compare(clicks.count, 0);
    }
}
