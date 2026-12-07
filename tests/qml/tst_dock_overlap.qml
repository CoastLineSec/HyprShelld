import QtQuick
import QtTest
import "../../src/dockd/DockOverlap.js" as Overlap

TestCase {
    name: "DockOverlap"

    function ref(name, modern) {
        return modern ? {address: name, name: name} : {id: Number(name), name: name};
    }

    function test_visibleWindows_data() {
        return [{tag: "numbered workspaces", modern: false}, {tag: "workspace addresses", modern: true}];
    }

    function test_visibleWindows(data) {
        const refFor = name => ref(name, data.modern);
        const special = data.modern ? "special:music" : "-99";
        const screens = [{id: 3, name: "west", x: -100, y: -70, activeWorkspace: refFor("1"), specialWorkspace: refFor(special)},
                         {id: 4, name: "east", x: 0, y: 0, activeWorkspace: refFor("2"), specialWorkspace: refFor("0")}];
        const window = (ws, x, y, extra) => Object.assign({monitor: 3, workspace: refFor(ws), mapped: true,
            hidden: false, at: [x - 100, y - 70], size: [10, 10]}, extra);
        const windows = [
            window("8", 90, 90), window("1", 0, 0, {hidden: true}), window("1", 0, 0, {mapped: false}),
            window("2", 0, 0, {monitor: 4, at: [30, 30]}), window("1", 30, 1),
            window(special, 2, 45), window("9", 88, 88, {pinned: true})
        ];
        const seen = Overlap.project(screens, windows);
        compare(seen.west.windows.length, 3);
        compare(seen.east.windows.length, 1);
        for (const edge of ["left", "top", "bottom", "right"]) {
            verify(Overlap.overlaps(seen.west, edge, 12, 100, 100));
            verify(!Overlap.overlaps(seen.east, edge, 12, 100, 100));
        }
    }

    function test_incompleteSnapshot() {
        compare(Overlap.decode("["), null);
        compare(Overlap.decode("{}"), null);
        compare(Overlap.decode("[]"), []);
        const output = Overlap.project([null, {name: "bad"}], [null, {workspace: {}}]);
        compare(Object.keys(output), []);
    }

    function test_strictBoundaryAndOffscreen() {
        const monitor = {windows: [{x: 10, y: 10, width: 80, height: 80},
                                  {x: 100, y: 0, width: 20, height: 20}]};
        for (const edge of ["left", "top", "bottom", "right"]) {
            verify(!Overlap.overlaps(monitor, edge, 10, 100, 100));
            verify(Overlap.overlaps(monitor, edge, 11, 100, 100));
            verify(!Overlap.overlaps(undefined, edge, 11, 100, 100));
        }
    }
}
