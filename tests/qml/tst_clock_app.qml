pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/clock" as Clock

TestCase {
    id: test
    name: "ClockApplication"
    when: windowShown

    Component {
        id: application
        ApplicationWindow {
            width: 880
            height: 630
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias app: app
            property alias service: service
            QtObject {
                id: service
                property var state: ({timers: []})
                property bool busy: false
                property bool available: true
                property string error: ""
                property double nowMs: new Date(2026, 8, 28, 17, 15, 30).getTime()
                property var writes: []
                function remaining(timer, now) {
                    return timer.status === "running" ? Math.max(0, timer.end - now) : timer.remainingMs;
                }
                function request(payload) { writes.push(payload); }
            }
            Clock.ClockView {
                id: app
                anchors.fill: parent
                clock: service
            }
        }
    }

    function open(properties = {}) {
        const win = createTemporaryObject(application, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.app);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.app, "clock" + suffix);
        verify(control, suffix);
        return control;
    }

    function samples(win) {
        return [
            {id: "a", label: "<b>Tea</b>", status: "running", durationMs: 180000, end: win.service.nowMs + 123040},
            {id: "b", label: "Dinner", status: "paused", durationMs: 5400000, remainingMs: 3661000}
        ];
    }

    function test_presetsAndKeyboard() {
        const win = open();
        compare(item(win, "DialValue").text, "05:00");
        mouseClick(item(win, "Preset15"));
        compare(item(win, "DialValue").text, "15:00");
        const hours = item(win, "HoursInput");
        hours.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        compare(item(win, "DialValue").text, "01:15:00");
        keyClick(Qt.Key_N, Qt.ControlModifier);
        tryCompare(item(win, "Label"), "activeFocus", true);
        item(win, "Label").text = " Laundry ";
        keyClick(Qt.Key_Return);
        compare(win.service.writes.length, 1);
        compare(win.service.writes[0], {action: "start", durationMs: 4500000, label: "Laundry"});
    }

    function test_durationValidationAndLimits() {
        const win = open();
        const start = item(win, "Start");
        item(win, "MinutesInput").text = "60";
        verify(!start.enabled);
        item(win, "MinutesInput").text = "00";
        verify(!start.enabled);
        item(win, "SecondsInput").text = "01";
        verify(start.enabled);
        item(win, "HoursInput").text = "99";
        item(win, "MinutesInput").text = "59";
        item(win, "SecondsInput").text = "59";
        start.click();
        compare(win.service.writes[0].durationMs, 359999000);
        win.service.state = {timers: Array.from({length: 64}, (_, i) =>
            ({id: String(i), status: "finished", durationMs: 1000, remainingMs: 0}))};
        verify(!start.enabled);
    }

    function test_multipleTimers() {
        const win = open();
        const rows = samples(win);
        win.service.state = {timers: rows};
        compare(item(win, "DialValue").text, "01:01:01");
        const action = item(win, "Primary");
        action.click();
        compare(win.service.writes[0], {action: "resume", id: "b"});
        const first = item(win, "Select0");
        first.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(item(win, "DialHeading").text, rows[0].label);
        compare(item(win, "DialHeading").textFormat, Text.PlainText);
        compare(item(win, "DialValue").text, "02:04");
        win.service.nowMs += 1000;
        compare(item(win, "DialValue").text, "02:03");
        action.click();
        compare(win.service.writes[1], {action: "pause", id: "a"});
        item(win, "Restart").click();
        compare(win.service.writes[2], {action: "restart", id: "a"});
        win.service.state = {timers: [Object.assign({}, rows[0], {id: "c"}), rows[1]]};
        item(win, "Remove").click();
        compare(win.service.writes[3], {action: "remove", id: "c"});
        win.service.state = {timers: [{id: "a", status: "finished", remainingMs: 0, durationMs: 1000}]};
        compare(item(win, "DialValue").text, "00:00");
        verify(!item(win, "Remove").visible);
        action.click();
        compare(win.service.writes[4], {action: "dismiss", id: "a"});
    }

    function test_sharedHourFormat() {
        const win = open();
        const end = new Date(win.service.nowMs + 300000);
        for (const cycle of ["12h", "24h"]) {
            ShellTime.preferenceProvider = {timeHourCycle: cycle, timeLocale: "en_US", timeShowPeriod: true};
            const caption = item(win, "DialCaption").text;
            verify(caption.includes(ShellTime.formatTime(end, true)));
            verify(caption.includes(cycle === "12h" ? "PM" : "17:20"));
        }
    }

    function test_compactNavigationAndCaption() {
        ShellTime.preferenceProvider = {timeHourCycle: "12h", timeLocale: "en_US", timeShowPeriod: true};
        const win = open({width: 380, height: 410});
        const compact = findChild(win.app, "compactNavigation");
        const tabs = item(win, "Navigation");
        verify(compact.visible && !tabs.visible);
        const caption = item(win, "DialCaption");
        const dial = item(win, "TimerDial");
        verify(caption.width < dial.height * 0.6);
        verify(!caption.truncated);
        compact.activated(1);
        compare(tabs.currentIndex, 1);
        win.width = 880;
        tryCompare(tabs, "visible", true);
        compare(tabs.currentIndex, 1);
        tabs.currentIndex = 0;
        win.width = 380;
        tryCompare(compact, "visible", true);
        compare(compact.currentIndex, 0);
    }

    function test_worldOverviewAndManager() {
        const win = open({width: 816, height: 528});
        win.app.world = {cities: [{id: "1", name: "London"}], analog: false, showWeather: false,
            error: "", search: () => [], reading: () => ({minutes: 60, days: 1, offset: 300, day: false})};
        win.app.weather = {cached: {}};
        mouseClick(item(win, "Tab_globe"));
        tryCompare(item(win, "Navigation"), "currentIndex", 3);
        const face = item(win, "LocalFace");
        const city = findChild(win.app, "worldCity0");
        verify(city);
        for (const width of [816, 380]) {
            win.width = width;
            waitForRendering(win.app);
            verify(face.width > 110);
            verify(city.width > 260);
            const p = city.mapToItem(win.app, 0, 0);
            verify(p.x >= 0 && p.x + city.width <= width);
        }
        mouseClick(city);
        tryCompare(win.app, "editingCities", true);
        verify(findChild(win.app, "worldSearch"));
        keyClick(Qt.Key_Escape);
        tryCompare(win.app, "editingCities", false);
        win.width = 816;
        tryCompare(item(win, "Navigation"), "visible", true);
        mouseClick(item(win, "Tab_hourglass"));
        tryCompare(item(win, "Navigation"), "currentIndex", 0);
        mouseClick(item(win, "ToggleFocus"));
        tryCompare(item(win, "Navigation"), "currentIndex", 4);
        verify(item(win, "FocusPage").visible);
        mouseClick(item(win, "ToggleFocus"));
        tryCompare(item(win, "Navigation"), "currentIndex", 0);
    }

    function test_unavailableAndBusy() {
        const win = open();
        win.service.state = {timers: samples(win)};
        win.service.busy = true;
        verify(!item(win, "Start").enabled);
        verify(!item(win, "Primary").enabled);
        win.service.busy = false;
        win.service.available = false;
        win.service.error = "<b>Unavailable</b>";
        verify(!item(win, "Start").enabled);
        compare(item(win, "Status").text, win.service.error);
        compare(item(win, "Status").textFormat, Text.PlainText);
        win.service.available = true;
        win.service.error = "";
        verify(item(win, "Start").enabled);
        verify(!item(win, "Status").visible);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open({width: 380, height: 390});
        const rows = samples(win);
        rows[1].label = "x".repeat(80);
        win.service.state = {timers: rows};
        for (const width of [380, 572, 770, 1024]) {
            win.width = width;
            waitForRendering(win.app);
            for (const suffix of ["TimerDial", "HoursInput", "SecondsInput", "Start", "Primary", "Restart",
                                  "Remove", "Select0", "Select1"]) {
                const control = item(win, suffix);
                const x = control.mapToItem(win.app, 0, 0).x;
                verify(x >= 0 && x + control.width <= win.width, data.tag + suffix);
            }
        }
    }

    function cleanup() {
        ShellTime.preferenceProvider = null;
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
