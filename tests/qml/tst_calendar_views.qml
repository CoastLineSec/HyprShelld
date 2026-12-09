pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calendard/CalendarLayout.js" as CalendarLayout

TestCase {
    id: testCase
    name: "CalendarViews"
    when: windowShown
    width: 1160; height: 850
    Component { id: harness; CalendarViewsHarness {} }
    function openWindow(properties) {
        const window = createTemporaryObject(harness, testCase, properties || {});
        verify(window !== null);
        window.view.selectDay("2026-09-24");
        waitForRendering(window.view);
        return window;
    }
    function cleanup() { ShellTheme.previewMode = ""; ShellTime.preferenceProvider = null; }
    function visualChild(item, name) {
        if (item.objectName === name)
            return item;
        for (const child of item.children || []) {
            const found = visualChild(child, name);
            if (found)
                return found;
        }
        return null;
    }
    function test_viewRangeNavigation() {
        const window = openWindow();
        window.view.setView("week");
        compare(CalendarLayout.dateKey(window.view.rangeStart), "2026-09-21");
        compare(CalendarLayout.dateKey(window.view.rangeEnd), "2026-09-28");
        window.view.moveRange(1);
        compare(window.view.selectedDate, "2026-10-01");
        compare(window.preferences.defaultView, "month");
        window.view.setView("day");
        window.view.moveRange(-1);
        compare(window.view.selectedDate, "2026-09-30");
        compare(window.view.rangeDays, 1);
        window.view.setView("agenda");
        compare(window.view.rangeDays, 42);
        window.view.today();
        compare(window.view.selectedDate, "2026-09-24");
    }
    function test_selectedDayOpensInContextAfterDraftCloses() {
        const window = openWindow();
        const view = window.view;
        const editor = view.eventEditor;
        const search = findChild(window, "calendarSearch");
        search.text = "Design";
        tryCompare(view, "searchQuery", "Design");
        view.newEvent();
        tryCompare(editor, "opened", true);
        editor.setField("title", "Keep this draft");
        const draft = JSON.stringify(editor.draft);

        view.requestedDate = "2024-02-29";
        compare(view.selectedDate, "2026-09-24");
        compare(view.viewMode, "month");
        compare(JSON.stringify(editor.draft), draft);
        verify(editor.opened && editor.dirty);
        view.requestedDate = "2026-11-01";
        editor.close();
        tryCompare(view, "selectedDate", "2026-11-01");
        compare(view.viewMode, "day");
        compare(view.requestedDate, "");
        compare(search.text, "");
        compare(view.searchQuery, "");
        compare(window.calendar.saveCount, 0);
        compare(window.preferences.defaultView, "month");

        view.setView("week");
        view.requestedDate = "2026-11-01";
        compare(view.viewMode, "day");
        compare(view.rangeDays, 1);
    }
    function test_weekStartAndDefaultView() {
        const window = openWindow();
        window.preferences.defaultView = "week";
        compare(window.view.viewMode, "week");
        window.preferences.weekStart = "sunday";
        compare(window.view.rangeStart.getDay(), 0);
        window.view.setView("day");
        window.preferences.defaultView = "agenda";
        compare(window.view.viewMode, "day");
    }
    function test_overlapLayoutAndBackToBack() {
        const window = openWindow();
        const data = window.sampleEvents();
        const segments = CalendarLayout.timedSegments(data, new Date(2026, 8, 24), 1, 20);
        compare(segments.length, 4);
        compare(segments[0].columns, 3);
        compare(segments[1].columns, 3);
        compare(segments[2].columns, 3);
        compare(segments[3].columns, 1);
        compare(segments[3].endMinute, 1440);
        verify(segments[3].continuesAfter);
        const adjacent = CalendarLayout.timedSegments([window.event(), window.event({key: "two", start: new Date(2026, 8, 24, 10), end: new Date(2026, 8, 24, 11)})], new Date(2026, 8, 24), 1, 20);
        compare(adjacent[0].columns, 1);
        compare(adjacent[1].columns, 1);
    }
    function test_allDayExclusiveEndAndClippedSpan() {
        const window = openWindow();
        const data = [window.event({allDay: true, startDate: "2026-09-20", endDate: "2026-09-23"}),
            window.event({key: "second", allDay: true, startDate: "2026-09-22", endDate: "2026-09-30"})];
        const spans = CalendarLayout.allDaySegments(data, new Date(2026, 8, 21), 7);
        compare(spans[0].span, 2);
        verify(spans[0].continuesBefore);
        compare(spans[1].day, 1);
        compare(spans[1].span, 6);
        compare(spans[1].lane, 1);
        verify(spans[1].continuesAfter);
        compare(CalendarLayout.eventsForDay([data[0]], "2026-09-23").length, 0);
    }
    function test_midnightMultidaySegments() {
        const window = openWindow();
        const event = window.event({start: new Date(2026, 8, 24, 23), end: new Date(2026, 8, 26)});
        const segments = CalendarLayout.timedSegments([event], new Date(2026, 8, 24), 3, 20);
        compare(segments.length, 2);
        compare(segments[0].startMinute, 1380);
        compare(segments[1].startMinute, 0);
        compare(segments[1].endMinute, 1440);
        verify(segments[1].continuesBefore);
        verify(!segments[1].continuesAfter);
    }
    function test_agendaShowsMultidayOnceAndSearchRange() {
        const window = openWindow();
        window.calendar.events = window.sampleEvents().concat([window.event({key: "outside", start: new Date(2027, 0, 1), end: new Date(2027, 0, 2)})]);
        window.view.setView("agenda");
        compare(window.view.agendaCalendar.rows.length, 6);
        const search = findChild(window, "calendarSearch");
        search.text = "STUDIO review";
        tryCompare(window.view, "searchQuery", "STUDIO review");
        compare(window.view.agendaCalendar.rows.length, 1);
        compare(window.view.agendaCalendar.rows[0].event.title, "Design review");
        verify(findChild(window, "calendarAgendaRange").text.length > 10);
        search.text = "No matching title";
        tryCompare(window.view, "searchQuery", "No matching title");
        compare(window.view.agendaCalendar.rows.length, 0);
        mouseClick(findChild(window, "calendarClearSearch"));
        compare(window.view.searchQuery, "");
        compare(window.calendar.saveCount, 0);
    }
    function test_timelineKeyboardCreatesDraftOnly() {
        const window = openWindow();
        window.view.setView("day");
        const timeline = window.view.timelineCalendar;
        timeline.selectSlot(0, 585);
        timeline.showSelection();
        keyClick(Qt.Key_Return);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.draft.startTime, "09:45");
        compare(window.view.eventEditor.draft.endTime, "10:45");
        compare(window.calendar.saveCount, 0);
    }
    function test_moveResizeStagesAndPreservesSeconds() {
        const window = openWindow();
        window.view.setView("day");
        const original = window.event({start: new Date(2026, 8, 24, 9, 3, 17), end: new Date(2026, 8, 24, 10, 5, 23)});
        window.view.timelineCalendar.proposeTimed(original, 1, 15, false);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.draft.startDate, "2026-09-25");
        compare(window.view.eventEditor.draft.startTime, "09:18");
        compare(window.view.eventEditor.draft.exactStart.getSeconds(), 17);
        compare(window.view.eventEditor.draft.exactEnd.getSeconds(), 23);
        compare(window.calendar.saveCount, 0);
        verify(window.view.eventEditor.dirty);
        window.view.eventEditor.close();
        window.view.timelineCalendar.proposeTimed(original, 0, 30, true);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.draft.startTime, "09:03");
        compare(window.view.eventEditor.draft.endTime, "10:35");
        compare(window.calendar.saveCount, 0);
    }
    function test_allDayMoveStagesExclusiveDates() {
        const window = openWindow();
        window.view.setView("week");
        window.view.timelineCalendar.proposeAllDay(window.event({allDay: true, startDate: "2026-09-24", endDate: "2026-09-27"}), 2);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.draft.startDate, "2026-09-26");
        compare(window.view.eventEditor.draft.endDate, "2026-09-28");
        compare(window.calendar.saveCount, 0);
    }
    function test_pointerMoveAndResizeRequireSave() {
        const window = openWindow();
        window.view.setView("day");
        window.calendar.events = [window.event()];
        const timeline = window.view.timelineCalendar;
        waitForRendering(timeline);
        wait(0);
        timeline.timelineFlickable.contentY = 8 * 72;
        waitForRendering(timeline);
        const event = visualChild(timeline, "calendarTimedEvent-0-local-one");
        verify(event !== null);
        const position = event.mapToItem(timeline, event.width / 2, 15);
        verify(position.y > 0 && position.y < timeline.height, "Event is visible before dragging: " + position.y);
        mousePress(event, event.width / 2, 15);
        mouseMove(event, event.width / 2, 35, 40);
        mouseMove(event, event.width / 2, 69, 40);
        const handler = findChild(event, "calendarMoveDrag");
        verify(handler !== null);
        verify(handler.active, "Pointer is owned by the move handler");
        verify(handler.translation.y > 0, "Translation before release: " + handler.translation.y);
        mouseRelease(event, event.width / 2, 69);
        tryCompare(window.view.eventEditor, "opened", true);
        verify(window.view.eventEditor.draft.startTime !== "09:00");
        compare(window.calendar.saveCount, 0);
        window.view.eventEditor.close();
        tryCompare(window.view.eventEditor, "visible", false);
        waitForRendering(event);
        mousePress(event, event.width / 2, event.height - 3);
        mouseMove(event, event.width / 2, event.height + 17, 40);
        mouseMove(event, event.width / 2, event.height + 51, 40);
        mouseRelease(event, event.width / 2, event.height + 51);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.draft.startTime, "09:00");
        verify(window.view.eventEditor.draft.endTime !== "10:00");
        compare(window.calendar.saveCount, 0);
    }
    function test_refuseReadOnlyBusyAndDirtyReplacement() {
        const window = openWindow();
        window.view.setView("day");
        window.view.timelineCalendar.proposeTimed(window.event({editable: false}), 1, 0, false);
        verify(!window.view.eventEditor.visible);
        window.calendar.busy = true;
        window.view.stageChange(window.event(), {start: new Date(2026, 8, 25, 9), end: new Date(2026, 8, 25, 10)});
        verify(!window.view.eventEditor.visible);
        window.calendar.busy = false;
        window.view.newEvent();
        window.view.eventEditor.setField("title", "Retain this draft");
        window.view.openEvent(window.event());
        compare(window.view.eventEditor.draft.title, "Retain this draft");
        compare(window.calendar.saveCount, 0);
    }
    function test_dstDayLengthsAndUnsafeMoves() {
        // The focused suite sets TZ=America/New_York; no host time-zone preference is changed.
        if (new Date(2026, 2, 8).getTimezoneOffset() !== 300 || new Date(2026, 2, 9).getTimezoneOffset() !== 240)
            skip("Run the focused calendar-view suite with TZ=America/New_York for DST transitions.");
        compare(new Date(2026, 2, 8).getTimezoneOffset(), 300);
        compare(CalendarLayout.addDays(new Date(2026, 2, 8), 1) - new Date(2026, 2, 8), 23 * 3600000);
        compare(CalendarLayout.addDays(new Date(2026, 10, 1), 1) - new Date(2026, 10, 1), 25 * 3600000);
        compare(CalendarLayout.shiftedWallTime(new Date(2026, 2, 8, 1, 30), 0, 60), null);
        compare(CalendarLayout.shiftedWallTime(new Date(2026, 9, 31, 1, 30), 1, 0), null);
        const window = openWindow();
        window.view.setView("day");
        window.view.timelineCalendar.proposeTimed(window.event({start: new Date(2026, 2, 8, 1, 30), end: new Date(2026, 2, 8, 3)}), 0, 60, false);
        verify(!window.view.eventEditor.visible);
        verify(window.view.timelineCalendar.interactionMessage.length > 0);
    }
    function test_boundedTimelineAndVirtualizedAgenda() {
        const window = openWindow();
        const events = [];
        for (let index = 0; index < 1000; ++index)
            events.push(window.event({key: "event-" + index, uid: String(index), title: "Event " + index}));
        window.calendar.events = events;
        window.view.setView("week");
        verify(window.view.timelineCalendar.overflow);
        verify(window.view.timelineCalendar.timedEvents.length <= 200);
        window.view.setView("agenda");
        compare(window.view.agendaCalendar.rows.length, 1000);
        waitForRendering(window.view.agendaCalendar);
        verify(window.view.agendaCalendar.eventList.contentItem.children.length < 40);
    }
    function test_rangeFilteringPrecedesCapsAndAllDayIsIndependent() {
        const window = openWindow();
        const events = [];
        for (let index = 0; index < 220; ++index)
            events.push(window.event({key: "outside-" + index, start: new Date(2027, 1, 1, 9), end: new Date(2027, 1, 1, 10)}));
        events.push(window.event({key: "inside"}));
        window.calendar.events = events;
        window.view.setView("day");
        compare(window.view.timelineCalendar.timedEvents.length, 1);
        compare(window.view.timelineCalendar.timedEvents[0].event.key, "inside");
        verify(!window.view.timelineCalendar.overflow);
        window.calendar.events = events.map((entry, index) => window.event({key: "timed-" + index})).concat([
            window.event({key: "all", allDay: true, startDate: "2026-09-24", endDate: "2026-09-25"})]);
        compare(window.view.timelineCalendar.allDayEvents.length, 1);
        compare(window.view.timelineCalendar.allDayEvents[0].event.key, "all");
        verify(window.view.timelineCalendar.overflow);
    }
    function test_agendaKeyboardTraversesBeyondInstantiatedRows() {
        const window = openWindow();
        const events = [];
        for (let index = 0; index < 100; ++index)
            events.push(window.event({key: "event-" + index, uid: String(index), title: "Event " + String(index).padStart(3, "0")}));
        window.calendar.events = events;
        window.view.setView("agenda");
        const list = window.view.agendaCalendar.eventList;
        waitForRendering(list);
        list.currentIndex = 0;
        list.forceActiveFocus();
        for (let index = 0; index < 30; ++index)
            keyClick(Qt.Key_Down);
        compare(list.currentIndex, 30);
        verify(list.contentY > 0);
        keyClick(Qt.Key_Return);
        tryCompare(window.view.eventEditor, "opened", true);
        compare(window.view.eventEditor.original.uid, "30");
        compare(window.calendar.saveCount, 0);
    }
    function test_compactRtlGeometryAndSearchErrorRetention() {
        const window = openWindow({width: 480, height: 600});
        window.view.LayoutMirroring.enabled = true;
        window.view.LayoutMirroring.childrenInherit = true;
        window.calendar.events = window.sampleEvents();
        window.view.setView("week");
        waitForRendering(window.view);
        verify(window.view.timelineCalendar.height > 200);
        verify(window.view.timelineCalendar.dayX(0) > window.view.timelineCalendar.dayX(6));
        const newButton = findChild(window, "calendarNewEvent");
        const point = newButton.mapToItem(window.view, 0, 0);
        verify(point.x >= 0 && point.x + newButton.width <= window.width);
        window.calendar.errorMessage = "One calendar could not refresh. Retained data is shown.";
        findChild(window, "calendarSearch").text = "Design";
        tryCompare(window.view, "searchQuery", "Design");
        verify(findChild(window, "calendarStatusText").text.indexOf("Retained") >= 0);
        compare(window.view.agendaCalendar.rows.length, 1);
    }
    function test_compactWeekStartsWithSelectedDayVisible_data() {
        return [{tag: "ltr", mirrored: false}, {tag: "rtl", mirrored: true}];
    }
    function test_compactWeekStartsWithSelectedDayVisible(data) {
        const window = openWindow({width: 480, height: 600});
        window.view.LayoutMirroring.enabled = data.mirrored;
        window.view.LayoutMirroring.childrenInherit = true;
        window.view.setView("week");
        const timeline = window.view.timelineCalendar;
        waitForRendering(timeline);
        const horizontal = findChild(window, "calendarTimelineHorizontal");
        tryVerify(() => timeline.dayX(3) >= horizontal.contentX && timeline.dayX(3) + timeline.dayWidth <= horizontal.contentX + horizontal.width);
        const gutter = findChild(window, "calendarPinnedTimeGutter");
        verify(gutter !== null);
        compare(gutter.x, data.mirrored ? timeline.width - timeline.gutter : 0);
        verify(gutter.x >= 0 && gutter.x + gutter.width <= timeline.width);
        compare(horizontal.width + gutter.width, timeline.width);
        const fixedX = gutter.x;
        horizontal.contentX = horizontal.contentWidth - horizontal.width;
        compare(gutter.x, fixedX);
        verify(findChild(window, "calendarPinnedAllDayHeading").visible);
        timeline.timelineFlickable.contentY = 9 * timeline.hourHeight;
        const hour = visualChild(gutter, "calendarPinnedHour-9");
        verify(hour !== null);
        compare(hour.y, 0);
        const point = hour.mapToItem(timeline, 0, 0);
        verify(point.x >= 0 && point.x + hour.width <= timeline.width);
        verify(point.y >= 0 && point.y + hour.height <= timeline.height);
    }
}
