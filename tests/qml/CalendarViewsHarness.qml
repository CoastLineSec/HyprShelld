pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "../../src/calendard" as CalendarApp
import "../../src/calendard/CalendarLayout.js" as CalendarLayout

ApplicationWindow {
    id: window
    width: 1160; height: 850; visible: true
    property alias view: view
    property alias calendar: fakeCalendar
    property alias preferences: preferences
    property alias captureRoot: captureRoot
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    palette: ShellPalette {}
    QtObject {
        id: fakeCalendar
        property bool ready: true
        property bool busy: false
        property string errorMessage: ""
        property string notice: ""
        property string systemTimeZone: "America/New_York"
        property var timeZones: ["America/New_York", "Europe/Paris", "UTC"]
        property var calendars: [{sourceId: "local", name: "Personal", accountId: "", accountName: "",
            color: "#91a4ff", local: true, available: true, readOnly: false, online: true, writable: true, status: "local", error: ""}]
        property var events: []
        property var savedDraft: ({})
        property var deletedEvent: null
        property string originalRequested: ""
        property int saveCount: 0
        property int refreshCount: 0
        property int reviewCount: 0
        property var pendingReview: ({})
        property var rangeStart: null
        property var rangeEnd: null
        signal eventSaved(string uid)
        signal eventDeleted(string uid)
        signal mailEventReviewed(var draft, var existing)
        function reviewMailEvent(draft) {
            ++reviewCount;
            pendingReview = draft;
            busy = true;
        }
        function finishMailReview(existing, error) {
            errorMessage = error || "";
            mailEventReviewed(error ? {} : pendingReview, existing || {});
            pendingReview = {};
            busy = false;
        }
        function clearError() { errorMessage = ""; }
        function initialize() {}
        function refreshRange(start, end) { refreshCount++; rangeStart = start; rangeEnd = end; }
        function saveEvent(event) { savedDraft = event; saveCount++; busy = true; }
        function deleteEvent(target) { deletedEvent = target; busy = true; }
        function viewOriginalEmail(uid) { originalRequested = uid; }
        function draftForTimes(event, start, end) {
            return Object.assign({}, event, {eventStartDate: CalendarLayout.dateKey(start), eventEndDate: CalendarLayout.dateKey(end),
                eventStartTime: String(start.getHours()).padStart(2, "0") + ":" + String(start.getMinutes()).padStart(2, "0"),
                eventEndTime: String(end.getHours()).padStart(2, "0") + ":" + String(end.getMinutes()).padStart(2, "0"), exactStart: start, exactEnd: end});
        }
    }
    QtObject {
        id: preferences
        property bool available: true
        property bool busy: false
        property string errorMessage: ""
        property string weekStart: "monday"
        property string mailDestination: "local"
        function mailCalendarDestination() { return mailDestination; }
        property string defaultView: "month"
        property int defaultDurationMinutes: 60
        signal saved()
        signal saveFailed()
        function save(week, duration, view) {}
        function openTimeSettings() {}
        function openAccountsSettings() {}
    }
    Rectangle {
        id: captureRoot
        anchors.fill: parent
        color: ShellTheme.canvas
        CalendarApp.CalendarView {
            id: view
            anchors.fill: parent
            calendar: fakeCalendar
            preferences: preferences
            currentDate: new Date(2026, 8, 24, 12)
        }
        Component.onCompleted: view.Overlay.overlay.parent = captureRoot
    }
    function event(fields) {
        return Object.assign({sourceId: "local", sourceName: "Personal", color: "#91a4ff", key: "local-one", uid: "one", revision: "rev-1",
            title: "A planning session", location: "Studio", notes: "Keep the exact notes.", allDay: false,
            startDate: "2026-09-24", endDate: "2026-09-24", startTime: "09:00", endTime: "10:00",
            start: new Date(2026, 8, 24, 9), end: new Date(2026, 8, 24, 10), editable: true, timeZone: "America/New_York"}, fields || {});
    }
    function mailEvent(fields) {
        return Object.assign({title: "Dinner reservation", location: "The Oak Room", allDay: false,
            startDate: "2026-09-24", endDate: "2026-09-24", displayDate: "2026-09-24",
            startTime: "19:00", endTime: "20:00", timeZone: "America/New_York", estimatedEnd: false,
            mailKey: "a".repeat(64), invitationUid: "dinner@example.invalid"}, fields || {});
    }
    function sampleEvents() {
        return [event({title: "Design review", end: new Date(2026, 8, 24, 11)}),
            event({key: "local-two", uid: "two", title: "A quiet hour", color: "#4cd6f0", start: new Date(2026, 8, 24, 9, 30), end: new Date(2026, 8, 24, 10, 30)}),
            event({key: "local-three", uid: "three", title: "Team catch-up", color: "#d8a5ff", start: new Date(2026, 8, 24, 10), end: new Date(2026, 8, 24, 11, 30)}),
            event({key: "local-four", uid: "four", title: "Long weekend", allDay: true, startDate: "2026-09-23", endDate: "2026-09-27"}),
            event({key: "local-five", uid: "five", title: "Evening train", color: "#4cd6f0", start: new Date(2026, 8, 24, 22), end: new Date(2026, 8, 25, 2)}),
            event({key: "local-six", uid: "six", title: "Friday planning", start: new Date(2026, 8, 25, 13), end: new Date(2026, 8, 25, 14)})];
    }
}
