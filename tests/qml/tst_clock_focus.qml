pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/clock" as Clock

TestCase {
    id: test
    name: "ClockFocus"
    when: windowShown

    function session(overrides = {}) {
        return {focus: Object.assign({status: "idle", phase: "work", round: 1, rounds: 4, workMinutes: 25,
            breakMinutes: 5, remainingMs: 0, durationMs: 1500000, quiet: false}, overrides)};
    }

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
                property var state: test.session()
                property bool busy: false
                property bool available: true
                property double nowMs: 0
                property var writes: []
                function remaining(info, now) {
                    return info.status === "running" ? Math.max(0, info.remainingMs - now) : info.remainingMs;
                }
                function request(payload) { writes.push(payload); }
            }

            Clock.FocusPage {
                id: app
                anchors.fill: parent
                anchors.margins: 12
                clock: service
            }
        }
    }

    function open() {
        const win = createTemporaryObject(application, null);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        tryCompare(win.app, "width", win.width - 24);
        return win;
    }

    function item(win, suffix) {
        const result = findChild(win.app, "focus" + suffix);
        verify(result, suffix);
        return result;
    }

    function test_plan() {
        const win = open();
        compare(item(win, "Dial").value, "25:00");
        verify(!item(win, "Quiet").checked);
        compare(win.app.totalMinutes, 115);
        item(win, "Rounds").value = 1;
        verify(!item(win, "Rest").enabled);
        compare(win.app.totalMinutes, 25);
        item(win, "Work").value = 90;
        item(win, "Rounds").value = 2;
        item(win, "Rest").value = 15;
        item(win, "Quiet").click();
        win.service.state = Object.assign(session(), {timers: [{}]});
        compare(win.app.totalMinutes, 195);
        compare(item(win, "Dial").value, "01:30:00");
        item(win, "Start").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(win.service.writes[0], {action: "focusStart", workMinutes: 90, breakMinutes: 15, rounds: 2, quiet: true});
    }

    function test_runningPauseAndBreak() {
        const win = open();
        win.service.state = session({status: "running", remainingMs: 64001, workMinutes: 31, quiet: true});
        verify(win.app.silencing);
        verify(!item(win, "Work").enabled);
        compare(item(win, "Work").value, 31);
        verify(item(win, "Quiet").checked);
        compare(item(win, "Dial").value, "01:05");
        win.service.nowMs = 1001;
        compare(item(win, "Dial").value, "01:03");
        item(win, "Pause").click();
        compare(win.service.writes[0], {action: "focusPause"});
        win.service.state = session({status: "paused", remainingMs: 63000, quiet: true});
        verify(!win.app.silencing);
        win.service.nowMs = 11000;
        compare(item(win, "Dial").value, "01:03");
        item(win, "Pause").click();
        compare(win.service.writes[1], {action: "focusResume"});
        win.service.state = session({status: "running", phase: "break", remainingMs: 300000, durationMs: 300000, quiet: true});
        verify(!win.app.silencing);
        compare(item(win, "Dial").value, "04:49");
        item(win, "Skip").click();
        compare(win.service.writes[2], {action: "focusSkip"});
    }

    function test_stopConfirmationAndCompletion() {
        const win = open();
        win.service.state = session({status: "running", round: 4, remainingMs: 10000});
        const dialog = item(win, "ConfirmStop");
        item(win, "Stop").click();
        tryCompare(dialog, "opened", true);
        dialog.reject();
        compare(win.service.writes.length, 0);
        item(win, "Stop").click();
        tryCompare(dialog, "opened", true);
        dialog.standardButton(Dialog.Discard).click();
        compare(win.service.writes[0], {action: "focusStop"});
        win.service.state = session({status: "finished", round: 4, remainingMs: 0, quiet: true});
        verify(!win.app.silencing);
        compare(item(win, "Dial").value, "00:00");
        item(win, "Dismiss").click();
        compare(win.service.writes[1], {action: "focusDismiss"});
        win.service.state = session({rounds: 3, quiet: true});
        compare(item(win, "Rounds").value, 3);
        verify(item(win, "Quiet").checked);
        win.service.busy = true;
        verify(!item(win, "Start").enabled);
        win.service.available = false;
        win.service.busy = false;
        verify(!item(win, "Start").enabled);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open();
        win.service.state = session({status: "running", rounds: 12, round: 11,
            workMinutes: 180, durationMs: 10800000, remainingMs: 10800000, quiet: true});
        for (const width of [380, 715, 880, 1200]) {
            win.width = width;
            waitForRendering(win.app);
            for (const suffix of ["Dial", "Work", "Rest", "Quiet", "QuietNote", "Pause", "Skip", "Stop"]) {
                const control = item(win, suffix);
                const x = control.mapToItem(win.app, 0, 0).x;
                verify(x >= 0 && x + control.width <= win.app.width, suffix + " at " + width);
            }
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
