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
    property int escapes: 0
    Keys.onEscapePressed: ++escapes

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
        compare(panel.agendaDate, "");
        mouseClick(day("2024-02-16"));
        compare(panel.agendaDate, "2024-02-16");
        const back = findChild(panel, "calendarAgendaBack");
        tryVerify(() => back.activeFocus);
        keyClick(Qt.Key_Return);
        tryVerify(() => day("2024-02-16")?.activeFocus);
        compare(panel.agendaDate, "");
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
        compare(panel.firstDate, "1900-01-01");
        const first = findChild(panel, "miniDay-1900-01-01");
        tryVerify(() => first.activeFocus);
        keyClick(Qt.Key_Left);
        compare(panel.selectedDate, "1900-01-01");
        panel.currentTime = new Date(9999, 11, 31, 12);
        panel.resetToToday();
        compare(next.enabled, false);
        compare(panel.lastDate, "9999-12-31");
        keyClick(Qt.Key_PageDown);
        compare(panel.selectedDate, "9999-12-31");
    }

    function test_agendaAndReturnFromAdjacentMonthDay() {
        const panel = openMonth({weekStart: "monday", occupiedDays: ["2024-03-01"], agendaStatus: "ready"});
        const first = panel.firstDate;
        const last = panel.lastDate;
        const day = findChild(panel, "miniDay-2024-03-01");
        verify(day.Accessible.name.includes("Has events"));
        verify(!findChild(panel, "miniDay-2024-02-29").Accessible.name.includes("Has events"));
        mouseClick(day);
        compare(panel.agendaDate, "2024-03-01");
        compare(panel.firstDate, first);
        compare(panel.lastDate, last);
        const list = findChild(panel, "calendarDayEvents");
        const status = findChild(panel, "calendarAgendaStatus");
        compare(status.text, "No events on this day");
        const start = new Date(2024, 1, 29, 23, 30);
        const end = new Date(2024, 2, 1, 1, 0);
        panel.events = [
            {title: "Holiday", allDay: true, start: "2024-03-01", end: "2024-03-02"},
            {title: "<b>Late shift</b>", allDay: false, start: start.toISOString(), end: end.toISOString()}
        ];
        tryCompare(list, "count", 2);
        tryVerify(() => !!list.itemAtIndex(1));
        compare(list.itemAtIndex(0).Accessible.name, "All day · Holiday");
        const entry = list.itemAtIndex(1).Accessible.name;
        verify(entry.includes("<b>Late shift</b>"));
        verify(entry.includes(start.toLocaleDateString(panel.regionalLocale, Locale.ShortFormat)));
        verify(entry.includes(ShellTime.formatTime(end, false)));
        verify(!status.visible);
        panel.agendaStatus = "partial";
        compare(list.count, 2);
        verify(status.visible);
        compare(status.text, "Some events may be missing");
        mouseClick(findChild(panel, "calendarAgendaBack"));
        tryVerify(() => day.activeFocus);
        compare(panel.agendaDate, "");
        compare(panel.browsedMonth.getMonth(), 1);
        compare(panel.selectedDate, "2024-03-01");

        keyClick(Qt.Key_Return);
        tryCompare(panel, "agendaDate", "2024-03-01");
        tryVerify(() => findChild(panel, "calendarAgendaBack").activeFocus);
        keyClick(Qt.Key_Tab);
        tryVerify(() => findChild(panel, "calendarDayEvents").activeFocus);
        const before = escapes;
        keyClick(Qt.Key_Escape);
        compare(escapes, before + 1);
        panel.active = false;
        compare(panel.agendaDate, "");
        compare(panel.firstDate, "");
        compare(panel.lastDate, "");
        tryVerify(() => !findChild(panel, "calendarDayEvents"));
    }

    function test_handoffUsesExplicitAction_data() {
        return [{tag: "native", route: "calendard", label: "More details"},
            {tag: "external", route: "external", label: "Open in default calendar"}];
    }

    function test_handoffUsesExplicitAction(data) {
        const panel = openMonth({calendarAppRoute: data.route});
        const opened = [];
        panel.openDayRequested.connect(date => opened.push(date));
        const day = findChild(panel, "miniDay-2024-02-16");
        mouseClick(day);
        compare(panel.agendaDate, "2024-02-16");
        compare(opened.length, 0);
        const button = findChild(panel, "calendarOpenApp");
        compare(button.text, data.label);
        button.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(opened, ["2024-02-16"]);
        panel.handoffBusy = true;
        verify(!button.enabled);
        panel.handoffBusy = false;
        panel.handoffError = "Could not open the calendar.";
        verify(findChild(panel, "calendarAppError").visible);
        compare(panel.agendaDate, "2024-02-16");
    }

    function test_chooseDefaultKeepsTheDay() {
        const panel = openMonth({calendarAppRoute: "choose"});
        let refreshes = 0;
        const chosen = [];
        panel.appChoicesRequested.connect(() => ++refreshes);
        panel.defaultAppRequested.connect(id => chosen.push(id));
        keyClick(Qt.Key_Return);
        const action = findChild(panel, "calendarOpenApp");
        compare(action.text, "Choose calendar app");
        mouseClick(action);
        compare(refreshes, 1);
        verify(panel.choosingApp);
        const list = findChild(panel, "calendarAppChoices");
        compare(list.count, 0);
        mouseClick(findChild(panel, "calendarAgendaBack"));
        tryVerify(() => action.activeFocus && !panel.choosingApp);
        compare(panel.agendaDate, "2024-02-29");
        panel.calendarApps = [{id: "test-calendar.desktop", name: "Test Calendar"}];
        mouseClick(action);
        tryCompare(list, "count", 1);
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(chosen, ["test-calendar.desktop"]);
        panel.calendarAppRoute = "external";
        panel.finishChoosingApp();
        tryVerify(() => action.activeFocus);
        compare(action.text, "Open in default calendar");
        compare(panel.agendaDate, "2024-02-29");
        mouseClick(findChild(panel, "calendarAgendaBack"));
        tryVerify(() => findChild(panel, "miniDay-2024-02-29").activeFocus);
    }

    function test_agendaReadStates() {
        const panel = openMonth();
        keyClick(Qt.Key_Space);
        tryCompare(panel, "agendaDate", "2024-02-29");
        const status = findChild(panel, "calendarAgendaStatus");
        const list = findChild(panel, "calendarDayEvents");
        panel.events = [{title: "Old event", allDay: true, start: "2024-02-29", end: "2024-03-01"}];
        for (const [state, expected] of [["loading", "Loading events…"], ["no-calendars", "No calendars selected"],
                                          ["no-source", "No local calendar yet"],
                                          ["unavailable", "Calendar unavailable"]]) {
            panel.agendaStatus = state;
            compare(status.text, expected);
            compare(list.count, 0);
        }
        const before = escapes;
        keyClick(Qt.Key_Escape);
        compare(escapes, before + 1);
        mouseClick(findChild(panel, "calendarAgendaBack"));
        const monthStatus = findChild(panel, "calendarMonthStatus");
        tryVerify(() => monthStatus.visible);
        compare(monthStatus.text, "Calendar unavailable");
        panel.agendaStatus = "partial";
        compare(monthStatus.text, "Some event dots may be missing");
        panel.agendaStatus = "ready";
        verify(!monthStatus.visible);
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
