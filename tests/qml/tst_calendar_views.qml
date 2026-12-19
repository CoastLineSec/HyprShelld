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
    function test_mailReviewWaitsForDraftAndCalendarThenSavesOnlyOnRequest() {
        const window = openWindow();
        const view = window.view;
        const calendar = window.calendar;
        const editor = view.eventEditor;
        view.newEvent();
        tryCompare(editor, "opened", true);
        editor.setField("title", "Keep this draft");
        const message = window.mailEvent({startDate: "2026-09-25", endDate: "2026-09-25",
            startTime: "00:30", endTime: "01:30", timeZone: "UTC", estimatedEnd: true,
            conflictCount: -1, mailRevision: "1700000000000"});
        view.requestedMailEvent = message;
        waitForRendering(view);
        compare(calendar.reviewCount, 0);
        compare(editor.draft.title, "Keep this draft");
        verify(editor.dirty);
        calendar.busy = true;
        editor.close();
        tryCompare(editor, "visible", false);
        window.preferences.available = false;
        calendar.busy = false;
        waitForRendering(view);
        compare(calendar.reviewCount, 0);
        window.preferences.available = true;
        tryCompare(calendar, "reviewCount", 1);
        compare(calendar.pendingReview.mailKey, message.mailKey);
        calendar.finishMailReview();
        tryCompare(editor, "opened", true);
        verify(!view.requestedMailEvent.mailKey);
        compare(view.viewMode, "day");
        compare(view.selectedDate, message.displayDate);
        compare(editor.draft.title, message.title);
        compare(editor.draft.location, message.location);
        compare(editor.draft.sourceId, "local");
        compare(editor.draft.startDate, message.startDate);
        compare(editor.draft.startTime, "00:30");
        compare(editor.draft.endTime, "01:30");
        compare(editor.draft.timeZone, "UTC");
        verify(editor.stagedMessage.includes("estimated"));
        verify(findChild(window, "calendarMailConflict").text.includes("check every calendar"));
        verify(!findChild(window, "calendarOriginalEmail").visible);
        verify(!editor.dirty && editor.valid);
        compare(calendar.saveCount, 0);
        editor.setField("title", "Dinner with friends");
        editor.save();
        compare(calendar.saveCount, 1);
        compare(calendar.savedDraft.title, "Dinner with friends");
        compare(calendar.savedDraft.mailKey, message.mailKey);
        compare(calendar.savedDraft.invitationUid, message.invitationUid);
        compare(calendar.savedDraft.mailRevision, message.mailRevision);
        compare(calendar.savedDraft.uid, "");
        calendar.eventSaved("personal-copy");
        calendar.busy = false;
        tryCompare(editor, "visible", false);
        compare(calendar.reviewCount, 1);
    }
    function test_mailReviewExistingEventKeepsSavedDetails() {
        const window = openWindow();
        const editor = window.view.eventEditor;
        window.view.requestedMailEvent = window.mailEvent();
        tryCompare(window.calendar, "reviewCount", 1);
        const existing = window.event({title: "My edited appointment", editable: false});
        window.calendar.finishMailReview(existing);
        tryCompare(editor, "opened", true);
        compare(editor.original.uid, existing.uid);
        compare(editor.draft.title, existing.title);
        verify(editor.readOnly);
        verify(editor.stagedMessage.includes("already"));
        editor.save();
        compare(window.calendar.saveCount, 0);
    }
    function test_mailUpdateStagesAndPreservesPersonalDetails() {
        const window = openWindow();
        const calendar = window.calendar;
        const editor = window.view.eventEditor;
        const change = window.mailEvent({action: "update", sequence: 4, mailRevision: "1700000000000",
            startDate: "2026-09-25", endDate: "2026-09-25", displayDate: "2026-09-25",
            location: "<b>New room</b>", conflictCount: 2});
        const saved = window.event({uid: "hs-mail-" + change.mailKey, location: "Old room"});
        window.view.requestedMailEvent = change;
        tryCompare(calendar, "reviewCount", 1);
        calendar.finishMailReview(saved);
        tryCompare(editor, "opened", true);
        compare(window.view.selectedDate, change.displayDate);
        compare(editor.draft.title, saved.title);
        compare(editor.draft.notes, saved.notes);
        compare(editor.draft.location, change.location);
        compare(editor.draft.startTime, change.startTime);
        verify(editor.dirty && editor.valid);
        const proposed = findChild(window, "calendarMailProposed");
        compare(proposed.textFormat, Text.PlainText);
        verify(proposed.text.includes(change.location));
        verify(findChild(window, "calendarMailPrevious").text.includes(saved.location));
        const conflict = findChild(window, "calendarMailConflict");
        verify(conflict.visible && conflict.text.includes("2 other events"));
        editor.setField("startTime", "18:15");
        verify(!conflict.text.includes("2 other events"));
        verify(!findChild(window, "calendarEventDelete").visible);
        compare(calendar.saveCount, 0);
        const link = findChild(window, "calendarOriginalEmail");
        verify(link.visible && link.enabled);
        link.click();
        compare(calendar.originalRequested, saved.uid);
        compare(editor.draft.startTime, "18:15");
        editor.save();
        compare(calendar.saveCount, 1);
        compare(calendar.savedDraft.uid, saved.uid);
        compare(calendar.savedDraft.revision, saved.revision);
        compare(calendar.savedDraft.mailChange, change);
        compare(calendar.savedDraft.startTime, "18:15");
        verify(!calendar.savedDraft.mailKey);
    }
    function test_mailUpdateWithoutLocationAndUnrelatedEditor() {
        const window = openWindow();
        const editor = window.view.eventEditor;
        const change = window.mailEvent({action: "update", sequence: 2, location: "",
            estimatedEnd: true, durationPreserved: true, conflictCount: 1});
        window.view.requestedMailEvent = change;
        tryCompare(window.calendar, "reviewCount", 1);
        const saved = window.event({uid: "hs-mail-" + change.mailKey});
        window.calendar.finishMailReview(saved);
        tryCompare(editor, "opened", true);
        compare(editor.draft.location, saved.location);
        verify(editor.stagedMessage.includes("saved duration"));
        verify(editor.conflictMessage.includes("one other event"));
        editor.close();
        tryCompare(editor, "visible", false);
        editor.edit(window.event({uid: "hs-mail-a"}));
        tryCompare(editor, "opened", true);
        verify(!findChild(window, "calendarOriginalEmail").visible);
        verify(!findChild(window, "calendarMailConflict").visible);
        editor.setField("title", "Another event");
        editor.save();
        verify(!window.calendar.savedDraft.mailChange);
    }
    function test_mailCancellationRequiresSeparateConfirmation() {
        const window = openWindow();
        const editor = window.view.eventEditor;
        const calendar = window.calendar;
        const change = {mailKey: "a".repeat(64), action: "cancel", sequence: 3, invitationUid: "meeting@example.invalid"};
        const saved = window.event({uid: "hs-mail-" + change.mailKey});
        window.view.requestedMailEvent = change;
        tryCompare(calendar, "reviewCount", 1);
        calendar.finishMailReview(saved);
        tryCompare(editor, "opened", true);
        verify(!editor.editable && !editor.dirty && !findChild(window, "calendarEventSave").visible);
        const remove = findChild(window, "calendarEventDelete");
        verify(remove.visible && remove.enabled);
        editor.save();
        compare(calendar.saveCount, 0);
        remove.click();
        const confirm = findChild(window, "calendarDeleteDialog");
        tryCompare(confirm, "opened", true);
        confirm.reject();
        tryCompare(confirm, "visible", false);
        compare(calendar.deletedEvent, null);
        remove.click();
        tryCompare(confirm, "opened", true);
        confirm.accept();
        verify(calendar.deletedEvent !== null);
        compare(calendar.deletedEvent.mailChange, change);
        compare(calendar.deletedEvent.revision, saved.revision);
        compare(calendar.deletedEvent.uid, saved.uid);
        verify(!calendar.deletedEvent.mailKey);
    }
    function test_mailDestination_data() {
        return [{tag: "writable", online: true, writable: true, expected: "shared"},
            {tag: "offline", online: false, writable: true, expected: ""},
            {tag: "read-only", online: true, writable: false, expected: ""},
            {tag: "removed", online: true, writable: true, missing: true, expected: ""}];
    }
    function test_mailDestination(data) {
        const window = openWindow();
        const calendar = window.calendar;
        const editor = window.view.eventEditor;
        window.preferences.mailDestination = "shared";
        const local = calendar.calendars[0];
        calendar.calendars = data.missing ? [local] : [local, Object.assign({}, local, {
            sourceId: "shared", local: false, name: "Family", accountName: "Example", accountId: "example",
            writable: data.writable, online: data.online, status: data.online ? "online" : "offline"})];
        window.view.requestedMailEvent = window.mailEvent({});
        tryCompare(calendar, "reviewCount", 1);
        calendar.finishMailReview();
        tryCompare(editor, "opened", true);
        compare(editor.draft.sourceId, data.expected);
        compare(editor.canSave, data.expected !== "");
        compare(calendar.saveCount, 0);
    }
    function test_mailReviewAllDayAndExplicitRemoteDestination() {
        const window = openWindow();
        const calendar = window.calendar;
        const editor = window.view.eventEditor;
        calendar.calendars = [Object.assign({}, calendar.calendars[0], {local: false, sourceId: "shared",
            name: "Family", accountName: "Example", accountId: "example", status: "online"})];
        window.view.requestedMailEvent = window.mailEvent({allDay: true, endDate: "2026-09-26"});
        tryCompare(calendar, "reviewCount", 1);
        calendar.finishMailReview();
        tryCompare(editor, "opened", true);
        compare(editor.draft.endDate, "2026-09-26");
        compare(editor.draft.sourceId, "");
        editor.save();
        compare(calendar.saveCount, 0);
        editor.setField("sourceId", "shared");
        editor.save();
        compare(calendar.saveCount, 1);
        compare(calendar.savedDraft.sourceId, "shared");
        compare(calendar.savedDraft.endDate, "2026-09-27");
    }
    function test_mailReviewRechecksAfterModalAndReleasesFailedRequest() {
        const window = openWindow();
        const view = window.view;
        const calendar = window.calendar;
        view.lifecycleBlocked = true;
        view.requestedMailEvent = window.mailEvent();
        waitForRendering(view);
        compare(calendar.reviewCount, 0);
        view.lifecycleBlocked = false;
        tryCompare(calendar, "reviewCount", 1);
        view.preferencesEditor.showPreferences();
        tryCompare(view.preferencesEditor, "opened", true);
        calendar.finishMailReview();
        verify(!view.editorOpen && !!view.requestedMailEvent.mailKey);
        view.preferencesEditor.close();
        tryCompare(calendar, "reviewCount", 2);
        calendar.finishMailReview({}, "Could not check your calendars.");
        verify(!view.requestedMailEvent.mailKey);
        verify(!view.editorOpen);
        compare(findChild(window, "calendarStatusText").text, calendar.errorMessage);
        compare(calendar.saveCount, 0);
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
        mouseClick(findChild(window, "calendarSearchClear"));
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
    function test_searchDayLeavesResults() {
        const window = openWindow();
        window.calendar.events = window.sampleEvents();
        const view = window.view;
        const search = findChild(window, "calendarSearch");
        search.text = "Friday";
        tryCompare(view, "searchQuery", "Friday");
        const heading = visualChild(view, "calendarAgendaDay-2026-09-25");
        verify(heading && heading.visible);
        mouseClick(heading);
        tryCompare(view, "viewMode", "day");
        compare(view.selectedDate, "2026-09-25");
        compare(search.text, "");
        compare(view.searchQuery, "");
        verify(view.timelineCalendar.visible);
    }

    function test_sameWeekSelectsDraftDate() {
        const window = openWindow();
        const view = window.view;
        view.setView("week");
        const timeline = view.timelineCalendar;
        waitForRendering(timeline);
        mouseClick(visualChild(timeline, "calendarTimelineDay-2026-09-25"));
        compare(view.selectedDate, "2026-09-25");
        compare(timeline.selectedDay, 4);
        timeline.timelineFlickable.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryCompare(view.eventEditor, "opened", true);
        compare(view.eventEditor.draft.startDate, "2026-09-25");
    }

    function test_invalidDatesAndLastSupportedRange() {
        const window = openWindow();
        const view = window.view;
        for (const key of ["2026-02-29", "2026-11-31", "not-a-day", "1899-12-31", "10000-01-01"]) {
            view.selectDay(key);
            compare(view.selectedDate, "2026-09-24");
        }
        view.selectDay("9999-12-31");
        for (const mode of ["month", "week", "agenda", "day"]) {
            view.setView(mode);
            compare(view.rangeEnd.getFullYear(), 10000);
            compare(view.rangeEnd.getMonth(), 0);
            compare(view.rangeEnd.getDate(), 1);
            verify(view.rangeDays > 0);
        }
        compare(CalendarLayout.eventsInRange([{allDay: true, startDate: "9999-12-29", endDate: "9999-12-31"}],
            new Date(9999, 11, 28), 4).length, 1);
    }

    function test_monthOverflowFitsCell() {
        const window = openWindow();
        window.calendar.events = window.sampleEvents();
        const cell = visualChild(window.view.monthCalendar, "calendarDay-2026-09-24");
        waitForRendering(cell);
        const more = visualChild(cell, "calendarOverflow-2026-09-24");
        verify(more && more.visible);
        compare(more.text, "+" + (cell.dayEvents.length - cell.chipLimit));
        verify(more.mapToItem(cell, 0, more.height).y <= cell.height);
    }

    function test_denseWeekCanReachAllEvents() {
        const window = openWindow({width: 480, height: 620});
        const events = [];
        for (let i = 0; i < 64; ++i)
            events.push(window.event({key: "parallel-" + i, uid: String(i), title: "Parallel " + i}));
        window.view.setView("week");
        window.calendar.events = events;
        const timeline = window.view.timelineCalendar;
        waitForRendering(timeline);
        verify(timeline.overflow);
        timeline.overflowRequested();
        compare(window.view.agendaCalendar.rows.length, 64);
    }

    function test_navigateWithoutLosingDraft() {
        const window = openWindow();
        const view = window.view;
        view.newEvent();
        tryCompare(view.eventEditor, "opened", true);
        view.eventEditor.setField("title", "Unsaved");
        const draft = JSON.stringify(view.eventEditor.draft);
        const reads = window.calendar.refreshCount;
        for (let i = 0; i < 300; ++i)
            view.requestedDate = CalendarLayout.dateKey(CalendarLayout.addDays(new Date(2026, 0, 1), i));
        compare(window.calendar.refreshCount, reads);
        compare(window.calendar.saveCount, 0);
        compare(JSON.stringify(view.eventEditor.draft), draft);
        view.eventEditor.close();
        tryCompare(view, "selectedDate", "2026-10-27");
        tryCompare(view, "viewMode", "day");
        tryVerify(() => window.calendar.refreshCount > reads);
        compare(window.calendar.refreshCount, reads + 1);
    }

    Component {
        id: styledCalendar
        CalendarViewsHarness {
            id: window
            property bool contrast: false
            property string controlStyle: "simple"
            property string appearanceMode: "dark"
            property string appearanceAutomationSource: "desktop"
            property string scheduledAppearanceMode: ""
            property bool available: false
            Binding { target: ShellTheme; property: "appearanceProvider"; value: window }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
            Binding { target: ControlMetrics; property: "contrastPreference"; value: window.contrast ? Qt.HighContrast : 0 }
        }
    }
    function test_liveStyleNavigation() {
        const window = createTemporaryObject(styledCalendar, testCase);
        const view = window.view;
        const tabs = findChild(window, "calendarViewTabs");
        const picker = findChild(window, "calendarViewSelector");
        const search = findChild(window, "calendarSearch");
        window.calendar.events = window.sampleEvents();
        waitForRendering(view);
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            window.controlStyle = style;
            compare(ShellTheme.controlStyle, style);
            for (const mode of ["agenda", "week", "day", "month"]) {
                const tab = visualChild(view, "calendarMode-" + mode);
                verify(tab && tab.visible);
                mouseClick(tab);
                compare(view.viewMode, mode);
                verify(tab.checked);
            }
            view.setView("week");
            compare(tabs.currentIndex, 1);
            window.width = 480;
            tryVerify(() => !tabs.visible && picker.visible && search.visible);
            compare(picker.currentIndex, 1);
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.text = "review";
            tryCompare(view, "searchQuery", "review");
            window.width = 1160;
            tryVerify(() => tabs.visible && !picker.visible);
            compare(search.text, "review");
            compare(view.agendaCalendar.rows.length, 1);
            window.contrast = true;
            compare(ControlMetrics.focusWidth, 3);
            window.appearanceMode = "light";
            compare(view.selectedDate, "2026-09-24");
            search.forceActiveFocus();
            keyClick(Qt.Key_Escape);
            compare(view.searchQuery, "");
            verify(view.timelineCalendar.visible);
            window.appearanceMode = "dark";
            window.contrast = false;
        }
        compare(window.calendar.saveCount, 0);
    }

    function test_rapidViewReplacements() {
        const window = openWindow();
        const view = window.view;
        const reads = window.calendar.refreshCount;
        window.calendar.busy = true;
        for (let index = 0; index < 100; ++index) {
            view.setView(["week", "day", "agenda", "month"][index % 4]);
            view.selectDay(CalendarLayout.dateKey(CalendarLayout.addDays(new Date(2024, 1, 28), index * 5)));
        }
        window.calendar.busy = false;
        view.newEventAt("2024-02-30", 540, false);
        verify(!view.eventEditor.visible);
        tryCompare(window.calendar, "refreshCount", reads + 1);
        compare(CalendarLayout.dateKey(window.calendar.rangeStart), CalendarLayout.dateKey(view.monthCalendar.firstCell));
        compare(window.calendar.saveCount, 0);
    }
}
