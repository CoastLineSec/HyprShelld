import QtQuick
import QtQuick.Shapes
import QtTest
import "../../src/bard/FrameOutline.js" as Outline
import "../../src/bard/HyprlandWorkspaceProtocol.js" as Protocol
import HyprShelld.UI

TestCase {
    id: testCase
    name: "ConnectedFrameGeometry"
    when: windowShown
    width: 300
    height: 200

    Shape {
        id: frame
        anchors.fill: parent
        property bool dockPresent: true
        containsMode: Shape.FillContains
        ShapePath {
            id: contour
            fillRule: ShapePath.OddEvenFill
            strokeWidth: -1
            PathSvg {
                path: Outline.path(frame.width, frame.height, 40, FrameGeometry.railThickness,
                    FrameGeometry.innerRadius, frame.dockPresent ? FrameGeometry.dockBodySize : 0,
                    FrameGeometry.dockCrestRadius, FrameGeometry.dockCutoutSize)
            }
        }
    }

    function test_contourJoinsAndDockRemoval() {
        frame.dockPresent = true;
        tryVerify(() => frame.contains(Qt.point(150, 128)));
        verify(!frame.contains(Qt.point(150, 20)));  // visible bar controls
        verify(!frame.contains(Qt.point(150, 80)));  // app opening
        verify(!frame.contains(Qt.point(150, 155))); // visible dock controls
        verify(frame.contains(Qt.point(5, 100)));
        verify(frame.contains(Qt.point(16, 41)));    // curved inside corner
        verify(frame.contains(Qt.point(182, 180)));  // curved dock shoulder
        verify(frame.contains(Qt.point(150, 195)));

        frame.dockPresent = false;
        tryVerify(() => !frame.contains(Qt.point(150, 128)));
        verify(!frame.contains(Qt.point(182, 180)));
        verify(frame.contains(Qt.point(150, 195)));  // bottom rail survives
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
