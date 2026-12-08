import QtQuick
import QtTest
import "../../src/qml/HyprShelld/Dock/PanelOverlap.js" as Overlap

TestCase {
    name: "PanelOverlap"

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
            hidden: false, visible: true, at: [x - 100, y - 70], size: [10, 10]}, extra);
        const windows = [
            window("8", 90, 90), window("1", 0, 0, {hidden: true}), window("1", 0, 0, {mapped: false}),
            window("1", 0, 0, {visible: false}), window("2", 0, 0, {monitor: 4, at: [30, 30]}), window("1", 30, 1),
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

    function test_barFootprint_data() {
        // A 110x90 logical output, work-area insets of [6, 7, 9, 10],
        // five pixels of outer margin and a twelve-pixel bar.
        return [
            {tag: "top", edge: "top", hit: [11, 12], gap: [11, 11], end: [96, 12], inner: [11, 24]},
            {tag: "bottom", edge: "bottom", hit: [95, 74], gap: [95, 75], end: [10, 74], inner: [95, 62]},
            {tag: "left", edge: "left", hit: [11, 12], gap: [10, 12], end: [11, 75], inner: [23, 12]},
            {tag: "right", edge: "right", hit: [95, 74], gap: [96, 74], end: [95, 11], inner: [83, 74]}
        ];
    }

    function test_barFootprint(data) {
        const monitor = {id: 3, name: "west", x: -110, y: -70, activeWorkspace: ref("1", true),
                         specialWorkspace: {}, reserved: [6, 7, 9, 10]};
        function overlapsAt(point) {
            const client = {monitor: 3, workspace: ref("1", true), mapped: true, hidden: false, visible: true,
                            at: [monitor.x + point[0], monitor.y + point[1]], size: [1, 1]};
            return Overlap.barOverlaps(Overlap.project([monitor], [client]), "west", data.edge, 12, 5, 110, 90);
        }
        verify(overlapsAt(data.hit));
        verify(!overlapsAt(data.gap));
        verify(!overlapsAt(data.end));
        verify(!overlapsAt(data.inner));
        monitor.reserved = [6, 7];
        verify(!overlapsAt(data.hit));
    }

    function test_windowSpanningDisplays() {
        const west = {id: 0, name: "west", x: -100, y: 0, activeWorkspace: ref("1", true),
                      specialWorkspace: ref("special:notes", true), reserved: [0, 0, 0, 0]};
        const east = {id: 1, name: "east", x: 0, y: 0, activeWorkspace: ref("2", true),
                      specialWorkspace: {}, reserved: [0, 0, 0, 0]};
        const win = {monitor: 0, workspace: ref("1", true), floating: true, visible: true,
                     mapped: true, hidden: false, at: [-4, 25], size: [9, 10]};
        function obscuresEast() {
            return Overlap.barOverlaps(Overlap.project([west, east], [win]), "east", "left", 12, 0, 100, 100);
        }
        verify(obscuresEast());
        win.floating = false;
        verify(!obscuresEast());
        win.floating = true;
        win.fullscreen = 1;
        verify(!obscuresEast());
        win.fullscreen = 0;
        win.workspace = ref("3", true);
        verify(!obscuresEast());
        win.workspace = ref("special:notes", true);
        verify(obscuresEast());
        win.workspace = ref("3", true);
        win.pinned = true;
        verify(obscuresEast());
        win.visible = false;
        verify(!obscuresEast());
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
