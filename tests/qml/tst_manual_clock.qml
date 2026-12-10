pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ManualClockEditor"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 720
            height: 620
            visible: true
            property bool mirrored: false
            readonly property alias draft: draft
            readonly property alias editor: editor
            readonly property alias format: format
            TimeFormatter { id: format; hourCycle: "12h"; localeName: "en-US"; showPeriod: false }
            QtObject {
                id: draft
                property bool editing: false
                property bool busy: false
                property bool canApply: editing && !busy && !validationText.length && (offsets.length !== 2 || occurrence >= 0)
                property string zoneId: "America/New_York"
                property string errorText: ""
                property string validationText: ""
                property int year: 2028
                property int month: 1
                property int day: 31
                property int hour: 0
                property int minute: 7
                property int second: 8
                property int occurrence: -1
                property var offsets: []
                property var calls: []
                function begin() { calls.push("begin"); editing = true; }
                function cancel() { calls.push("cancel"); editing = false; }
                function setDate(y, m, d) { year = y; month = m; day = d; }
                function setTime(h, m, s) { hour = h; minute = m; second = s; }
                function selectOccurrence(index) { occurrence = index; }
                function apply() { calls.push("apply"); busy = true; }
            }
            Settings.ManualClockEditor {
                id: editor
                x: 12
                y: 12
                width: window.width - 24
                controller: draft
                formatter: format
                available: true
                LayoutMirroring.enabled: window.mirrored
                LayoutMirroring.childrenInherit: true
            }
        }
    }

    function field(window, name) {
        const control = findChild(window.editor, "manualClock" + name);
        verify(control !== null, name);
        return control;
    }
    function openWindow(width = 720, mirrored = false) {
        const window = createTemporaryObject(fixture, testCase, {width, mirrored});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        tryVerify(() => field(window, "Open").width > 0);
        return window;
    }
    function edit(window) {
        mouseClick(field(window, "Open"));
        tryCompare(window.draft, "editing", true);
        tryVerify(() => field(window, "Apply").width > 0);
    }
    function press(window, name, key) {
        field(window, name).forceActiveFocus();
        keyClick(key);
    }

    function test_disabledAndCanceledNeverApply() {
        const window = openWindow();
        window.editor.available = false;
        const open = field(window, "Open");
        verify(!open.enabled);
        mouseClick(open);
        compare(window.draft.calls, []);
        window.editor.available = true;
        edit(window);
        verify(field(window, "Zone").text.includes("America/New_York"));
        window.editor.available = false;
        verify(!field(window, "Apply").enabled && !field(window, "Hour").enabled);
        mouseClick(field(window, "Cancel"));
        compare(window.draft.calls, ["begin", "cancel"]);
        window.draft.errorText = "The clock changed while editing.";
        verify(field(window, "Error").visible);
    }

    function test_hourCycleDoesNotChangeTheDraft() {
        const window = openWindow();
        edit(window);
        const hour = field(window, "Hour");
        const period = field(window, "Period");
        compare(hour.currentText, "12");
        verify(period.visible);
        compare(period.currentText, "AM");
        press(window, "Period", Qt.Key_Down);
        compare(window.draft.hour, 12);
        press(window, "Hour", Qt.Key_Up);
        compare(window.draft.hour, 23);
        press(window, "Minute", Qt.Key_Down);
        press(window, "Second", Qt.Key_Up);
        compare(window.draft.minute, 8);
        compare(window.draft.second, 7);
        window.format.hourCycle = "24h";
        verify(!period.visible);
        compare(hour.currentText, "23");
        window.draft.hour = 1;
        compare(hour.currentText, "01");
        window.format.hourCycle = "12h";
        compare(hour.currentText, "1");
        window.format.leadingZero = true;
        compare(hour.currentText, "01");
        window.format.localeName = "ja-JP";
        tryVerify(() => period.x < hour.x);
        compare(window.draft.hour, 1);
        compare(window.draft.calls, ["begin"]);
    }

    function test_invalidDateAndRepeatedTimeRequireCorrection() {
        const window = openWindow();
        edit(window);
        press(window, "Month", Qt.Key_Down);
        compare(window.draft.month, 2);
        compare(window.draft.day, 31);
        window.draft.validationText = "Choose a valid calendar date.";
        const apply = field(window, "Apply");
        verify(field(window, "Validation").visible && !apply.enabled);
        press(window, "Day", Qt.Key_Up);
        press(window, "Year", Qt.Key_Up);
        compare(window.draft.day, 30);
        compare(window.draft.year, 2029);
        window.draft.setDate(2029, 11, 4);
        window.draft.setTime(1, 30, 0);
        window.draft.validationText = "";
        window.draft.offsets = ["UTC-04:00", "UTC-05:00"];
        const occurrence = field(window, "Occurrence");
        verify(occurrence.visible && !apply.enabled);
        compare(occurrence.currentIndex, -1);
        verify(occurrence.textAt(0).includes("UTC-04:00"));
        verify(occurrence.textAt(1).includes("UTC-05:00"));
        press(window, "Occurrence", Qt.Key_Down);
        press(window, "Occurrence", Qt.Key_Down);
        compare(window.draft.occurrence, 1);
        tryVerify(() => apply.enabled && occurrence.width > 0);
        waitForPolish(window.editor);
        mouseClick(apply);
        compare(window.draft.calls, ["begin", "apply"]);
        verify(!apply.enabled && !field(window, "Cancel").enabled);
        verify(field(window, "Pending").visible);
    }

    function test_wideDateAndTimeTextFits() {
        const window = openWindow();
        edit(window);
        waitForPolish(window.editor);
        verify(window.editor.wide);
        for (const name of ["Month", "Day", "Hour", "Minute", "Second", "Period"]) {
            const fieldText = field(window, name).contentItem;
            verify(fieldText.contentWidth <= fieldText.width - fieldText.leftPadding - fieldText.rightPadding + 1, name);
        }
    }

    function test_compactFields_data() {
        return [{tag: "12h-rtl", cycle: "12h", mirrored: true},
                {tag: "24h-ltr", cycle: "24h", mirrored: false}];
    }
    function test_compactFields(data) {
        const window = openWindow(304, data.mirrored);
        window.format.hourCycle = data.cycle;
        edit(window);
        window.draft.offsets = ["UTC+11:00", "UTC+10:30"];
        window.draft.validationText = "Choose which occurrence of the repeated local time you mean.";
        waitForPolish(window.editor);
        const editor = window.editor;
        for (const name of ["Month", "Day", "Year", "Hour", "Minute", "Second", "Period",
                            "Occurrence", "Validation", "Apply", "Cancel"]) {
            const child = field(window, name);
            if (name === "Period" && data.cycle === "24h") continue;
            const p = child.mapToItem(editor, 0, 0);
            verify(child.visible && child.width > 0 && p.x >= 0 && p.x + child.width <= editor.width + 1, name);
            verify(p.y >= 0 && p.y + child.height <= editor.height + 1, name);
        }
    }
}
