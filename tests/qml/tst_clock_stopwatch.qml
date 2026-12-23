pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/clock" as Clock

TestCase {
    id: test
    name: "ClockStopwatch"
    when: windowShown

    Component {
        id: application
        ApplicationWindow {
            width: 880
            height: 630
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias page: page
            property alias service: service
            QtObject {
                id: service
                property var state: ({stopwatch: {status: "idle", elapsedMs: 0, lapLimit: 200, laps: [], history: []}})
                property bool busy: false
                property bool available: true
                property bool smoothMode: false
                property double nowMs: 0
                property var writes: []
                function elapsed(watch, now) { return watch.elapsedMs + now; }
                function smooth(enabled) { smoothMode = enabled; }
                function request(payload) { writes.push(payload.action); }
            }
            Clock.StopwatchPage {
                id: page
                anchors.fill: parent
                clock: service
            }
        }
    }

    function open() {
        const win = createTemporaryObject(application, null);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.page);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "stopwatch" + suffix);
        verify(control, suffix);
        return control;
    }

    function run(win, status, elapsedMs, laps = [], history = []) {
        win.service.state = {stopwatch: {status, elapsedMs, laps, history, lapLimit: 200}};
    }

    function test_commandsAndTiming() {
        const win = open();
        const primary = item(win, "Primary");
        const lap = item(win, "LapOrReset");
        const dial = item(win, "Dial");
        verify(!lap.enabled);
        compare(dial.value, "00:00.00");
        primary.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        run(win, "running", 12340);
        compare(win.service.smoothMode, true);
        compare(dial.value, "00:12.34");
        win.service.nowMs += 250;
        compare(dial.value, "00:12.59");
        lap.click();
        keyClick(Qt.Key_L, Qt.ControlModifier);
        primary.click();
        run(win, "paused", 12590);
        verify(!win.service.smoothMode);
        win.service.nowMs += 1000;
        compare(dial.value, "00:12.59");
        primary.click();
        lap.click();
        compare(win.service.writes, ["stopwatchStart", "stopwatchLap", "stopwatchLap",
                                     "stopwatchPause", "stopwatchResume", "stopwatchReset"]);
    }

    function test_lapsAndPaging() {
        const win = open();
        run(win, "running", 3661010, [10000, 20200, 29200]);
        compare(item(win, "Dial").value, "01:01:01.01");
        compare(item(win, "LiveDuration0").text, "00:09.00");
        compare(item(win, "LiveSplit0").text, "00:29.20");
        verify(item(win, "LiveLap0").text.includes("Best"));
        run(win, "running", 250000, Array.from({length: 200}, (_, i) => (i + 1) * 1000));
        verify(!item(win, "LapOrReset").enabled);
        compare(item(win, "LiveSplit0").text, "03:20.00");
        item(win, "LiveOlder").click();
        compare(item(win, "LiveSplit0").text, "03:14.00");
        item(win, "LiveNewer").click();
        compare(item(win, "LiveSplit0").text, "03:20.00");
        win.page.visible = false;
        verify(!win.service.smoothMode);
        win.page.visible = true;
        verify(win.service.smoothMode);
        win.service.busy = true;
        verify(!item(win, "Primary").enabled);
        win.service.busy = false;
        win.service.available = false;
        verify(!win.service.smoothMode);
        verify(!item(win, "Primary").enabled);
    }

    function test_historyAndConfirmation() {
        const win = open();
        run(win, "paused", 100, [], [{elapsedMs: 52500, endedAtMs: 1800000000000, laps: [13000, 28100]}]);
        compare(item(win, "Total0").text, "00:52.50");
        item(win, "Expand0").click();
        compare(item(win, "Run0Duration0").text, "00:15.10");
        compare(item(win, "Run0Split0").text, "00:28.10");
        item(win, "Clear").click();
        const dialog = item(win, "ConfirmClear");
        tryCompare(dialog, "opened", true);
        dialog.reject();
        compare(win.service.writes.length, 0);
        item(win, "Clear").click();
        tryCompare(dialog, "opened", true);
        dialog.standardButton(Dialog.Discard).click();
        compare(win.service.writes, ["stopwatchClear"]);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open();
        run(win, "paused", 3661010, [5000, 9000], [{elapsedMs: 126000, endedAtMs: 1800000000000, laps: [60000]}]);
        for (const width of [356, 570, 740, 1024]) {
            win.width = width;
            waitForRendering(win.page);
            for (const suffix of ["Dial", "Primary", "LapOrReset", "LiveDuration0", "LiveSplit0", "Expand0", "Clear"]) {
                const control = item(win, suffix);
                const x = control.mapToItem(win.page, 0, 0).x;
                verify(x >= 0 && x + control.width <= win.width, data.tag + suffix);
            }
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
