pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "BarCalendarMonth"
    when: windowShown
    visible: true
    width: 400
    height: 400

    Component {
        id: fixture
        BarCalendarMonth {
            active: true
            width: implicitWidth
            height: implicitHeight
            currentTime: new Date(2024, 1, 29, 23, 58)
        }
    }

    function openMonth(properties = {}) {
        const panel = createTemporaryObject(fixture, testCase, properties);
        verify(panel !== null);
        const selected = findChild(panel, "miniDay-" + panel.selectedDate);
        tryVerify(() => selected && selected.activeFocus);
        return panel;
    }

    function test_pointerAndKeyboard() {
        const panel = openMonth({weekStart: "monday"});
        const day = key => findChild(panel, "miniDay-" + key);
        const today = findChild(panel, "calendarToday");
        const title = findChild(panel, "calendarMonthTitle");
        compare(panel.selectedDate, "2024-02-29");
        compare(today.enabled, false);
        verify(day("2024-02-29").Accessible.selected);
        verify(day("2024-02-29").Accessible.name.includes("Today"));
        verify(day("2024-02-29").activeFocusOnTab);
        verify(!day("2024-02-28").activeFocusOnTab);
        compare(title.text, panel.currentTime.toLocaleDateString(panel.regionalLocale, "MMMM yyyy"));

        keyClick(Qt.Key_Right);
        tryVerify(() => day("2024-03-01")?.activeFocus);
        compare(panel.selectedDate, "2024-03-01");
        keyClick(Qt.Key_Up);
        tryVerify(() => day("2024-02-23")?.activeFocus);
        mouseClick(day("2024-02-16"));
        compare(panel.selectedDate, "2024-02-16");
        verify(day("2024-02-29").Accessible.name.includes("Today") && !day("2024-02-29").Accessible.selected);
        keyClick(Qt.Key_PageDown);
        tryCompare(panel, "selectedDate", "2024-03-16");
        mouseClick(findChild(panel, "calendarPreviousMonth"));
        compare(panel.selectedDate, "2024-02-16");
        mouseClick(today);
        tryVerify(() => day("2024-02-29")?.activeFocus);
        keyClick(Qt.Key_PageUp);
        tryCompare(panel, "selectedDate", "2024-01-29");
        keyClick(Qt.Key_T);
        tryCompare(panel, "selectedDate", "2024-02-29");

        let requests = 0;
        panel.timeSettingsRequested.connect(() => ++requests);
        keyClick(Qt.Key_Tab);
        const settings = findChild(panel, "calendarTimeSettings");
        tryVerify(() => settings.activeFocus);
        keyClick(Qt.Key_Return);
        compare(requests, 1);
    }

    function test_civilBoundariesAndReopen() {
        const panel = openMonth({currentTime: new Date(2024, 11, 31, 23, 59)});
        const previous = findChild(panel, "calendarPreviousMonth");
        const next = findChild(panel, "calendarNextMonth");
        mouseClick(next);
        compare(panel.selectedDate, "2025-01-31");
        mouseClick(next);
        compare(panel.selectedDate, "2025-02-28");
        panel.currentTime = new Date(2025, 0, 1, 0, 0);
        compare(panel.today, "2025-01-01");
        compare(panel.selectedDate, "2025-02-28");
        panel.active = false;
        panel.active = true;
        tryCompare(panel, "selectedDate", "2025-01-01");
        panel.currentTime = new Date(1900, 0, 1, 12);
        panel.resetToToday();
        compare(previous.enabled, false);
        const first = findChild(panel, "miniDay-1900-01-01");
        tryVerify(() => first.activeFocus);
        keyClick(Qt.Key_Left);
        compare(panel.selectedDate, "1900-01-01");
        panel.currentTime = new Date(9999, 11, 31, 12);
        panel.resetToToday();
        compare(next.enabled, false);
        keyClick(Qt.Key_PageDown);
        compare(panel.selectedDate, "9999-12-31");
    }

    function test_weekStartAndFocusThroughAnimation() {
        const panel = openMonth();
        const x = () => findChild(panel, "miniDay-2024-02-01").mapToItem(panel, 0, 0).x;
        panel.weekStart = "monday";
        waitForPolish(panel);
        const mondayX = x();
        panel.weekStart = "sunday";
        tryVerify(() => x() > mondayX + 10);
        const sundayX = x();
        panel.weekStart = "follow-region";
        if (panel.regionalLocale.firstDayOfWeek % 7 === 0)
            tryVerify(() => Math.abs(x() - sundayX) < 1);
        else if (panel.regionalLocale.firstDayOfWeek === Locale.Monday)
            tryVerify(() => Math.abs(x() - mondayX) < 1);
        verify(sundayX !== mondayX);
        panel.active = false;
        panel.enabled = false;
        panel.currentTime = new Date(2024, 5, 8, 12);
        panel.active = true;
        panel.enabled = true;
        tryVerify(() => findChild(panel, "miniDay-2024-06-08")?.activeFocus);
    }
}
