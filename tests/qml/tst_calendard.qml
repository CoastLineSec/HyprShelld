pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calendard" as CalendarApp

TestCase {
    id: testCase
    name: "Calendard"
    when: windowShown
    width: 1160; height: 850

    Component {
        id: harness
        ApplicationWindow {
            id: window
            width: 1160; height: 850; visible: true
            property alias view: view
            property alias calendar: fakeCalendar
            property alias preferences: fakePreferences
            color: ShellTheme.canvas
            palette: ShellPalette {}
            QtObject {
                id: fakeCalendar
                property bool ready: true
                property bool busy: false
                property string errorMessage: ""
                property string notice: ""
                property string systemTimeZone: "UTC"
                property var timeZones: ["UTC", "America/New_York", "Europe/London"]
                property var calendars: [{sourceId: "local", name: "Personal", accountId: "", accountName: "",
                    color: "#91a4ff", local: true, available: true, readOnly: false, online: true, writable: true, status: "local", error: ""}]
                property var events: []
                property var savedDraft: ({})
                property string deletedUid: ""
                property string deletedRevision: ""
                property string deletedSource: ""
                property bool rejectMutation: false
                property int refreshCount: 0
                property int initializeCount: 0
                property var rangeStart: null
                property var rangeEnd: null
                signal eventSaved(string uid)
                signal eventDeleted(string uid)
                signal mailEventReviewed(var draft, var existing)
                function clearError() { errorMessage = ""; }
                function initialize() { initializeCount += 1; }
                function refreshRange(start, end) { refreshCount += 1; rangeStart = start; rangeEnd = end; }
                function saveEvent(draft) {
                    if (rejectMutation) { errorMessage = "Source changed before saving."; return; }
                    savedDraft = draft; busy = true;
                }
                function deleteEvent(source, uid, revision) {
                    if (rejectMutation) { errorMessage = "Source changed before deleting."; return; }
                    deletedSource = source; deletedUid = uid; deletedRevision = revision; busy = true;
                }
            }
            QtObject {
                id: fakePreferences
                property bool available: true
                property bool busy: false
                property string errorMessage: ""
                property string weekStart: "follow-region"
                property int defaultDurationMinutes: 60
                property string defaultView: "month"
                property var lastSave: ({})
                property int timeSettingsOpened: 0
                property int accountSettingsOpened: 0
                signal saved()
                signal saveFailed()
                function save(week, duration, view) { lastSave = {week: week, duration: duration, view: view}; busy = true; }
                function openTimeSettings() { timeSettingsOpened += 1; }
                function openAccountsSettings() { accountSettingsOpened += 1; }
            }
            CalendarApp.CalendarView {
                id: view
                anchors.fill: parent
                calendar: fakeCalendar
                preferences: fakePreferences
                currentDate: new Date(2026, 8, 24, 12)
            }
        }
    }

    function openWindow(properties) {
        const window = createTemporaryObject(harness, testCase, properties || {});
        verify(window !== null);
        waitForRendering(window.view);
        window.view.selectDay("2026-09-24");
        return window;
    }
    function event(fields) {
        return Object.assign({sourceId: "local", sourceName: "Personal", color: "#91a4ff", key: "local-one", uid: "one", revision: "rev-1", title: "A planning session", location: "Studio",
            notes: "Keep these exact notes\nIncluding the second line.", allDay: false, startDate: "2026-09-24", endDate: "2026-09-24",
            startTime: "09:58", endTime: "10:59", start: new Date(2026, 8, 24, 9, 58), end: new Date(2026, 8, 24, 10, 59), editable: true}, fields || {});
    }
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
    function init() { ShellTheme.previewMode = "dark"; }
    function cleanup() { ShellTheme.previewMode = ""; ShellTime.preferenceProvider = null; }

    function test_monthNavigationAndRange() {
        const window = openWindow();
        window.view.selectDay("2026-12-31");
        window.view.moveMonth(1);
        compare(window.view.selectedDate, "2027-01-01");
        window.view.moveMonth(-1);
        compare(window.view.selectedDate, "2026-12-01");
        window.view.today();
        compare(window.view.selectedDate, "2026-09-24");
        window.preferences.weekStart = "monday";
        window.view.refresh();
        compare(window.calendar.rangeStart.getDay(), 1);
        compare(window.calendar.rangeEnd.getTime() - window.calendar.rangeStart.getTime(), 42 * 86400000);
        window.preferences.weekStart = "sunday";
        window.view.refresh();
        compare(window.calendar.rangeStart.getDay(), 0);
    }
    function test_calendarChipUsesTypedSourceColor() {
        const window = openWindow();
        window.calendar.events = [event({color: "#4cd6f0"})];
        const day = visualChild(window.view.monthCalendar, "calendarDay-2026-09-24");
        tryVerify(() => visualChild(day, "calendarChip-local-one") !== null);
        const chip = visualChild(day, "calendarChip-local-one");
        compare(chip.sourceColor, Qt.color("#4cd6f0"));
        compare(chip.color, ShellTheme.overlay(Qt.color("#4cd6f0"), 0.12, ShellTheme.card));
        verify(chip.color.g > 0);
    }
    function test_visibilityDoesNotMutateCalendar() {
        const window = openWindow();
        window.calendar.events = [event()];
        const source = visualChild(window.view, "calendarSourceIndicator-local");
        verify(source.checked);
        compare(window.view.dayEvents.length, 1);
        source.click();
        compare(window.view.dayEvents.length, 0);
        compare(window.calendar.events.length, 1);
        source.click();
        compare(window.view.dayEvents.length, 1);
    }
    function test_leapYearAndOutOfMonthDay() {
        const window = openWindow();
        window.preferences.weekStart = "monday";
        window.view.selectDay("2024-02-29");
        compare(window.view.monthCalendar.month.getMonth(), 1);
        compare(window.view.monthCalendar.dateKey(window.view.monthCalendar.firstCell), "2024-01-29");
        tryVerify(() => visualChild(window.view.monthCalendar, "calendarDay-2024-02-29") !== null);
        const nextMonth = visualChild(window.view.monthCalendar, "calendarDay-2024-03-01");
        mouseClick(nextMonth);
        compare(window.view.selectedDate, "2024-03-01");
        compare(window.view.displayedMonth.getMonth(), 2);
    }
    function test_supportedDateBoundary() {
        const window = openWindow();
        window.preferences.weekStart = "sunday";
        window.view.selectDay("1900-01-01");
        window.view.refresh();
        compare(window.calendar.rangeStart.getFullYear(), 1900);
        compare(window.calendar.rangeStart.getMonth(), 0);
        compare(window.calendar.rangeStart.getDate(), 1);
        window.view.moveMonth(-1);
        compare(window.view.selectedDate, "1900-01-01");
        window.view.newEvent();
        compare(findChild(window, "calendarEventStartDateYear").from, 1900);
    }
    function test_allDayExclusiveEndAndMidnightBoundary() {
        const window = openWindow();
        window.calendar.events = [event({uid: "all", allDay: true, startDate: "2026-09-24", endDate: "2026-09-26"}),
            event({uid: "midnight", start: new Date(2026, 8, 23, 23), end: new Date(2026, 8, 24, 0)})];
        compare(window.view.dayEvents.length, 1);
        window.view.selectDay("2026-09-25");
        compare(window.view.dayEvents.length, 1);
        window.view.selectDay("2026-09-26");
        compare(window.view.dayEvents.length, 0);
        window.view.eventEditor.edit(window.calendar.events[0]);
        compare(window.view.eventEditor.draft.endDate, "2026-09-25");
        window.view.eventEditor.setField("title", "Changed");
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.endDate, "2026-09-26");
        compare(window.calendar.savedDraft.uid, "all");
    }
    function test_titleOnlyEditPreservesExactTimesAndNotes() {
        const window = openWindow();
        const original = event();
        window.view.eventEditor.edit(original);
        compare(window.view.unsavedChanges, false);
        window.view.eventEditor.setField("title", "Edited title");
        compare(window.view.unsavedChanges, true);
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.startTime, "09:58");
        compare(window.calendar.savedDraft.endTime, "10:59");
        compare(window.calendar.savedDraft.notes, original.notes);
        compare(window.calendar.savedDraft.location, original.location);
        compare(window.calendar.savedDraft.revision, "rev-1");
        compare(window.calendar.savedDraft.key, "local-one");
        verify(window.view.eventEditor.visible);
        window.calendar.busy = false;
        window.calendar.eventSaved("one");
        tryCompare(window.view.eventEditor, "visible", false);
    }
    function test_failedSaveRetainsEditorAndRetry() {
        const window = openWindow();
        window.view.newEvent();
        window.view.eventEditor.setField("title", "Do not lose this");
        window.view.eventEditor.save();
        window.calendar.busy = false;
        window.calendar.errorMessage = "Could not save the event. Retry.";
        verify(window.view.eventEditor.visible);
        compare(window.view.eventEditor.draft.title, "Do not lose this");
        compare(window.view.eventEditor.awaitingSave, false);
        verify(findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.save();
        verify(window.view.eventEditor.awaitingSave);
    }
    function test_sameMinuteEditPreservesPreciseTiming() {
        const window = openWindow();
        window.view.eventEditor.edit(event({startTime: "09:58", endTime: "09:58",
            start: new Date(2026, 8, 24, 9, 58, 10), end: new Date(2026, 8, 24, 9, 58, 50)}));
        window.view.eventEditor.setField("title", "Keep the exact seconds");
        verify(findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.setField("startTime", "09:59");
        verify(!findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.setField("startTime", "09:58");
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.startTime, "09:58");
        compare(window.calendar.savedDraft.endTime, "09:58");
        compare(window.calendar.savedDraft.title, "Keep the exact seconds");
        compare(window.calendar.savedDraft.revision, "rev-1");
    }
    function test_validationAndDefaultDuration() {
        const window = openWindow();
        window.preferences.defaultDurationMinutes = 90;
        window.view.newEvent();
        compare(window.view.eventEditor.draft.endTime, "10:30");
        verify(!findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.setField("title", "Test");
        window.view.eventEditor.setField("endTime", "08:59");
        verify(!findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.setField("allDay", true);
        verify(findChild(window, "calendarEventSave").enabled);
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.endDate, "2026-09-25");
    }
    function test_discardAndWindowCloseGuard() {
        const window = openWindow();
        window.view.newEvent();
        window.view.eventEditor.setField("title", "Keep me");
        verify(!window.view.requestClose());
        const closeDialog = findChild(window, "calendarCloseDialog");
        tryCompare(closeDialog, "opened", true);
        closeDialog.reject();
        tryCompare(closeDialog, "visible", false);
        verify(window.view.unsavedChanges);
        window.view.eventEditor.requestClose();
        const discard = findChild(window, "calendarDiscardDialog");
        tryCompare(discard, "opened", true);
        discard.reject();
        tryCompare(discard, "visible", false);
        verify(window.view.eventEditor.visible);
        compare(window.view.eventEditor.draft.title, "Keep me");
        window.view.eventEditor.requestClose();
        tryCompare(discard, "opened", true);
        const discardButton = discard.standardButton(Dialog.Discard);
        waitForRendering(discardButton);
        let clicked = 0;
        discardButton.clicked.connect(() => clicked += 1);
        mouseClick(discardButton);
        compare(clicked, 1);
        tryCompare(window.view.eventEditor, "visible", false);
        tryCompare(discard, "visible", false);
        verify(!window.view.unsavedChanges);
    }
    function test_readOnlyAndLifecycleFreeze() {
        const window = openWindow();
        window.view.eventEditor.edit(event({editable: false, readOnlyReason: "Recurring event editing is unavailable."}));
        verify(!findChild(window, "calendarEventTitle").enabled);
        verify(!findChild(window, "calendarEventSave").visible);
        verify(!window.view.unsavedChanges);
        window.view.eventEditor.close();
        window.view.lifecycleBlocked = true;
        verify(!findChild(window, "calendarNewEvent").enabled);
        window.view.newEvent();
        verify(!window.view.eventEditor.visible);
    }
    function test_deleteNeedsConfirmationAndCompletion() {
        const window = openWindow();
        window.view.eventEditor.edit(event());
        tryCompare(window.view.eventEditor, "opened", true);
        mouseClick(findChild(window, "calendarEventDelete"));
        const dialog = findChild(window, "calendarDeleteDialog");
        tryCompare(dialog, "opened", true);
        dialog.reject();
        compare(window.calendar.deletedUid, "");
        mouseClick(findChild(window, "calendarEventDelete"));
        tryCompare(dialog, "opened", true);
        const confirm = dialog.standardButton(Dialog.Yes);
        waitForRendering(confirm);
        mouseClick(confirm);
        compare(window.calendar.deletedUid, "one");
        compare(window.calendar.deletedSource, "local");
        compare(window.calendar.deletedRevision, "rev-1");
        verify(window.view.eventEditor.visible);
        window.calendar.busy = false;
        window.calendar.eventDeleted("one");
        tryCompare(window.view.eventEditor, "visible", false);
    }
    function test_preferencesOnlyCloseAfterSaveAndRemainOnFailure() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        dialog.draftWeekStart = "monday";
        dialog.draftDuration = 30;
        dialog.draftView = "agenda";
        verify(window.view.unsavedChanges);
        tryCompare(dialog, "opened", true);
        mouseClick(findChild(window, "calendarPreferencesSave"));
        compare(window.preferences.lastSave.week, "monday");
        compare(window.preferences.lastSave.duration, 30);
        compare(window.preferences.lastSave.view, "agenda");
        verify(dialog.visible);
        window.preferences.busy = false;
        window.preferences.errorMessage = "Preferences could not be saved.";
        window.preferences.saveFailed();
        verify(dialog.visible);
        compare(dialog.draftDuration, 30);
        compare(dialog.draftView, "agenda");
        window.preferences.errorMessage = "";
        mouseClick(findChild(window, "calendarPreferencesSave"));
        window.preferences.busy = false;
        window.preferences.saved();
        tryCompare(dialog, "visible", false);
    }
    function test_preferencesTransientAvailabilityDoesNotCancelSaveAcknowledgement() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        dialog.draftDuration = 90;
        tryCompare(dialog, "opened", true);
        mouseClick(findChild(window, "calendarPreferencesSave"));
        verify(dialog.awaitingSave);
        window.preferences.available = false;
        window.preferences.errorMessage = "Refreshing Calendard availability.";
        verify(dialog.awaitingSave);
        verify(dialog.visible);
        window.preferences.errorMessage = "";
        window.preferences.available = true;
        window.preferences.busy = false;
        window.preferences.saved();
        tryCompare(dialog, "visible", false);
    }
    function test_preferenceResetReachable_data() {
        return [{tag: "wide", width: 1160, height: 900}, {tag: "minimum", width: 480, height: 480}];
    }
    function test_preferenceResetReachable(data) {
        const window = openWindow({width: data.width, height: data.height});
        window.preferences.weekStart = "monday";
        window.preferences.defaultDurationMinutes = 90;
        window.preferences.defaultView = "week";
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const reset = findChild(window, "calendarResetPreferences");
        const scroll = dialog.contentItem;
        waitForRendering(reset);
        if (data.height === 480) {
            scroll.contentItem.contentY = Math.max(0, scroll.contentItem.contentHeight - scroll.availableHeight);
            waitForRendering(reset);
        }
        const position = reset.mapToItem(scroll, 0, 0);
        verify(position.y >= 0 && position.y + reset.height <= scroll.height + 1);
        mouseClick(reset);
        compare(dialog.draftWeekStart, "follow-region");
        compare(dialog.draftDuration, 60);
        compare(dialog.draftView, "month");
        verify(dialog.dirty);
    }
    function test_retryInitialization() {
        const window = openWindow();
        window.calendar.ready = false;
        window.calendar.errorMessage = "Calendar storage could not be opened.";
        mouseClick(findChild(window, "calendarRetry"));
        compare(window.calendar.initializeCount, 1);
    }
    function test_configurationOutageRetainsDraftAndAllowsCancel() {
        const window = openWindow();
        window.view.eventEditor.edit(event());
        window.view.eventEditor.setField("title", "Retained during outage");
        window.preferences.available = false;
        verify(!findChild(window, "calendarEventSave").enabled);
        verify(findChild(window, "calendarEventCancel").enabled);
        verify(!findChild(window, "calendarNewEvent").enabled);
        compare(window.view.eventEditor.draft.title, "Retained during outage");
        window.preferences.available = true;
        verify(findChild(window, "calendarEventSave").enabled);
    }
    function test_keyboardDayNavigation() {
        const window = openWindow();
        let current = visualChild(window.view.monthCalendar, "calendarDay-2026-09-24");
        verify(current !== null);
        current.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(window.view.selectedDate, "2026-09-25");
        tryVerify(() => visualChild(window.view.monthCalendar, "calendarDay-2026-09-25").activeFocus);
        keyClick(Qt.Key_Down);
        compare(window.view.selectedDate, "2026-10-02");
    }
    function test_compactLayout_data() {
        return [{tag: "narrow-ltr", width: 480, rtl: false}, {tag: "narrow-rtl", width: 480, rtl: true},
            {tag: "wide-ltr", width: 1160, rtl: false}, {tag: "wide-rtl", width: 1160, rtl: true}];
    }
    function test_compactLayout(data) {
        const window = openWindow({width: data.width, height: 480});
        window.view.LayoutMirroring.enabled = data.rtl;
        window.view.LayoutMirroring.childrenInherit = true;
        waitForRendering(window.view);
        const create = findChild(window, "calendarNewEvent");
        const pos = create.mapToItem(window.contentItem, 0, 0);
        verify(pos.x >= 0 && pos.x + create.width <= window.width);
        verify(pos.y >= 0 && pos.y + create.height <= window.height);
        const scroll = findChild(window, "calendarCanvasScroll");
        verify(scroll.contentWidth <= scroll.availableWidth);
        mouseClick(create);
        tryCompare(window.view.eventEditor, "opened", true);
        const save = findChild(window, "calendarEventSave");
        const savePos = save.mapToItem(window.contentItem, 0, 0);
        verify(savePos.y + save.height <= window.height);
        const input = findChild(window, "calendarEventTitle");
        const inputPos = input.mapToItem(window.contentItem, 0, 0);
        verify(inputPos.x >= 0 && inputPos.x + input.width <= window.width);
    }
    function remoteSource(fields) {
        return Object.assign({sourceId: "remote", name: "Family", accountId: "icloud", accountName: "Sample iCloud",
            color: "#4cd6f0", local: false, available: true, readOnly: false, online: true,
            writable: true, status: "online", error: ""}, fields || {});
    }
    function test_newTargetRequiresWritableSourceAndKeepsLocalDefault() {
        const window = openWindow();
        const local = window.calendar.calendars[0];
        window.calendar.calendars = [remoteSource({sourceId: "readonly", writable: false, readOnly: true}), remoteSource(), local];
        window.view.newEvent();
        compare(window.view.eventEditor.draft.sourceId, "local");
        const selector = findChild(window, "calendarEventSource");
        compare(selector.count, 2);
        selector.activated(0);
        compare(window.view.eventEditor.draft.sourceId, "remote");
        window.view.eventEditor.setField("title", "Remote event");
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.sourceId, "remote");
    }
    function test_duplicateUidUsesSourceQualifiedIdentity() {
        const window = openWindow();
        window.calendar.calendars = window.calendar.calendars.concat([remoteSource()]);
        const remote = event({sourceId: "remote", sourceName: "Family", color: "#4cd6f0", key: "remote-one"});
        window.calendar.events = [event(), remote];
        compare(window.view.dayEvents.length, 2);
        waitForRendering(window.view);
        verify(visualChild(window.view, "calendarEvent-local-one") !== null);
        verify(visualChild(window.view, "calendarEvent-remote-one") !== null);
        window.view.eventEditor.edit(remote);
        verify(!findChild(window, "calendarEventSource").visible);
        window.view.eventEditor.setField("title", "Same UID, different calendar");
        window.view.eventEditor.save();
        compare(window.calendar.savedDraft.sourceId, "remote");
        compare(window.calendar.savedDraft.uid, "one");
        compare(window.calendar.savedDraft.key, "remote-one");
    }
    function test_offlineAndPausedRemainWritableWhenBackendAllows() {
        const window = openWindow();
        for (const status of ["offline", "paused", "locked"]) {
            window.calendar.calendars = [remoteSource({online: false, status: status})];
            window.view.eventEditor.edit(event({sourceId: "remote", sourceName: "Family"}));
            window.view.eventEditor.setField("title", "Retain offline changes");
            verify(findChild(window, "calendarEventSave").enabled);
            verify(window.view.eventEditor.sourceMessage.indexOf("not confirmed") >= 0);
            window.view.eventEditor.close();
        }
    }
    function test_remoteDeleteKeepsExactSource() {
        const window = openWindow();
        window.calendar.calendars = window.calendar.calendars.concat([remoteSource()]);
        window.view.eventEditor.edit(event({sourceId: "remote", sourceName: "Family"}));
        tryCompare(window.view.eventEditor, "opened", true);
        mouseClick(findChild(window, "calendarEventDelete"));
        const dialog = findChild(window, "calendarDeleteDialog");
        tryCompare(dialog, "opened", true);
        const confirm = dialog.standardButton(Dialog.Yes);
        waitForRendering(confirm);
        mouseClick(confirm);
        compare(window.calendar.deletedSource, "remote");
        compare(window.calendar.deletedUid, "one");
        window.calendar.busy = false;
        window.calendar.errorMessage = "Deletion response was lost. Check before retrying.";
        verify(window.view.eventEditor.visible);
        compare(window.view.eventEditor.original.sourceId, "remote");
        compare(window.view.eventEditor.awaitingDelete, false);
    }
    function test_serviceAcceptanceNoticeIsVisibleWithoutError() {
        const window = openWindow();
        window.calendar.notice = "Calendar service accepted the change. Upload to the provider is not confirmed.";
        const status = findChild(window, "calendarStatusText");
        verify(status.visible);
        compare(status.text, window.calendar.notice);
        window.calendar.calendars = [remoteSource({writable: false, readOnly: true})];
        verify(!findChild(window, "calendarNewEvent").enabled);
        window.view.newEvent();
        verify(!window.view.eventEditor.visible);
    }
    function test_lostSourceNeverRetargetsDraft() {
        const window = openWindow();
        const local = window.calendar.calendars[0];
        window.calendar.calendars = [local, remoteSource()];
        window.view.eventEditor.edit(event({sourceId: "remote", sourceName: "Family"}));
        window.view.eventEditor.setField("title", "Keep this draft");
        window.calendar.calendars = [local];
        compare(window.view.eventEditor.draft.sourceId, "remote");
        compare(window.view.eventEditor.draft.title, "Keep this draft");
        verify(window.view.unsavedChanges);
        verify(!findChild(window, "calendarEventSave").enabled);
        verify(!findChild(window, "calendarEventDelete").enabled);
        window.calendar.calendars = [local, remoteSource({writable: false, status: "unavailable"})];
        verify(!findChild(window, "calendarEventSave").enabled);
        window.calendar.calendars = [local, remoteSource({online: false, status: "paused"})];
        verify(findChild(window, "calendarEventSave").enabled);
    }
    function test_uncertainRemoteFailureKeepsDraftAndCloseProtection() {
        const window = openWindow();
        window.calendar.calendars = [remoteSource()];
        window.view.newEvent();
        window.view.eventEditor.setField("title", "Provider may have accepted this");
        window.view.eventEditor.save();
        window.calendar.busy = false;
        window.calendar.errorMessage = "The remote outcome is uncertain. Check before retrying.";
        verify(window.view.eventEditor.visible);
        verify(window.view.unsavedChanges);
        compare(window.view.eventEditor.draft.sourceId, "remote");
        verify(!window.view.requestClose());
        findChild(window, "calendarCloseDialog").reject();
    }
    function test_repeatedImmediateRejectionDoesNotLeaveEditorBusy() {
        const window = openWindow();
        window.view.newEvent();
        window.view.eventEditor.setField("title", "Preserve this draft");
        window.calendar.rejectMutation = true;
        for (let attempt = 0; attempt < 2; ++attempt) {
            window.view.eventEditor.save();
            compare(window.view.eventEditor.awaitingSave, false);
            verify(window.view.eventEditor.visible);
            verify(findChild(window, "calendarEventCancel").enabled);
        }
    }
    function test_connectedSidebarAndAccountsLink_data() {
        return [{tag: "compact-ltr", width: 480, rtl: false}, {tag: "compact-rtl", width: 480, rtl: true},
            {tag: "wide-ltr", width: 1160, rtl: false}];
    }
    function test_connectedSidebarAndAccountsLink(data) {
        const window = openWindow({width: data.width, height: 480});
        window.view.LayoutMirroring.enabled = data.rtl;
        window.view.LayoutMirroring.childrenInherit = true;
        const sources = window.calendar.calendars.slice();
        for (let index = 0; index < 12; ++index)
            sources.push(remoteSource({sourceId: "remote-" + index, name: "A long family calendar name " + index,
                accountId: "account-" + index, accountName: "A long provider account display name " + index}));
        window.calendar.calendars = sources;
        if (window.view.compact) {
            mouseClick(findChild(window, "calendarSidebarButton"));
            tryCompare(findChild(window, "calendarSidebar"), "opened", true);
        }
        const sidebar = window.view.compact ? findChild(window, "calendarSidebar").contentItem : window.view;
        const accountButton = visualChild(sidebar, "calendarAccountsButton");
        verify(accountButton !== null);
        waitForRendering(accountButton);
        const position = accountButton.mapToItem(window.contentItem, 0, 0);
        verify(position.y >= 0 && position.y + accountButton.height <= window.height);
        const scroll = visualChild(sidebar, "calendarSourcesScroll");
        verify(scroll.height >= 44);
        verify(scroll.contentItem.contentHeight > scroll.availableHeight);
        verify(scroll.contentWidth <= scroll.availableWidth);
        const indicator = visualChild(sidebar, "calendarSourceIndicator-remote-0");
        const sourceName = visualChild(sidebar, "calendarSourceName-remote-0");
        const indicatorX = indicator.mapToItem(sidebar, 0, 0).x;
        const nameX = sourceName.mapToItem(sidebar, 0, 0).x;
        verify(data.rtl ? indicatorX >= nameX + sourceName.width : indicatorX + indicator.width <= nameX);
        mouseClick(accountButton);
        compare(window.preferences.accountSettingsOpened, 1);
    }
}
