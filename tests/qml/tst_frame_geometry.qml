import QtQuick
import QtQuick.Shapes
import QtTest
import "../../src/bard/HyprlandWorkspaceProtocol.js" as Protocol
import HyprShelld.UI

TestCase {
    id: testCase
    name: "ConnectedFrameGeometry"
    when: windowShown
    visible: true
    // QtTest crops grabs in logical units but samples in device pixels.
    // Keep both orientations inside the grab at the current scale.
    width: Math.max(300, Math.ceil(280 * Screen.devicePixelRatio))
    height: width

    function pixel(coordinate: real): int {
        return Math.floor((coordinate + 0.5) * Screen.devicePixelRatio);
    }

    FrameOutline {
        id: frame
        width: 300
        height: 200
        hasDock: true
        barHeight: 40
        containsMode: Shape.FillContains
    }

    function test_displayAssignment() {
        const outputs = ["DP-1", "HDMI-A-1"];
        function framed(names, enabled, selected) {
            return names.filter(name => FrameGeometry.appliesToOutput(enabled, selected, name));
        }
        compare(framed(outputs, true, ""), outputs);
        compare(framed(outputs, true, "HDMI-A-1"), ["HDMI-A-1"]);
        compare(framed(["DP-1"], true, "HDMI-A-1"), []);
        compare(framed(outputs, false, "HDMI-A-1"), []);
    }

    function test_frameEdgePairs_data() {
        const rows = [];
        for (const bar of ["top", "bottom", "left", "right"])
            for (const dock of ["top", "bottom", "left", "right"])
                if (dock !== bar)
                    rows.push({tag: bar + "-bar-" + dock + "-dock", bar, dock});
        return rows;
    }

    function test_frameEdgePairs(data) {
        const width = 480, height = 360;
        const shape = createTemporaryObject(sizedOutline, testCase, {
            width, height, barEdge: data.bar, dockEdge: data.dock
        });
        function midway(edge, depth) {
            switch (edge) {
            case "top": return Qt.point(width/2, depth);
            case "bottom": return Qt.point(width/2, height-depth);
            case "left": return Qt.point(depth, height/2);
            default: return Qt.point(width-depth, height/2);
            }
        }
        // The frame surrounds each mapped dock, with its central controls open.
        const dockDepth = shape.railThickness + shape.dockGeometry.bodySize;
        const controls = shape.railThickness + shape.dockGeometry.bodySize / 2;
        tryVerify(() => shape.contains(midway(data.dock, dockDepth - 2)));
        verify(!shape.contains(midway(data.dock, dockDepth + 2)), "desktop side of the dock");
        verify(!shape.contains(midway(data.dock, controls)), "dock control aperture");
        verify(!shape.contains(midway(data.bar, 16)), "bar control aperture");
        verify(shape.contains(midway(data.dock, 6)), "dock attaches to rail");
        verify(!shape.contains(Qt.point(width/2, height/2)), "desktop opening");
        shape.hasDock = false;
        tryVerify(() => !shape.contains(midway(data.dock, dockDepth - 2)));
        verify(shape.contains(midway(data.dock, 6)), "hiding leaves the original rail");
        compare(FrameGeometry.dockLengthInset(16, 40, data.bar, data.dock),
            FrameGeometry.vertical(data.bar) === FrameGeometry.vertical(data.dock) ? 16 : 40);
    }

    function test_frameBarReservations() {
        for (const inner of [0, 8, 17]) {
            for (const edge of ["top", "bottom", "left", "right"]) {
                const clearance = edge === "top" ? inner : 0;
                compare(FrameGeometry.frameBarReservation(16, 42, edge, false, inner), 42 + clearance);
                compare(FrameGeometry.frameBarReservation(56, 42, edge, false, inner), 56 + clearance);
                compare(FrameGeometry.frameBarReservation(16, 42, edge, true, inner), 42);
            }
        }
    }

    function test_attachedDockReservations() {
        for (const mode of ["always", "auto-hide", "dodge"]) {
            compare(FrameGeometry.frameDockReservation(28, 58, true, true, mode), 58);
            compare(FrameGeometry.frameDockReservation(64, 40, true, true, mode), 64);
            compare(FrameGeometry.frameDockReservation(28, 58, false, true, mode), 28);
            compare(FrameGeometry.frameDockReservation(28, 58, true, false, mode), mode === "always" ? 86 : 28);
        }
    }

    function test_attachedDockFollowsEveryEdge_data() {
        return test_frameEdgePairs_data();
    }

    function test_attachedDockFollowsEveryEdge(data) {
        const shape = createTemporaryObject(sizedOutline, testCase, {width: 480, height: 360,
            barEdge: data.bar, dockEdge: data.dock, dockAttached: true, railThickness: 28});
        const relative = FrameGeometry.relativeEdge(data.bar, data.dock);
        const depth = shape.dockGeometry.bodySize;
        const span = shape.along, inward = shape.inward;
        function pointOnDock(offset) {
            let x = span / 2, y = inward / 2;
            if (relative === "left") x = offset;
            else if (relative === "right") x = span - offset;
            else y = inward - offset;
            const bounds = FrameGeometry.screenRect(data.bar, Qt.rect(x, y, 0, 0), shape.width, shape.height);
            return Qt.point(bounds.x, bounds.y);
        }
        tryVerify(() => shape.contains(pointOnDock(depth - 0.5)), 1000, "one-pixel seam at the inner edge");
        verify(!shape.contains(pointOnDock(depth / 2)), "dock controls remain uncovered");
        verify(!shape.contains(pointOnDock(depth + 2)), "workspace begins behind the band");
        shape.hasDock = false;
        tryVerify(() => shape.contains(pointOnDock(4)), 1000, "bare frame rail returns");
        verify(!shape.contains(pointOnDock(depth - 0.5)));
    }

    Component {
        id: orientedContent
        EdgePlane {
            id: surface
            width: 480
            height: 360
            property alias control: control
            property alias popout: popout
            BarWidgetPopout {
                id: popout
                anchors.fill: parent
                requestedOpen: true
                reducedMotion: true
                anchorX: 180
                barEdgeY: 40
                barEdge: surface.edge
                contentComponent: Component {
                    Rectangle { objectName: "uprightExample"; color: "red" }
                }
            }
            Item { id: control; x: 25; y: 30; width: 45; height: 18 }
        }
    }

    function test_edgeTransforms_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge, edge}));
    }

    function test_edgeTransforms(data) {
        const surface = createTemporaryObject(orientedContent, testCase, {edge: data.edge});
        const control = surface.control;
        const visual = control.mapToItem(surface, Qt.rect(0, 0, control.width, control.height));
        compare(visual, FrameGeometry.screenRect(data.edge, Qt.rect(25, 30, 45, 18), 480, 360));
        const body = findChild(surface, "uprightExample");
        verify(!!body);
        const origin = body.mapToItem(surface, 0, 0);
        const opposite = body.mapToItem(surface, body.width, body.height);
        compare(opposite.x - origin.x, FrameGeometry.widgetPanelWidth);
        compare(opposite.y - origin.y, FrameGeometry.widgetPanelHeight);
    }

    Component {
        id: barFixture
        Bar {
            barHeight: 40
            shellBorderWidth: 2
            shellBorderRadius: 8
            shellBorderEnabled: true
            screenName: ""
            configurationAvailable: true
            centerComponent: Component { Rectangle { implicitWidth: 24; color: "lime" } }
        }
    }

    function test_barContentOnEveryEdge_data() {
        return test_edgeTransforms_data();
    }

    function test_barContentOnEveryEdge(data) {
        const vertical = FrameGeometry.vertical(data.edge);
        const bar = createTemporaryObject(barFixture, testCase, {
            edge: data.edge, width: vertical ? 44 : 280, height: vertical ? 280 : 44
        });
        tryVerify(() => {
            const image = grabImage(testCase);
            const x = pixel(bar.width / 2), y = pixel(bar.height / 2);
            return image.green(x, y) === 255 && image.red(x, y) === 0;
        });
    }

    function test_maximizedBarPaintsSquareCorners_data() {
        const rows = [];
        for (const edge of ["top", "bottom", "left", "right"]) {
            for (const border of [false, true])
                rows.push({tag: edge + (border ? "-border" : "-borderless"), edge, border});
        }
        return rows;
    }

    function test_maximizedBarPaintsSquareCorners(data) {
        const vertical = FrameGeometry.vertical(data.edge);
        const thickness = data.border ? 48 : 40;
        const bar = createTemporaryObject(barFixture, testCase, {
            edge: data.edge, width: vertical ? thickness : 180, height: vertical ? 180 : thickness,
            shellBorderRadius: 18, shellBorderEnabled: data.border, shellBorderWidth: 4,
            attachedToTopEdge: true, animationsEnabled: false
        });
        findChild(bar, "barBorderFrame").color = "red";
        findChild(bar, "barBackground").color = "lime";

        function checkPaint() {
            tryVerify(() => {
                const image = grabImage(testCase);
                for (const left of [true, false]) {
                    for (const top of [true, false]) {
                        const onEdge = data.edge === "top" && top || data.edge === "bottom" && !top
                            || data.edge === "left" && left || data.edge === "right" && !left;
                        const square = bar.maximized || (bar.attachedToTopEdge && onEdge);
                        const inner = bar.renderedBorderWidth + 1;
                        const x = pixel(left ? inner : bar.width - 1 - inner);
                        const y = pixel(top ? inner : bar.height - 1 - inner);
                        const bodyPainted = image.green(x, y) === 255 && image.red(x, y) === 0;
                        if (bodyPainted !== square)
                            return false;
                        if (data.border) {
                            const ox = pixel(left ? 1 : bar.width - 2);
                            const oy = pixel(top ? 1 : bar.height - 2);
                            const borderPainted = image.red(ox, oy) === 255 && image.green(ox, oy) === 0;
                            if (borderPainted !== square)
                                return false;
                        }
                    }
                }
                return true;
            });
        }

        checkPaint();  // Always attached before maximizing.
        bar.maximized = true;
        checkPaint();
        bar.maximized = false;
        checkPaint();
        bar.attachedToTopEdge = false;
        checkPaint();  // Floating after restore.
    }

    Component {
        id: bellSlotFixture
        BarWidgetSlot {
            width: implicitWidth
            height: 72
            sourceComponent: Component { NotificationButton {} }
        }
    }

    function test_bellAnchorFollowsTransformedSlot_data() {
        return test_edgeTransforms_data();
    }

    function test_bellAnchorFollowsTransformedSlot(data) {
        const side = FrameGeometry.vertical(data.edge);
        const bar = createTemporaryObject(barFixture, testCase, { edge: data.edge,
            width: side ? 76 : 560, height: side ? 560 : 76 });
        const slot = createTemporaryObject(bellSlotFixture, bar.layoutItem,
            { x: 110, y: 2, uprightOnSide: side });
        const bell = findChild(slot, "notificationButton");
        verify(bell !== null);
        const margin = Qt.point(12, 8);
        function anchor() {
            return FrameGeometry.barAnchor(bar.layoutItem, bell, margin, null);
        }
        // The tall bar makes the click target non-square on every edge.
        // On a side bar its screen-space width spans the bar's thickness.
        compare(bell.width, side ? 72 : slot.width);
        compare(anchor(), Qt.rect(122, 10, slot.width, 72));
        slot.x += 50;
        slot.height = 24;
        compare(anchor(), Qt.rect(172, 10, slot.width, 24));
        slot.visible = false;
        compare(anchor(), Qt.rect(0, 0, 0, 0));
        slot.visible = true;
        slot.parent = testCase;
        compare(anchor(), Qt.rect(0, 0, 0, 0));
    }

    function test_contourJoinsAndDockRemoval() {
        frame.hasDock = true;
        const crest = Qt.point(frame.width / 2, frame.height - frame.railThickness - frame.dockGeometry.bodySize + 2);
        tryVerify(() => frame.contains(crest));
        verify(!frame.contains(Qt.point(150, 20)));  // visible bar controls
        verify(!frame.contains(Qt.point(150, 80)));  // app opening
        verify(!frame.contains(Qt.point(150, 155))); // visible dock controls
        verify(frame.contains(Qt.point(5, 100)));
        verify(frame.contains(Qt.point(16, 41)));    // curved inside corner
        verify(frame.contains(Qt.point(182, 180)));  // curved dock shoulder
        verify(frame.contains(Qt.point(150, 195)));

        frame.hasDock = false;
        tryVerify(() => !frame.contains(crest));
        verify(!frame.contains(Qt.point(182, 180)));
        verify(frame.contains(Qt.point(150, 195)));  // bottom rail survives
    }

    Component {
        id: sizedOutline
        FrameOutline {
            barHeight: 40
            hasDock: true
            containsMode: Shape.FillContains
        }
    }

    Component {
        id: joinedFixture
        Item {
            id: scene

            width: 640
            height: 340
            property alias panel: popout
            property alias notification: banner
            property alias outline: outline
            FrameOutline {
                id: outline
                anchors.fill: parent
                hasDock: popout.hasDock
                dockEdge: popout.dockEdge
                dockAttached: popout.dockAttached
                barHeight: popout.barEdgeY
                railThickness: popout.railThickness
                innerRadius: popout.innerRadius
                popout: scene.panel
                banner: scene.notification
                containsMode: Shape.FillContains
            }
            FrameNotificationBanner {
                id: banner
                anchors.fill: parent
                barHeight: popout.barEdgeY
                railThickness: popout.railThickness
                innerRadius: popout.innerRadius
                hasDock: popout.hasDock
                dockEdge: popout.dockEdge
                dockAttached: popout.dockAttached
                reducedMotion: true
                summary: "Delivery"
                body: "First body"
                popout: scene.panel
            }
            BarWidgetPopout {
                id: popout
                anchors.fill: parent
                bannerProgress: banner.progress
                bannerSide: banner.attachment
                anchorX: 390
                anchorWidth: 70
                barEdgeY: 48
                connectedFrame: true
                reducedMotion: true
            }
        }
    }

    function test_joinedShouldersAndTipFollowOneOutline() {
        const fixture = createTemporaryObject(joinedFixture, testCase);
        const p = fixture.panel;
        const shape = fixture.outline;
        verify(!shape.contains(Qt.point(p.anchorX, 50)));
        p.requestedOpen = true;
        compare(p.progress, 1);
        compare(p.panelRect, Qt.rect(278, 48, 224, 88));
        compare(p.shoulderRadius, 16);
        compare(p.bottomRadius, 14);
        // Test both sides of each concave arc at the same height. The clear
        // point would be painted (and consume input) with a square shoulder.
        for (const dx of [-1, 1]) {
            const side = dx < 0 ? p.panelRect.left : p.panelRect.right;
            tryVerify(() => shape.contains(Qt.point(side + 2 * dx, 52)));
            verify(!shape.contains(Qt.point(side + 10 * dx, 52)));
            verify(shape.contains(Qt.point(side - 8 * dx, 133)));
            verify(!shape.contains(Qt.point(side - dx, 135)));
        }
        verify(shape.contains(Qt.point(p.anchorX, 48)));
        verify(shape.contains(Qt.point(p.anchorX, 135)));
        verify(!shape.contains(Qt.point(p.anchorX, 137)));
        p.requestedOpen = false;
        compare(p.progress, 0);
        tryVerify(() => !shape.contains(Qt.point(p.anchorX, 52)));
    }

    function test_joinedAnimationStaysAtRailDuringReversal() {
        const fixture = createTemporaryObject(joinedFixture, testCase);
        const p = fixture.panel;
        p.railThickness = 64;
        p.reducedMotion = false;
        p.requestedOpen = true;
        tryVerify(() => p.progress > 0.3 && p.progress < 0.9);
        const opening = p.progress;
        compare(p.panelRect.top, 64);
        verify(fixture.outline.contains(Qt.point(p.anchorX, 65)));
        p.requestedOpen = false;
        compare(p.progress, opening);
        tryVerify(() => p.progress > 0 && p.progress < opening);
        compare(p.panelRect.top, 64);
        verify(fixture.outline.contains(Qt.point(p.anchorX, 64)));
        p.requestedOpen = true;
        p.reducedMotion = true;
        compare(p.progress, 1);
        compare(p.panelRect.top, 64);
        p.requestedOpen = false;
        tryVerify(() => !fixture.outline.contains(Qt.point(p.anchorX, 66)));
    }

    function test_joinedPanelFitsPerimeterAndDock() {
        const fixture = createTemporaryObject(joinedFixture, testCase, {width: 360, height: 270});
        const p = fixture.panel;
        p.hasDock = true;
        p.railThickness = 68;
        p.innerRadius = 80;
        p.anchorX = 310;
        p.requestedOpen = true;
        verify(p.hasPanelSpace);
        compare(p.panelRect.top, 68);
        verify(p.panelRect.width > 0);
        verify(p.panelRect.height > 0);
        verify(p.panelRect.right + p.shoulderRadius < fixture.width - p.railThickness);
        verify(p.panelRect.bottom < fixture.height - p.railThickness - FrameGeometry.dockBodySize);
        verify(!fixture.outline.contains(Qt.point(fixture.width / 2,
            fixture.height - p.railThickness - FrameGeometry.dockBodySize / 2)));
        fixture.height = 142;
        compare(p.panelRect.height, 0);
        verify(!p.hasPanelSpace);
        verify(!p.panelItem.visible);
    }

    function test_sideStack_data() {
        return [{tag: "left", edge: "left"}, {tag: "right", edge: "right"}];
    }

    function test_stackedPanelsMeetAttachedDock_data() {
        return test_sideStack_data();
    }

    function test_stackedPanelsMeetAttachedDock(data) {
        const scene = createTemporaryObject(joinedFixture, testCase);
        const panel = scene.panel, banner = scene.notification;
        panel.dockEdge = panel.attachment = banner.attachment = data.edge;
        panel.dockAttached = true;
        panel.hasDock = true;
        panel.requestedOpen = banner.requestedOpen = true;
        const left = data.edge === "left";
        const attached = left ? panel.dockGeometry.bodySize : scene.width - panel.dockGeometry.bodySize;
        compare(left ? panel.panelRect.left : panel.panelRect.right, attached);
        compare(left ? banner.panelRect.left : banner.panelRect.right, attached);
        compare(banner.panelRect.top, panel.panelRect.bottom);
        tryVerify(() => scene.outline.contains(Qt.point(attached + (left ? 3 : -3), banner.panelRect.top + 5)));
        panel.hasDock = false;
        const bareRail = left ? panel.railThickness : scene.width - panel.railThickness;
        compare(left ? panel.panelRect.left : panel.panelRect.right, bareRail);
        compare(left ? banner.panelRect.left : banner.panelRect.right, bareRail);
        compare(banner.panelRect.top, panel.panelRect.bottom);
    }

    function test_sideStack(data) {
        const f = createTemporaryObject(joinedFixture, testCase);
        const p = f.panel, banner = f.notification, shape = f.outline;
        const left = data.edge === "left";
        p.attachment = banner.attachment = data.edge;
        p.requestedOpen = true;
        const r = Qt.rect(p.panelRect.x, p.panelRect.y, p.panelRect.width, p.panelRect.height);
        compare(left ? r.left : r.right, left ? p.railThickness : f.width - p.railThickness);
        const inside = left ? r.right : r.left;
        const rail = left ? r.left : r.right;
        const direction = left ? 1 : -1;
        // The near shoulder attaches to the top and the foot curves into the side.
        tryVerify(() => shape.contains(Qt.point(inside + 2 * direction, r.top + 4)));
        verify(!shape.contains(Qt.point(inside + 10 * direction, r.top + 4)));
        verify(shape.contains(Qt.point(rail + 2 * direction, r.bottom + 4)));
        verify(!shape.contains(Qt.point(rail + 17 * direction, r.bottom + 12)));
        verify(!shape.contains(Qt.point(inside - direction, r.bottom - 1)));
        verify(shape.widgetContour.clipHeight > r.height);

        banner.requestedOpen = true;
        compare(banner.panelRect.top, r.bottom);
        compare(banner.panelRect.width, r.width);
        compare(banner.panelRect.x, r.x);
        compare(shape.widgetContour.clipHeight, r.height);
        // The old exposed corner is filled across the common edge.
        tryVerify(() => shape.contains(Qt.point(inside - direction, r.bottom)));
        verify(shape.contains(Qt.point(rail + 2 * direction, banner.panelRect.bottom + 4)));
        banner.body = "Replacement";
        compare(banner.progress, 1);
        compare(banner.panelRect.top, r.bottom);

        p.requestedOpen = false;
        compare(banner.panelRect.top, r.top);
        compare(banner.panelRect.height, r.height);
        compare(shape.widgetContour.clipHeight, 0);
        tryVerify(() => !shape.contains(Qt.point(inside - 24 * direction, r.bottom + 8)));
        banner.requestedOpen = false;
        tryVerify(() => !shape.contains(Qt.point(inside, r.top + 8)));
    }

    function test_collapsingStackFollowsWidgetOnEveryFrame() {
        const f = createTemporaryObject(joinedFixture, testCase);
        const p = f.panel, banner = f.notification;
        p.attachment = banner.attachment = "right";
        p.requestedOpen = banner.requestedOpen = true;
        p.reducedMotion = false;
        p.requestedOpen = false;
        tryVerify(() => p.progress > 0.15 && p.progress < 0.75);
        compare(banner.panelRect.top, p.panelRect.bottom);
        verify(f.outline.contains(Qt.point(banner.panelRect.left + 3, banner.panelRect.top)));
        p.requestedOpen = true;
        tryCompare(p, "progress", 1);
        compare(banner.panelRect.top, p.panelRect.bottom);
        banner.reducedMotion = false;
        banner.requestedOpen = false;
        tryVerify(() => banner.progress > 0.15 && banner.progress < 0.75);
        compare(banner.panelRect.top, p.panelRect.bottom);
        banner.reducedMotion = true;
        compare(banner.progress, 0);
        verify(p.requestedOpen);
        verify(f.outline.contains(Qt.point(p.panelRect.left + 24, p.panelRect.bottom - 4)));
    }

    function test_separateGroups_data() {
        return [{tag: "opposite corners", edge: "left", width: 650},
                {tag: "center and corner", edge: "center", width: 1000}];
    }

    function test_separateGroups(data) {
        const f = createTemporaryObject(joinedFixture, testCase, {width: data.width});
        const p = f.panel, banner = f.notification;
        p.anchorX = f.width / 2;
        p.attachment = data.edge;
        p.requestedOpen = banner.requestedOpen = true;
        compare(banner.panelRect.top, p.panelRect.top);
        verify(banner.panelRect.width > 0);
        verify(banner.panelRect.left > p.panelRect.right);
        verify(f.outline.contains(Qt.point(banner.panelRect.right - 5, banner.panelRect.top + 20)));
        verify(!f.outline.contains(Qt.point((p.panelRect.right + banner.panelRect.left) / 2, p.panelRect.top + 40)));
    }

    function test_narrowCenterStacksReadableBanner_data() {
        return [{tag: "320 right", width: 320, side: "right"}, {tag: "360 left", width: 360, side: "left"},
                {tag: "wide threshold", width: 570, side: "right"}];
    }

    function test_narrowCenterStacksReadableBanner(data) {
        const f = createTemporaryObject(joinedFixture, testCase, {width: data.width});
        const p = f.panel, banner = f.notification;
        p.anchorX = f.width / 2;
        banner.attachment = data.side;
        p.requestedOpen = banner.requestedOpen = true;
        compare(p.panelRect.top, 48);
        compare(banner.panelRect.top, p.panelRect.bottom);
        verify(banner.panelRect.width >= 144);
        verify(banner.panelRect.height >= 45);
        const right = data.side === "right";
        const rail = right ? f.width - p.railThickness : p.railThickness;
        const edge = right ? p.panelRect.right : p.panelRect.left;
        const pocket = (rail + edge) / 2;
        const join = (Math.min(p.panelRect.right, banner.panelRect.right)
            + Math.max(p.panelRect.left, banner.panelRect.left)) / 2;
        tryVerify(() => f.outline.contains(Qt.point(join, p.panelRect.bottom)));
        verify(!f.outline.contains(Qt.point(pocket, (p.panelRect.top+p.panelRect.bottom)/2)));
        verify(f.outline.contains(Qt.point(pocket, banner.panelRect.top+30)));
        verify(f.outline.contains(Qt.point(f.width/2, p.panelRect.top+4)));
        verify(!f.outline.contains(Qt.point(pocket, banner.panelRect.bottom+24)));
        p.requestedOpen = false;
        compare(banner.panelRect.top, 48);
        tryVerify(() => f.outline.contains(Qt.point(pocket, 70)));
    }

    function test_shortCornerStackBesideDock() {
        const f = createTemporaryObject(joinedFixture, testCase, {width: 720, height: 320});
        const p = f.panel, banner = f.notification;
        p.railThickness = 100;
        p.hasDock = true;
        p.attachment = "right";
        p.requestedOpen = banner.requestedOpen = true;
        compare(p.panelRect.height, banner.panelRect.height);
        verify(banner.panelRect.height >= 46);
        compare(banner.panelRect.top, p.panelRect.bottom);
        verify(banner.panelRect.bottom > f.height - p.railThickness - FrameGeometry.dockBodySize);
        const close = findChild(p, "closeWidgetPreview");
        verify(close !== null);
        tryVerify(() => {
            const top = close.mapToItem(p.panelItem, 0, 0).y;
            return close.visible && top >= 0 && top + close.height <= p.panelRect.height;
        });
        verify(!f.outline.contains(Qt.point(f.width/2, f.height - p.railThickness - FrameGeometry.dockBodySize/2)));
    }

    function test_innerCornerRadius_data() {
        return [
            {tag: "square", radius: 0, outside: 0, inside: 1},
            {tag: "default", radius: 19, outside: 4, inside: 7},
            {tag: "maximum", radius: 100, outside: 27, inside: 32}
        ];
    }

    function test_innerCornerRadius(data) {
        const shape = createTemporaryObject(sizedOutline, testCase, {
            width: 640, height: 450, railThickness: 32, innerRadius: data.radius
        });
        verify(shape !== null);
        tryVerify(() => shape.contains(Qt.point(8, 200)));
        for (const x of [32, 608]) {
            for (const y of [40, 418]) {
                const dx = x === 32 ? 1 : -1;
                const dy = y === 40 ? 1 : -1;
                if (data.outside > 0)
                    verify(shape.contains(Qt.point(x + dx * data.outside, y + dy * data.outside)));
                verify(!shape.contains(Qt.point(x + dx * data.inside, y + dy * data.inside)));
            }
        }
        verify(shape.contains(Qt.point(351, 415)));   // dock shoulder
        verify(!shape.contains(Qt.point(320, 389))); // dock button
    }

    function test_largeRadiusFitsNarrowOpening() {
        const shape = createTemporaryObject(sizedOutline, testCase, {
            width: 235, height: 400, railThickness: 100, innerRadius: 100
        });
        verify(shape !== null);
        tryVerify(() => shape.contains(Qt.point(101, 101)));
        verify(!shape.contains(Qt.point(117, 121)));
        verify(!shape.contains(Qt.point(117, 271)));
        shape.innerRadius = 0;
        tryVerify(() => !shape.contains(Qt.point(101, 101)));
    }

    function test_pinnedDockWidensItsFrameOpeningAtTheSameHeight() {
        const shape = createTemporaryObject(sizedOutline, testCase, {width: 400, height: 300});
        const dockTop = shape.height - shape.railThickness - FrameGeometry.dockBodySize;
        const x = shape.width / 2 + 40;
        verify(!shape.contains(Qt.point(x, dockTop + 2)));
        shape.dockWidth = FrameGeometry.dockWidth(1);
        tryVerify(() => shape.contains(Qt.point(x, dockTop + 2)));
        verify(!shape.contains(Qt.point(x, dockTop - 2)));
        verify(!shape.contains(Qt.point(x, dockTop + 20)));
        verify(!shape.contains(Qt.point(shape.width / 2 - 40, dockTop + 20)));
        const secondEdge = shape.width / 2 + 65;
        verify(!shape.contains(Qt.point(secondEdge, dockTop + 2)));
        shape.dockWidth = FrameGeometry.dockWidth(2);
        compare(shape.dockWidth, 186);
        tryVerify(() => shape.contains(Qt.point(secondEdge, dockTop + 2)));
        verify(!shape.contains(Qt.point(secondEdge, dockTop - 2)));
        verify(!shape.contains(Qt.point(secondEdge, dockTop + 20)));
        verify(!shape.contains(Qt.point(shape.width / 2 - 65, dockTop + 20)));
        shape.dockWidth = FrameGeometry.dockWidth(1);
        tryVerify(() => !shape.contains(Qt.point(secondEdge, dockTop + 2)));
        verify(shape.contains(Qt.point(x, dockTop + 2)));
        shape.dockWidth = FrameGeometry.dockWidth(0);
        tryVerify(() => !shape.contains(Qt.point(x, dockTop + 2)));
    }

    Component { id: sizedDock; DockGeometry { iconSize: 24 } }

    function test_resizingDockChangesApertureAndProtectsPanelSpace() {
        const fixture = createTemporaryObject(joinedFixture, testCase, {width: 400, height: 280});
        const p = fixture.panel, outline = fixture.outline, banner = fixture.notification;
        const metrics = createTemporaryObject(sizedDock, fixture);
        p.dockGeometry = outline.dockGeometry = banner.dockGeometry = metrics;
        p.hasDock = true;
        p.preferredPanelHeight = 260;
        p.requestedOpen = true;
        for (const size of [24, 96, 42]) {
            metrics.iconSize = size;
            const top = fixture.height - p.railThickness - (size + 16);
            compare(outline.opening.dockTop, top);
            compare(metrics.cutoutSize, size + 4);
            compare(metrics.contentWidth(4), 4 * (size + 8) + 8);
            compare(metrics.visibleWidth(64, 400, 16), 368);
            compare(p.panelRect.bottom, top - 1);
            const center = fixture.width / 2;
            tryVerify(() => outline.contains(Qt.point(center, top + 2)));
            verify(!outline.contains(Qt.point(center, top + 8)));
        }
    }

    function test_spacingWidensFrameDockWithoutRaisingIt() {
        const scene = createTemporaryObject(joinedFixture, testCase, {height: 330});
        const p = scene.panel, outline = scene.outline, banner = scene.notification;
        // Leave 120 px between corner panels so only the widest gap forces the panel above the dock.
        scene.width = 2 * (p.railThickness + p.preferredPanelWidth) + 120;
        const metrics = createTemporaryObject(sizedDock, scene, {iconSize: 42});
        for (const surface of [p, outline, banner]) {
            surface.dockGeometry = metrics;
            surface.dockWidth = Qt.binding(() => metrics.contentWidth(2));
        }
        p.hasDock = true;
        p.attachment = "right";
        p.preferredPanelHeight = 300;
        p.requestedOpen = true;
        const dockTop = scene.height - p.railThickness - 58;
        for (const gap of [0, 5, 32, 8]) {
            metrics.itemSpacing = gap;
            compare(metrics.contentWidth(1), 58);
            compare(metrics.contentWidth(2), 100 + gap);
            compare(outline.opening.dockTop, dockTop);
            compare(outline.opening.dockWidth, 100 + gap);
            if (gap === 32)
                compare(p.panelRect.bottom, dockTop - 1);
            else
                verify(p.panelRect.bottom > dockTop);
        }
    }

    function test_dockWidthIncludesRunningAppsAndFitsInsideTheRails() {
        compare(FrameGeometry.visibleDockWidth(1, 800, 28), 64);
        compare(FrameGeometry.visibleDockWidth(4, 800, 28), 247);
        compare(FrameGeometry.visibleDockWidth(65, 800, 28), 744);
        compare(FrameGeometry.visibleDockWidth(65, 1280, 8), 1264);
        compare(FrameGeometry.visibleDockWidth(4, 0, 28), 0);
    }

    function test_railExtents_data() {
        return [
            {tag: "minimum", rail: 2, width: 400, height: 360},
            {tag: "above-bar-height", rail: 100, width: 400, height: 360},
            {tag: "dock-wider-than-opening", rail: 100, width: 235, height: 360},
            {tag: "rails-meet", rail: 100, width: 180, height: 360},
            {tag: "dock-taller-than-opening", rail: 100, width: 500, height: 220}
        ];
    }

    function test_railExtents(data) {
        const shape = createTemporaryObject(sizedOutline, testCase, {
            width: data.width, height: data.height, railThickness: data.rail
        });
        verify(shape !== null);
        const center = data.width / 2;
        const bottom = data.height - data.rail;
        tryVerify(() => shape.contains(Qt.point(1, bottom + 1)));
        verify(!shape.contains(Qt.point(center, 20))); // bar controls
        verify(!shape.contains(Qt.point(center, bottom - FrameGeometry.dockBodySize / 2)));
        verify(shape.contains(Qt.point(data.rail - 1, (Math.max(40, data.rail) + bottom) / 2)));
        if (data.rail > 40)
            verify(shape.contains(Qt.point(10, 65)));  // band below the bar
        if (data.width === 500)
            verify(!shape.contains(Qt.point(130, 110))); // beside the dock
        shape.hasDock = false;
        if (data.width > 2 * data.rail)
            tryVerify(() => !shape.contains(Qt.point(center, (Math.max(40, data.rail) + bottom) / 2)));
    }

    function test_dockLayersArePerOutput() {
        const dock = {namespace: "hyprshelld:dock", x: 1580, y: -512, w: 42, h: 890};
        const bar = {namespace: "hyprshelld:bar", x: 0, y: 0, w: 1500, h: 42};
        const reveal = {namespace: "hyprshelld:dock-reveal", x: 0, y: 0, w: 3, h: 880};
        const reserve = {namespace: "hyprshelld:frame-reserve-bottom"};
        for (const wrapped of [false, true]) {
            let levels = rows => wrapped ? { levels: { "2": rows } } : { "2": rows };
            const snapshot = JSON.stringify({
                "DP-1": levels([reserve, dock, bar]),
                "HDMI-A-1": levels([reserve, Object.assign({}, dock, {pid: -1}),
                    Object.assign({}, dock, {mapped: false}), reveal]),
                "DP-2": levels([Object.assign({}, dock, {pid: 123, alpha: 0})])
            });
            verify(Protocol.completeResponse("j/layers", snapshot));
            const layers = Protocol.panelLayers(snapshot);
            compare(Protocol.dockOutputs(layers), ["DP-1", "DP-2"]);
            compare(layers["DP-1"][dock.namespace], dock);
            compare(layers["DP-1"][bar.namespace], bar);
            compare(Object.keys(layers["HDMI-A-1"]), [reveal.namespace]);
            compare(layers["HDMI-A-1"][reveal.namespace], reveal);
        }
        compare(Protocol.dockOutputs("{}"), []);
        compare(Protocol.dockOutputs("{"), null);
        compare(Protocol.dockOutputs(undefined), null);
        compare(Protocol.dockOutputs([]), null);
        compare(Protocol.panelLayers("{"), null);
        compare(Protocol.panelLayers("[]"), null);
    }
}
