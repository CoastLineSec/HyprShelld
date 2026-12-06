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
