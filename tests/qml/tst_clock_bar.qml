pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: test
    name: "ClockBar"
    when: windowShown

    QtObject {
        id: service
        property bool available: true
        property bool busy: false
        property string error: ""
        property var state: ({})
        property int readers: 0
        property int opens: 0
        property var writes: []
        function subscribeBar() { ++readers; }
        function unsubscribeBar() { --readers; }
        function remaining(entry, now) {
            return entry.status === "running" ? entry.remainingMs - (now - state.sampleMs) : entry.remainingMs;
        }
        function request(command) { writes.push(command); }
        function openApp() { ++opens; }
    }

    readonly property date sample: new Date(2026, 8, 28, 17, 15, 30)
    Component {
        id: fixture
        Window {
            id: win
            width: 660
            height: 390
            visible: true
            color: ShellTheme.canvas
            property bool clockEnabled: true
            property int settingsRequests: 0
            property alias widget: widget
            property alias panel: panel
            TimeWidget {
                id: widget
                x: 10
                y: 10
                width: implicitWidth
                height: implicitHeight
                currentTime: test.sample
                clockService: win.clockEnabled ? service : null
                widgetSettings: Object.assign({}, TimeWidgetSettings.legacyDefaults,
                    {displayMode: "date-time", clickAction: "calendar", dateStyle: "short"})
                animationsEnabled: false
                selected: panel.active
                onRequested: {
                    if (opensCalendar) panel.active = !panel.active;
                    else ++win.settingsRequests;
                }
                onClockRequested: panel.active = !panel.active
            }
            BarCalendarMonth {
                id: panel
                x: 300
                y: 10
                width: implicitWidth
                height: implicitHeight
                active: false
                visible: active
                currentTime: test.sample
                clockSummary: widget.clockSummary
                initialClock: widget.quickClock
            }
        }
    }
    function init() {
        compare(service.readers, 0);
        service.available = true;
        service.busy = false;
        service.state = {};
        service.error = "";
        service.writes = [];
        service.opens = 0;
        ShellTime.preferenceProvider = {timeHourCycle: "24h", timeLocale: "en_US"};
    }
    function cleanup() {
        ShellTime.preferenceProvider = null;
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
    function open(properties = {}) {
        const win = createTemporaryObject(fixture, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForPolish(win.widget);
        return win;
    }
    function item(win, name) {
        const found = findChild(win.widget, name) || findChild(win.panel, name);
        verify(found, name);
        return found;
    }
    function timer(status, remainingMs = 90001) {
        return {id: "a", status, remainingMs, label: "Private timer"};
    }
    function alarm(nextMs) {
        return {id: "bell", enabled: true, nextMs, label: "Private alarm", occurrence: "alert-1"};
    }
    function quick(win) {
        mouseClick(item(win, "timeWidgetControl"), 10, 10, Qt.RightButton);
        tryCompare(win.panel, "showingClock", true);
        tryCompare(item(win, "barClockBack"), "activeFocus", true);
    }

    function test_demandAndPrivacy() {
        const first = open({clockEnabled: false});
        compare(service.readers, 0);
        const idleWidth = first.widget.width;
        verify(!first.panel.canShowClock);
        first.clockEnabled = true;
        const second = open();
        compare(service.readers, 2);
        const early = alarm(sample.getTime() + 600000);
        service.state = {alarms: [alarm(sample.getTime() + 86400000), early,
            Object.assign(alarm(sample.getTime() + 1000), {enabled: false})]};
        compare(first.widget.width, idleWidth);
        verify(first.widget.description.includes("17:25"));
        verify(!first.widget.description.includes("Private"));
        verify(!item(second, "timeWidgetClock").seconds);
        service.state = {sampleMs: sample.getTime(), timers: [timer("paused", 100), timer("running")]};
        const text = item(first, "timeWidgetCountdown");
        compare(text.text, "01:31");
        verify(text.visible && first.widget.width > idleWidth);
        verify(!item(first, "timeWidgetControl").Accessible.description.includes("Private"));
        verify(item(second, "timeWidgetClock").seconds);
        first.widget.currentTime = new Date(sample.getTime() + 1000);
        compare(text.text, "01:30");
        second.hide();
        tryCompare(service, "readers", 1);
        first.clockEnabled = false;
        compare(service.readers, 0);
        verify(!text.visible);
        compare(first.widget.width, idleWidth);
        verify(!item(first, "timeWidgetClock").seconds);
    }

    function test_sideBarAndSettingsShortcut() {
        const win = open();
        win.widget.vertical = true;
        win.widget.width = 24;
        win.widget.widgetSettings = TimeWidgetSettings.legacyDefaults;
        service.state = {sampleMs: sample.getTime(), timers: [timer("running", 3661000)]};
        const text = item(win, "timeWidgetCountdown");
        compare(text.text, "01\n01\n01");
        verify(text.visible && text.paintedWidth <= 24 && text.y + text.height <= win.widget.height);
        const button = item(win, "timeWidgetControl");
        mouseClick(button);
        compare(win.settingsRequests, 1);
        button.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        tryCompare(win.panel, "showingClock", true);
        win.clockEnabled = false;
        verify(!win.panel.showingClock);
        verify(!item(win, "calendarClock").visible);
        compare(win.settingsRequests, 1);
    }

    function test_calendarAndTimerPresets() {
        const win = open();
        mouseClick(item(win, "timeWidgetControl"));
        tryCompare(win.panel, "active", true);
        verify(!win.panel.showingClock);
        win.panel.shiftMonth(1);
        const selected = win.panel.selectedDate;
        mouseClick(item(win, "calendarClock"));
        tryCompare(win.panel, "showingClock", true);
        for (const minutes of [1, 5, 15]) {
            mouseClick(item(win, "barClockStart" + minutes));
            compare(service.writes.pop(), {action: "start", durationMs: minutes * 60000, label: ""});
        }
        mouseClick(item(win, "barClockOpen"));
        compare(service.opens, 1);
        service.busy = true;
        verify(!item(win, "barClockStart5").enabled);
        service.busy = false;
        service.available = false;
        service.error = "Clock unavailable";
        compare(item(win, "barClockError").text, service.error);
        verify(!item(win, "barClockStart1").enabled);
        mouseClick(item(win, "barClockBack"));
        compare(win.panel.showingClock, false);
        compare(win.panel.selectedDate, selected);
    }

    function test_quickControls() {
        const win = open();
        quick(win);
        for (const [status, action] of [["running", "pause"], ["paused", "resume"], ["finished", "dismiss"]]) {
            service.state = {sampleMs: sample.getTime(), timers: [timer(status)],
                focus: {status, phase: "break", remainingMs: 20000}};
            waitForRendering(win.panel, 200);
            if (status === "running")
                compare(win.widget.clockSummary.countdown, "00:20");
            else
                verify(!item(win, "timeWidgetClock").seconds);
            mouseClick(item(win, "barClockAction0"));
            compare(service.writes.pop(), {action: "focus" + action[0].toUpperCase() + action.slice(1)});
            mouseClick(item(win, "barClockAction1"));
            compare(service.writes.pop(), {action, id: "a"});
        }
        win.panel.active = false;
        mouseClick(item(win, "timeWidgetControl"));
        verify(win.panel.active && !win.panel.showingClock);
    }

    function test_alerts_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_alerts(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "dark",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open();
        service.state = {sampleMs: sample.getTime(), alarms: [Object.assign(alarm(0), {ringing: true})],
            timers: [timer("running")]};
        quick(win);
        verify(!win.widget.description.includes("Private"));
        compare(item(win, "barClockAlert0").text, "Alarm ringing");
        compare(item(win, "barClockName0").text, "Timer");
        mouseClick(item(win, "barClockSnooze0"));
        compare(service.writes.pop(), {action: "alarmSnooze", id: "bell", occurrence: "alert-1", minutes: 9});
        mouseClick(item(win, "barClockAlarmDismiss0"));
        compare(service.writes.pop(), {action: "alarmDismiss", id: "bell", occurrence: "alert-1"});
        service.state = {alarms: [Object.assign(alarm(sample.getTime() + 540000), {snoozed: true, occurrence: ""})]};
        verify(!item(win, "barClockSnooze0").visible);
        compare(item(win, "barClockAlarmDismiss0").text, "End snooze");
        verify(item(win, "barClockNext").text.includes("17:24"));
        mouseClick(item(win, "barClockAlarmDismiss0"));
        compare(service.writes.pop(), {action: "alarmDismiss", id: "bell", occurrence: ""});
    }
}
