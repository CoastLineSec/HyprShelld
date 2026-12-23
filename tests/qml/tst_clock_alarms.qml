pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/clock" as Clock

TestCase {
    id: test
    name: "ClockAlarms"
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
                property var state: ({alarms: []})
                property bool busy: false
                property bool available: true
                property string error: ""
                property double nowMs: new Date(2026, 11, 23, 12, 0).getTime()
                property var writes: []
                function request(payload) {
                    writes.push(payload);
                    busy = true;
                }
                function update(alarms, message = "") {
                    state = {alarms};
                    error = message;
                    busy = false;
                }
            }
            Clock.AlarmPage {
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
        tryVerify(() => win.page.availableWidth > 200);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "alarm" + suffix);
        verify(control, suffix);
        return control;
    }

    function alarm(fields = {}) {
        return Object.assign({id: "a", label: "Tea", hour: 15, minute: 5, days: [1, 2, 3, 4, 5],
            enabled: true, ringing: false, snoozed: false, occurrence: "",
            nextMs: new Date(2026, 11, 23, 15, 5).getTime()}, fields);
    }

    function test_soundSettings() {
        const win = open();
        win.service.state = {alarms: [], sound: {tone: "chime", volume: 65, ramp: true, filename: "", previewing: false}};
        item(win, "SoundButton").click();
        const popup = findChild(win, "alarmSound");
        verify(popup);
        tryCompare(popup, "visible", true);
        compare(findChild(popup, "alarmVolume").value, 65);
        const selector = findChild(popup, "alarmTone");
        const apply = findChild(popup, "alarmApply");
        verify(!apply.enabled);
        selector.currentIndex = 2;
        verify(!apply.enabled);
        popup.selection = "file:///tmp/Clock%20test.wav";
        verify(apply.enabled);
        apply.click();
        compare(win.service.writes[0].path, "file:///tmp/Clock test.wav");
        compare(win.service.writes[0].action, "soundSave");
        compare(win.service.writes[0].volume, 65);
        compare(win.service.writes[0].tone, "custom");
        verify(win.service.writes[0].ramp);
        popup.close();
    }

    function test_addAndRetry() {
        ShellTime.preferenceProvider = {timeHourCycle: "12h", timeLocale: "en_US"};
        const win = open();
        compare(item(win, "Day1").text, win.page.regional.dayName(1, Locale.ShortFormat));
        const time = item(win, "Time");
        compare(time.twelveHour, true);
        compare(time.minuteOfDay, 420);
        time.selectTime(0, 3, 1);
        compare(time.text, "13:03");
        item(win, "Preset2").click();
        compare(win.page.days.length, 7);
        item(win, "Preset0").click();
        compare(win.page.days.length, 0);
        item(win, "Day7").click();
        item(win, "Day6").click();
        compare(win.page.days, [6, 7]);
        verify(item(win, "Repeat").text.includes("Weekends"));
        item(win, "Day6").click();
        compare(win.page.days, [7]);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        const title = item(win, "Label");
        tryCompare(title, "activeFocus", true);
        title.text = "  Tea  ";
        keyClick(Qt.Key_Return);
        const command = {action: "alarmSave", id: "", occurrence: "", label: "Tea",
                         hour: 13, minute: 3, days: [7], enabled: true};
        compare(win.service.writes, [command]);
        verify(!item(win, "Save").enabled);
        win.service.update([], "Write failed");
        compare(title.text, "  Tea  ");
        compare(time.text, "13:03");
        item(win, "Save").click();
        compare(win.service.writes, [command, command]);
        win.service.update([alarm()]);
        compare(title.text, "");
        compare(time.text, "07:00");
        compare(win.page.days.length, 0);
        compare(item(win, "When0").text, ShellTime.formatMinutes(905));
        verify(item(win, "Next0").text.includes("Today"));
        win.service.nowMs -= 86400000;
        verify(item(win, "Next0").text.includes("Tomorrow"));
        ShellTime.preferenceProvider = {timeHourCycle: "24h", timeLocale: "en_GB"};
        compare(item(win, "When0").text, "15:05");
        compare(time.twelveHour, false);
    }

    function test_editAndEnable() {
        const win = open();
        win.service.update([alarm({enabled: false})]);
        compare(item(win, "Toggle0").checked, false);
        item(win, "Toggle0").click();
        compare(win.service.writes[0], {action: "alarmEnable", id: "a", occurrence: "", enabled: true});
        win.service.update([alarm({enabled: false})], "Could not save");
        verify(!item(win, "Toggle0").checked);
        win.service.update([alarm()]);
        item(win, "Edit0").click();
        compare(item(win, "Time").text, "15:05");
        compare(item(win, "Label").text, "Tea");
        verify(item(win, "Preset1").highlighted);
        verify(!item(win, "Toggle0").enabled);
        keyClick(Qt.Key_Escape);
        verify(!win.page.editing);
        item(win, "Edit0").click();
        item(win, "Day1").click();
        item(win, "Enabled").click();
        item(win, "Save").click();
        compare(win.service.writes[1], {action: "alarmSave", id: "a", occurrence: "", label: "Tea",
            hour: 15, minute: 5, days: [2, 3, 4, 5], enabled: false});
        win.service.update([alarm({enabled: false})]);
        verify(!win.page.editing);
        verify(!item(win, "Toggle0").checked);
        item(win, "Edit0").click();
        verify(!item(win, "Enabled").checked);
        win.service.update([]);
        verify(!item(win, "Save").enabled);
        verify(item(win, "Warning").visible);
        item(win, "Cancel").click();
        verify(item(win, "Save").enabled);
        win.service.available = false;
        verify(!item(win, "Save").enabled);
    }

    function test_snoozeDismissAndRemove() {
        const win = open();
        win.service.update([alarm()]);
        item(win, "Edit0").click();
        win.service.update([alarm({ringing: true, occurrence: "first"})]);
        verify(!item(win, "Save").enabled);
        verify(!item(win, "Toggle0").visible);
        item(win, "Snooze0").click();
        compare(win.service.writes[0], {action: "alarmSnooze", id: "a", occurrence: "first", minutes: 9});
        win.service.update([alarm({snoozed: true})]);
        verify(item(win, "Next0").text.includes("Snoozed"));
        verify(!item(win, "Snooze0").visible);
        item(win, "Dismiss0").click();
        compare(win.service.writes[1], {action: "alarmDismiss", id: "a", occurrence: ""});
        win.service.update([alarm({ringing: true, occurrence: "second"})]);
        item(win, "Dismiss0").click();
        compare(win.service.writes[2], {action: "alarmDismiss", id: "a", occurrence: "second"});
        win.service.update([alarm()]);
        const dialog = item(win, "ConfirmRemove");
        item(win, "Remove0").click();
        tryCompare(dialog, "opened", true);
        dialog.reject();
        compare(win.service.writes.length, 3);
        item(win, "Remove0").click();
        tryCompare(dialog, "opened", true);
        dialog.standardButton(Dialog.Discard).click();
        compare(win.service.writes[3], {action: "alarmRemove", id: "a", occurrence: ""});
        win.service.update([]);
        verify(!win.page.editing);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ShellTime.preferenceProvider = {timeHourCycle: "12h", timeLocale: "en_US"};
        ControlMetrics.active = true;
        const win = open();
        win.service.update([alarm({label: "<i>" + "N".repeat(75), days: [1, 2, 3, 5, 6, 7]}),
            alarm({id: "b", ringing: true, occurrence: "now"})]);
        compare(item(win, "Name0").textFormat, Text.PlainText);
        for (const width of [356, 570, 740, 1024]) {
            win.width = width;
            waitForRendering(win.page);
            for (const suffix of ["Time", "TimePeriod", "Day6", "Day7", "Preset2", "Save", "Name0",
                    "Toggle0", "Edit0", "Remove0", "Snooze1", "Dismiss1"]) {
                const control = item(win, suffix);
                const x = control.mapToItem(win.page, 0, 0).x;
                verify(x >= 0 && x + control.width <= win.width, data.tag + suffix);
            }
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ShellTime.preferenceProvider = null;
        ControlMetrics.active = false;
    }
}
