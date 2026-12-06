import QtQuick
import QtQuick.Shapes
import QtTest
import "../../src/bard/HyprlandWorkspaceProtocol.js" as Protocol
import HyprShelld.UI

TestCase {
    id: testCase
    name: "ConnectedFrameGeometry"
    when: windowShown
    width: 300
    height: 200

    FrameOutline {
        id: frame
        anchors.fill: parent
        hasDock: true
        barHeight: 40
        containsMode: Shape.FillContains
    }

    function test_contourJoinsAndDockRemoval() {
        frame.hasDock = true;
        tryVerify(() => frame.contains(Qt.point(150, 128)));
        verify(!frame.contains(Qt.point(150, 20)));  // visible bar controls
        verify(!frame.contains(Qt.point(150, 80)));  // app opening
        verify(!frame.contains(Qt.point(150, 155))); // visible dock controls
        verify(frame.contains(Qt.point(5, 100)));
        verify(frame.contains(Qt.point(16, 41)));    // curved inside corner
        verify(frame.contains(Qt.point(182, 180)));  // curved dock shoulder
        verify(frame.contains(Qt.point(150, 195)));

        frame.hasDock = false;
        tryVerify(() => !frame.contains(Qt.point(150, 128)));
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
            property alias outline: outline
            FrameOutline {
                id: outline
                anchors.fill: parent
                hasDock: popout.hasDock
                barHeight: popout.barEdgeY
                railThickness: popout.railThickness
                innerRadius: popout.innerRadius
                popout: scene.panel
                containsMode: Shape.FillContains
            }
            BarWidgetPopout {
                id: popout
                anchors.fill: parent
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

    function test_innerCornerRadius_data() {
        return [
            {tag: "square", radius: 0, outside: 0, inside: 1},
            {tag: "default", radius: 23, outside: 5, inside: 9},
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
        const dock = { namespace: "hyprshelld:dock" };
        const reserve = { namespace: "hyprshelld:frame-reserve-bottom" };
        for (const wrapped of [false, true]) {
            let levels = rows => wrapped ? { levels: { "2": rows } } : { "2": rows };
            const snapshot = JSON.stringify({
                "DP-1": levels([reserve, dock]),
                "HDMI-A-1": levels([reserve])
            });
            verify(Protocol.completeResponse("j/layers", snapshot));
            compare(Protocol.dockOutputs(snapshot), ["DP-1"]);
        }
        compare(Protocol.dockOutputs("{}"), []);
        compare(Protocol.dockOutputs("{"), null);
        compare(Protocol.dockOutputs("[]"), null);
    }
}
