pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/calendard" as CalendarApp

TestCase {
    id: testCase
    name: "CalendardVisual"
    when: windowShown
    Component {
        id: harness
        ApplicationWindow {
            id: window
            width: 1160; height: 850; visible: true
            property alias view: view
            property alias calendar: fakeCalendar
            property alias captureRoot: captureRoot
            color: ShellTheme.canvas
            font.family: ShellTheme.fontFamily
            palette.window: ShellTheme.canvas
            palette.windowText: ShellTheme.onSurface
            palette.base: ShellTheme.card
            palette.text: ShellTheme.onSurface
            palette.button: ShellTheme.floating
            palette.buttonText: ShellTheme.onSurface
            palette.highlight: ShellTheme.primary
            palette.highlightedText: ShellTheme.primaryForeground
            palette.placeholderText: ShellTheme.onSurfaceMuted
            palette.mid: ShellTheme.outline
            palette.dark: ShellTheme.outlineStrong
            palette.light: ShellTheme.floating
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
                signal eventSaved(string uid)
                signal eventDeleted(string uid)
                signal mailEventReviewed(var draft, var existing)
                function clearError() { errorMessage = ""; }
                function initialize() {}
                function refreshRange(start, end) {}
                function saveEvent(event) {}
                function deleteEvent(source, uid, revision) {}
            }
            QtObject {
                id: preferences
                property bool available: true
                property bool busy: false
                property string errorMessage: ""
                property string weekStart: "monday"
                property int defaultDurationMinutes: 60
                property string defaultView: "month"
                signal saved()
                signal saveFailed()
                function save(week, duration) {}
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
        }
    }
    QtObject {
        id: timePreferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
    }
    function test_capture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const state of ["month", "empty", "editor", "preferences", "error", "connected", "paused", "uncertain", "new-remote"])
                for (const layout of ["wide", "compact", "rtl"])
                    rows.push({tag: mode + "-" + state + "-" + layout, mode, state, layout});
        return rows;
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        timePreferences.timeHourCycle = data.mode === "light" ? "24h" : "12h";
        timePreferences.timeLocale = data.layout === "rtl" ? "ar_EG" : "en_US";
        ShellTime.preferenceProvider = timePreferences;
        const window = createTemporaryObject(harness, testCase, {
            width: data.layout === "wide" ? 1160 : 480,
            height: data.layout === "wide" ? 900 : 600
        });
        verify(window !== null);
        window.view.LayoutMirroring.enabled = data.layout === "rtl";
        window.view.LayoutMirroring.childrenInherit = true;
        window.view.selectDay("2026-09-24");
        const events = [
            {uid: "one", revision: "1", title: "A fresh start", location: "Studio", notes: "Bring the notebook.\nA quiet hour to plan the next chapter.",
                allDay: false, startDate: "2026-09-24", endDate: "2026-09-24", startTime: "09:00", endTime: "10:00",
                start: new Date(2026, 8, 24, 9), end: new Date(2026, 8, 24, 10), editable: true},
            {uid: "two", revision: "1", title: "Design review", location: "Workshop", notes: "", allDay: false,
                startDate: "2026-09-24", endDate: "2026-09-24", startTime: "13:30", endTime: "14:30",
                start: new Date(2026, 8, 24, 13, 30), end: new Date(2026, 8, 24, 14, 30), editable: true},
            {uid: "three", revision: "1", title: "Long weekend", location: "", notes: "", allDay: true,
                startDate: "2026-09-25", endDate: "2026-09-28", startTime: "", endTime: "", editable: true},
            {uid: "four", revision: "1", title: "Lunch with friends", location: "", notes: "", allDay: false,
                startDate: "2026-09-19", endDate: "2026-09-19", startTime: "12:00", endTime: "13:00",
                start: new Date(2026, 8, 19, 12), end: new Date(2026, 8, 19, 13), editable: true}
        ].map(event => Object.assign({sourceId: "local", sourceName: "Personal", key: "local-" + event.uid, color: "#91a4ff"}, event));
        if (["connected", "paused", "uncertain", "new-remote"].indexOf(data.state) >= 0) {
            window.calendar.calendars = window.calendar.calendars.concat([
                {sourceId: "remote", name: data.layout === "rtl" ? "تقويم العائلة" : "Family", accountId: "icloud", accountName: "Sample iCloud",
                    color: "#4cd6f0", local: false, available: true, readOnly: false, online: data.state !== "paused", writable: true,
                    status: data.state === "paused" ? "paused" : "online", error: ""},
                {sourceId: "work", name: "Planning and project milestones", accountId: "nextcloud", accountName: "Sample Nextcloud",
                    color: "#d8a5ff", local: false, available: true, readOnly: true, online: true, writable: false, status: "online", error: ""}
            ]);
            events[1] = Object.assign({}, events[1], {sourceId: "remote", sourceName: "Family", key: "remote-two", color: "#4cd6f0"});
            events[2] = Object.assign({}, events[2], {sourceId: "work", sourceName: "Planning", key: "work-three", color: "#d8a5ff", editable: false});
        }
        if (data.state !== "empty")
            window.calendar.events = events;
        waitForRendering(window.view);
        if (data.state === "editor") {
            window.view.eventEditor.edit(events[0]);
            tryCompare(window.view.eventEditor, "opened", true);
        } else if (data.state === "preferences") {
            window.view.preferencesEditor.showPreferences();
            tryCompare(window.view.preferencesEditor, "opened", true);
        } else if (data.state === "error") {
            window.calendar.errorMessage = "The calendar could not be refreshed. Your saved events remain available; retry when the calendar service returns.";
        } else if (data.state === "uncertain") {
            window.view.eventEditor.edit(events[1]);
            window.view.eventEditor.setField("title", "Our next adventure");
            window.calendar.errorMessage = "The provider may have accepted this change, but its response was lost. Your draft is retained. Check the calendar before retrying.";
            tryCompare(window.view.eventEditor, "opened", true);
        } else if (data.state === "new-remote") {
            window.view.newEvent();
            window.view.eventEditor.setField("sourceId", "remote");
            window.view.eventEditor.setField("title", "Dinner with family");
            tryCompare(window.view.eventEditor, "opened", true);
        } else if (data.state === "connected" || data.state === "paused") {
            if (data.state === "paused")
                window.calendar.notice = "Sharing is paused. Downloaded events and offline changes remain on this computer.";
            if (window.view.compact) {
                mouseClick(findChild(window, "calendarSidebarButton"));
                tryCompare(findChild(window, "calendarSidebar"), "opened", true);
            }
        }
        wait(120);
        const path = "/tmp/hyprshelld-calendard-scale-" + Math.round(window.view.Screen.devicePixelRatio * 100) + "-" + data.tag + ".png";
        let complete = false;
        let saved = false;
        window.captureRoot.grabToImage(result => {
            saved = result.saveToFile(path);
            complete = true;
        }, Qt.size(window.width, window.height));
        tryVerify(() => complete, 5000);
        verify(saved, path);
    }
    function cleanup() { ShellTheme.previewMode = ""; ShellTime.preferenceProvider = null; }
}
