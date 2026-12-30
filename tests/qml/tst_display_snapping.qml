import QtTest
import "../../src/settings/DisplaySnapping.js" as Snap

TestCase {
    name: "DisplaySnapping"

    function rect(x, y, width, height, id = "moving") {
        return {x, y, width, height, id};
    }

    function test_mixedScale_data() {
        const rows = [];
        for (const zoom of [0.1, 0.23]) {
            for (const [alignment, y, guide] of [["top", 0, 0], ["center", -36, 540],
                    ["bottom", -72, 1080], ["portrait", -484, 540]]) {
                rows.push({tag: alignment + "-" + zoom, zoom, alignment, y, guide});
            }
        }
        return rows;
    }

    function test_mixedScale(data) {
        const primary = rect(0, 0, 3840 / 2, 2160 / 2, "A");
        const portrait = data.alignment === "portrait";
        const width = (portrait ? 1440 : 2560) / 1.25;
        const height = (portrait ? 2560 : 1440) / 1.25;
        const raw = rect(1920 - 4 / data.zoom, data.y + 1 / data.zoom, width, height);
        const p = Snap.solve(raw, [primary], data.zoom, null, false);
        verify(p.valid);
        compare([p.x, p.y, p.xGuide, p.yGuide], [1920, data.y, 1920, data.guide]);
    }

    function test_verticalAndNegative() {
        const a = rect(-600, -360, 600, 360, "A");
        for (const [x, guide] of [[-600, -600], [-400, -300], [-200, 0]]) {
            const above = Snap.solve(rect(x + 3, -666, 200, 300), [a], 1);
            compare([above.x, above.y, above.xGuide, above.yGuide], [x, -660, guide, -360]);
            const below = Snap.solve(rect(x - 3, 7, 200, 300), [a], 1);
            compare([below.x, below.y, below.xGuide, below.yGuide], [x, 0, guide, 0]);
        }
        const left = Snap.solve(rect(-800, -330, 200, 300), [a], 1);
        compare([left.xGuide, left.yGuide], [-600, -180]);
    }

    function test_captureAndRelease() {
        const a = rect(0, 0, 400, 200, "A");
        function move(distance, previous, bypass) {
            return Snap.solve(rect(400 + distance / 0.25, 50, 160, 100), [a], 0.25, previous, bypass);
        }
        compare(move(8.01).xGuide, null);
        const captured = move(8);
        compare(captured.x, 400);
        compare(move(12, captured).x, 400);
        const released = move(12.01, captured);
        compare(released.xGuide, null);
        compare(move(10, released).x, 440);
        const manual = move(1, captured, true);
        compare([manual.x, manual.xGuide, manual.yGuide], [404, null, null]);
        verify(manual.valid);
        verify(!move(-1, captured, true).valid);
    }

    function test_competingTargets() {
        const a = rect(0, 0, 400, 200, "A");
        const b = rect(412 - 200, 200, 200, 200, "B");
        function move(x, y, previous, others = [a, b]) {
            return Snap.solve(rect(x, y, 120, 200), others, 1, previous);
        }
        // Crossing the seam rules out A even while its edge is within release range.
        const first = move(403, 0);
        compare(first.x, 400);
        const crossed = move(406, 80, first);
        compare(crossed.x, 412);
        compare(crossed.yGuide, null);
        verify(crossed.valid);
        compare(move(406, 80, null, [b, a]).x, 412);

        // A narrow channel has two equally close, valid edges.
        const c = rect(532, 0, 200, 200, "C");
        const tie = move(406, 0, null, [a, c]);
        compare(move(406, 0, null, [c, a]).x, tie.x);
        compare(move(411, 0, first, [a, c]).x, 400);
        compare(move(413, 0, first, [a, c]).x, 412);
    }

    function test_noFalseAdjacency() {
        const a = rect(0, 0, 400, 200, "A");
        const far = Snap.solve(rect(403, 500, 120, 100), [a], 1);
        compare([far.x, far.y, far.xGuide, far.yGuide], [403, 500, null, null]);
        verify(far.valid);
        const corner = Snap.solve(rect(400, 200, 120, 100), [a], 1);
        verify(corner.cornerOnly && !corner.valid && !corner.overlaps);
        compare([corner.xGuide, corner.yGuide], [null, null]);
        const b = rect(0, 200, 400, 200, "B");
        const connected = Snap.solve(rect(400, 200, 120, 100), [a, b], 1);
        verify(connected.valid && !connected.cornerOnly);
        const overlap = Snap.solve(rect(100, 90, 120, 100), [a, b], 1);
        verify(!overlap.valid && overlap.overlaps);
        compare([overlap.xGuide, overlap.yGuide], [null, null]);
    }

    function test_crossingAndSecondContact() {
        const a = rect(0, 0, 400, 200, "A");
        const b = rect(450, 165, 180, 300, "B");
        const seated = Snap.solve(rect(405, 60, 120, 100), [a, b], 1);
        compare([seated.x, seated.y, seated.xGuide, seated.yGuide], [400, 65, 400, 165]);
        const crossing = Snap.solve(rect(235, 20, 120, 100), [a, b], 1, seated);
        verify(crossing.overlaps);
        const left = Snap.solve(rect(-116, 3, 120, 100), [a, b], 1, crossing);
        compare([left.x, left.y, left.xGuide, left.yGuide], [-120, 0, 0, 0]);
    }
}
