pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calendard" as CalendarApp

TestCase {
    id: testCase
    name: "CalendarEditor"
    when: windowShown
    width: 1024
    height: 850

    Component {
        id: harness
        ApplicationWindow {
            id: window
            width: 1024
            height: 850
            visible: true
            property alias editor: editor
            property alias calendar: fakeCalendar
            QtObject {
                id: fakeCalendar
                property bool ready: true
                property bool busy: false
                property string errorMessage: ""
                property string systemTimeZone: "UTC"
                property var timeZones: ["UTC", "America/New_York", "Europe/Paris", "Asia/Tokyo"]
                property var calendars: [{sourceId: "local", name: "Personal", local: true, writable: true, online: true}]
                property var savedDraft: ({})
                property var deletedDraft: ({})
                property var proposedTimes: ({})
                property bool rejectSave: false
                signal eventSaved(string uid)
                signal eventDeleted(string uid)
                function clearError() { errorMessage = ""; }
                function saveEvent(draft) {
                    savedDraft = draft;
                    if (rejectSave) { errorMessage = "This event changed elsewhere. Your draft is retained."; return; }
                    busy = true;
                }
                function deleteEvent(draft) { deletedDraft = draft; busy = true; }
                function draftForTimes(event, start, end) { return proposedTimes; }
            }
            CalendarApp.CalendarEventEditor {
                id: editor
                parent: Overlay.overlay
                calendar: fakeCalendar
            }
        }
    }

    function openWindow(properties) {
        const window = createTemporaryObject(harness, testCase, properties || {});
        verify(window !== null);
        waitForRendering(window.contentItem);
        return window;
    }
    function recurrence(fields) {
        return Object.assign({frequency: "weekly", interval: 1, weekdays: [4], end: "count", count: 8, until: "2026-11-12"}, fields || {});
    }
    function event(fields) {
        return Object.assign({sourceId: "local", sourceName: "Personal", key: "event-occurrence", uid: "one", revision: "occurrence-revision",
            title: "Weekly planning", location: "Studio", notes: "Preserve these notes", allDay: false,
            startDate: "2026-09-24", endDate: "2026-09-24", startTime: "09:58", endTime: "10:59",
            eventStartDate: "2026-09-24", eventEndDate: "2026-09-24", eventStartTime: "11:58", eventEndTime: "12:59",
            timeZone: "Europe/Paris", start: new Date("2026-09-24T09:58:10Z"), end: new Date("2026-09-24T10:59:20Z"),
            editable: true, recurrenceEditable: true, recurring: false, recurrenceId: "", recurrence: recurrence({frequency: "none"})}, fields || {});
    }
    function repeatingEvent(fields) {
        const master = event({key: "series", revision: "series-revision", recurring: true, recurrence: recurrence(),
            startDate: "2026-09-03", endDate: "2026-09-03", eventStartDate: "2026-09-03", eventEndDate: "2026-09-03",
            start: new Date("2026-09-03T09:58:10Z"), end: new Date("2026-09-03T10:59:20Z")});
        return event(Object.assign({recurring: true, recurrenceId: "20260924T115810", recurrence: recurrence(), seriesDraft: master}, fields || {}));
    }
    function reveal(window, name) {
        const item = findChild(window, name);
        verify(item !== null, name);
        const scroll = findChild(window, "calendarEventScroll");
        const point = item.mapToItem(scroll.contentItem.contentItem, 0, 0);
        scroll.contentItem.contentY = Math.max(0, Math.min(point.y - 8, scroll.contentItem.contentHeight - scroll.availableHeight));
        waitForRendering(item);
        return item;
    }
    function init() { ShellTheme.previewMode = "dark"; }
    function cleanup() { ShellTheme.previewMode = ""; ShellTime.preferenceProvider = null; }

    function test_eventZoneFieldsAreEditedNotDisplayFields() {
        const window = openWindow();
        window.editor.edit(event());
        compare(window.editor.draft.startTime, "11:58");
        compare(window.editor.draft.endTime, "12:59");
        compare(window.editor.draft.timeZone, "Europe/Paris");
        verify(!window.editor.dirty);
        window.editor.setField("title", "Updated title");
        window.editor.save();
        compare(window.calendar.savedDraft.eventStartTime, "11:58");
        compare(window.calendar.savedDraft.eventEndTime, "12:59");
        compare(window.calendar.savedDraft.timeZone, "Europe/Paris");
        compare(window.calendar.savedDraft.notes, "Preserve these notes");
        compare(window.calendar.savedDraft.key, "event-occurrence");
    }
    function test_sameMinuteSecondsAndZoneChangeValidation() {
        const window = openWindow();
        window.editor.edit(event({eventEndTime: "11:58", endTime: "09:58", end: new Date("2026-09-24T09:58:50Z")}));
        window.editor.setField("title", "Keep seconds");
        verify(window.editor.valid);
        window.editor.setField("timeZone", "UTC");
        verify(!window.editor.valid);
        window.editor.setField("timeZone", "Europe/Paris");
        verify(window.editor.valid);
    }
    function test_createFromTimedSlotCrossesMidnight() {
        const window = openWindow();
        window.editor.createForDate("2026-12-31", 60, 1410, false);
        compare(window.editor.draft.startTime, "23:30");
        compare(window.editor.draft.endTime, "00:30");
        compare(window.editor.draft.endDate, "2027-01-01");
        compare(window.editor.draft.timeZone, "UTC");
        compare(window.editor.draft.recurrence.frequency, "none");
    }
    function test_newAllDayRangeHasExclusiveSavedEnd() {
        const window = openWindow();
        window.editor.createForDate("2026-12-31", 60, 0, true);
        window.editor.setField("title", "New year’s eve");
        window.editor.save();
        compare(window.calendar.savedDraft.eventStartDate, "2026-12-31");
        compare(window.calendar.savedDraft.eventEndDate, "2027-01-01");
    }
    function test_occurrenceAndSeriesHaveDistinctBaselines() {
        const window = openWindow();
        window.editor.edit(repeatingEvent());
        compare(window.editor.draft.editScope, "occurrence");
        verify(!findChild(window, "calendarEventRepeat").enabled);
        window.editor.selectScope("series");
        compare(window.editor.draft.startDate, "2026-09-03");
        verify(!window.editor.dirty);
        verify(findChild(window, "calendarEventRepeat").enabled);
        window.editor.setField("title", "Whole series");
        window.editor.save();
        compare(window.calendar.savedDraft.revision, "series-revision");
        compare(window.calendar.savedDraft.recurrenceId, "20260924T115810");
        compare(window.calendar.savedDraft.key, "event-occurrence");
        compare(window.calendar.savedDraft.editScope, "series");
        compare(window.calendar.savedDraft.eventStartDate, "2026-09-03");
    }
    function test_dirtyScopeSwitchRequiresExplicitDiscard() {
        const window = openWindow();
        window.editor.edit(repeatingEvent());
        window.editor.setField("notes", "Unsaved occurrence note");
        window.editor.selectScope("series");
        const dialog = findChild(window, "calendarEventScopeDialog");
        tryCompare(dialog, "opened", true);
        dialog.reject();
        compare(window.editor.draft.editScope, "occurrence");
        compare(window.editor.draft.notes, "Unsaved occurrence note");
        window.editor.selectScope("series");
        tryCompare(dialog, "opened", true);
        waitForRendering(dialog.standardButton(Dialog.Discard));
        mouseClick(dialog.standardButton(Dialog.Discard));
        compare(window.editor.draft.editScope, "series");
        compare(window.editor.draft.notes, "Preserve these notes");
        verify(!window.editor.dirty);
    }
    function test_readOnlySeriesCanReturnToEditableOccurrence() {
        const window = openWindow();
        const original = repeatingEvent();
        original.seriesDraft.editable = false;
        original.seriesDraft.readOnlyReason = "The master cannot be edited.";
        window.editor.edit(original);
        window.editor.selectScope("series");
        verify(window.editor.readOnly);
        verify(!findChild(window, "calendarEventSave").visible);
        verify(findChild(window, "calendarEventScope").enabled);
        window.editor.selectScope("occurrence");
        verify(!window.editor.readOnly);
        verify(findChild(window, "calendarEventSave").visible);
    }
    function test_seriesExceptionsKeepScheduleAndAllowMetadata() {
        const window = openWindow();
        const original = repeatingEvent();
        original.seriesDraft.hasExceptions = true;
        window.editor.edit(original);
        window.editor.selectScope("series");
        verify(!findChild(window, "calendarEventStartDate").enabled);
        verify(!findChild(window, "calendarEventAllDay").enabled);
        verify(!findChild(window, "calendarEventTimeZone").enabled);
        verify(!findChild(window, "calendarEventRepeat").enabled);
        verify(findChild(window, "calendarEventTitle").enabled);
        window.editor.setField("title", "Change metadata without altering exceptions");
        window.editor.save();
        compare(window.calendar.savedDraft.eventStartDate, "2026-09-03");
        compare(window.calendar.savedDraft.recurrence.frequency, "weekly");
    }
    function test_recurrenceChoicesAndValidation() {
        const window = openWindow();
        window.editor.createForDate("2026-09-24", 60);
        window.editor.setField("title", "Regular event");
        window.editor.setRepeatField("frequency", "weekly");
        compare(window.editor.draft.recurrence.weekdays, [4]);
        window.editor.setRepeatDay(4, false);
        verify(!window.editor.valid);
        window.editor.setRepeatDay(1, true);
        window.editor.setRepeatDay(5, true);
        window.editor.setRepeatField("interval", 2);
        window.editor.setRepeatField("end", "until");
        window.editor.setRepeatField("until", "2026-09-23");
        verify(!window.editor.valid);
        window.editor.setRepeatField("until", "2026-12-31");
        verify(window.editor.valid);
        window.editor.save();
        compare(window.calendar.savedDraft.recurrence.frequency, "weekly");
        compare(window.calendar.savedDraft.recurrence.weekdays, [1, 5]);
        compare(window.calendar.savedDraft.recurrence.interval, 2);
    }
    function test_readOnlyCustomPatternHasNoMutationControls() {
        const window = openWindow();
        window.editor.edit(repeatingEvent({editable: false, recurrenceEditable: false,
            readOnlyReason: "This custom recurrence cannot be safely edited.", recurrence: recurrence({frequency: "custom"})}));
        compare(findChild(window, "calendarEventRepeat").displayText, "Custom repeat pattern");
        verify(!findChild(window, "calendarEventSave").visible);
        verify(!findChild(window, "calendarEventDelete").visible);
        verify(!findChild(window, "calendarEventTimeZone").enabled);
        window.editor.save();
        compare(Object.keys(window.calendar.savedDraft).length, 0);
    }
    function test_searchZoneRetainsSelectionUntilChosen() {
        const window = openWindow();
        window.editor.edit(event());
        const search = reveal(window, "calendarEventTimeZoneSearch");
        search.text = "Tokyo";
        compare(window.editor.zoneChoices, ["Asia/Tokyo"]);
        compare(window.editor.draft.timeZone, "Europe/Paris");
        verify(!window.editor.dirty);
        search.text = "New York";
        compare(window.editor.zoneChoices, ["America/New_York"]);
        search.text = "No such zone";
        compare(window.editor.zoneChoices.length, 0);
        compare(window.editor.draft.timeZone, "Europe/Paris");
    }
    function test_dragIsStagedWithExactTimesAndExplicitSave() {
        const window = openWindow();
        window.calendar.proposedTimes = event({eventStartTime: "12:13", eventEndTime: "13:14",
            exactStart: new Date("2026-09-24T10:13:10Z"), exactEnd: new Date("2026-09-24T11:14:20Z")});
        verify(window.editor.stageEventChanges(event(), {start: new Date("2026-09-24T10:13:10Z"), end: new Date("2026-09-24T11:14:20Z")}));
        compare(window.editor.draft.startTime, "12:13");
        verify(window.editor.dirty);
        verify(window.editor.stagedMessage.length > 0);
        compare(Object.keys(window.calendar.savedDraft).length, 0);
        window.editor.save();
        compare(window.calendar.savedDraft.exactStart.getTime(), new Date("2026-09-24T10:13:10Z").getTime());
    }
    function test_sameMinutePreciseDragRemainsSaveable() {
        const window = openWindow();
        window.calendar.proposedTimes = event({eventStartTime: "12:13", eventEndTime: "12:13",
            exactStart: new Date("2026-09-24T10:13:10Z"), exactEnd: new Date("2026-09-24T10:13:50Z")});
        verify(window.editor.stageEventChanges(event(), {start: new Date("2026-09-24T10:13:10Z"), end: new Date("2026-09-24T10:13:50Z")}));
        verify(window.editor.valid);
        window.editor.setField("startTime", "12:14");
        verify(!window.editor.valid);
        window.editor.setField("startTime", "12:13");
        verify(window.editor.valid);
        window.editor.setField("timeZone", "UTC");
        verify(!window.editor.valid);
    }
    function test_allDayDragKeepsInclusiveEditorAndExclusiveStore() {
        const window = openWindow();
        const original = event({allDay: true, startDate: "2026-09-24", endDate: "2026-09-26",
            eventStartDate: "2026-09-24", eventEndDate: "2026-09-26"});
        verify(window.editor.stageEventChanges(original, {startDate: "2026-09-25", endDate: "2026-09-27"}));
        compare(window.editor.draft.endDate, "2026-09-26");
        window.editor.save();
        compare(window.calendar.savedDraft.eventEndDate, "2026-09-27");
    }
    function test_failedSaveRetainsRepeatZoneAndDraft() {
        const window = openWindow();
        window.editor.edit(repeatingEvent());
        window.editor.selectScope("series");
        window.editor.setRepeatField("interval", 3);
        window.editor.setField("timeZone", "Asia/Tokyo");
        window.calendar.rejectSave = true;
        window.editor.save();
        verify(window.editor.visible);
        verify(!window.editor.awaitingSave);
        compare(window.editor.draft.recurrence.interval, 3);
        compare(window.editor.draft.timeZone, "Asia/Tokyo");
        verify(findChild(window, "calendarEventError").visible);
    }
    function test_deleteSeriesUsesExplicitScopeAndMasterRevision() {
        const window = openWindow();
        window.editor.edit(repeatingEvent());
        tryCompare(window.editor, "opened", true);
        mouseClick(findChild(window, "calendarEventDelete"));
        const dialog = findChild(window, "calendarDeleteDialog");
        tryCompare(dialog, "opened", true);
        window.editor.deleteScope = "series";
        waitForRendering(dialog.standardButton(Dialog.Yes));
        mouseClick(dialog.standardButton(Dialog.Yes));
        compare(window.calendar.deletedDraft.editScope, "series");
        compare(window.calendar.deletedDraft.revision, "series-revision");
        compare(window.calendar.deletedDraft.key, "event-occurrence");
        verify(window.editor.awaitingDelete);
        window.calendar.busy = false;
        window.calendar.eventDeleted("one");
        tryCompare(window.editor, "visible", false);
    }
    function test_dirtyDraftCannotBeReplacedByAnotherAction() {
        const window = openWindow();
        window.editor.edit(event());
        window.editor.setField("notes", "Retain me");
        verify(!window.editor.createForDate("2026-10-01", 60));
        verify(!window.editor.edit(event({uid: "other"})));
        verify(!window.editor.stageEventChanges(event(), {start: new Date(), end: new Date()}));
        compare(window.editor.draft.notes, "Retain me");
    }
    function test_compactRtlHasReachableRepeatControlsAndActions() {
        const window = openWindow({width: 680, height: 520});
        window.editor.mirroredLayout = true;
        window.editor.edit(repeatingEvent());
        window.editor.selectScope("series");
        const until = reveal(window, "calendarEventRepeatEnd");
        verify(until.width <= window.editor.availableWidth);
        const scroll = findChild(window, "calendarEventScroll");
        verify(scroll.contentItem.contentWidth <= scroll.availableWidth + 1);
        const save = findChild(window, "calendarEventSave");
        const position = save.mapToItem(window.contentItem, 0, 0);
        verify(position.x >= 0 && position.x + save.width <= window.width);
        verify(position.y >= 0 && position.y + save.height <= window.height);
    }
    function test_keyboardSaveAndEscapePreserveUnsavedGuard() {
        const window = openWindow();
        window.editor.createForDate("2026-09-24", 60);
        tryCompare(window.editor, "opened", true);
        window.editor.setField("title", "Keyboard event");
        findChild(window, "calendarEventTitle").forceActiveFocus();
        keyClick(Qt.Key_Escape);
        const discard = findChild(window, "calendarDiscardDialog");
        tryCompare(discard, "opened", true);
        discard.reject();
        tryCompare(discard, "visible", false);
        findChild(window, "calendarEventTitle").forceActiveFocus();
        keyClick(Qt.Key_Return, Qt.ControlModifier);
        compare(window.calendar.savedDraft.title, "Keyboard event");
    }
}
