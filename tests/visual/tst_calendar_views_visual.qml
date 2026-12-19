pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../qml" as Fixtures

TestCase {
    id: testCase
    name: "CalendarViewsVisual"
    when: windowShown
    Component { id: harness; Fixtures.CalendarViewsHarness {} }
    QtObject {
        id: timePreferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
    }
    function test_capture_data() {
        const rows = [];
        for (const appearance of ["light", "dark"])
            for (const layout of ["wide", "compact", "rtl"])
                for (const view of ["day", "week", "agenda", "search", "empty", "staged", "mail", "update", "cancel", "overflow"])
                    rows.push({tag: appearance + "-" + layout + "-" + view, appearance, layout, view});
        return rows;
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.appearance;
        timePreferences.timeHourCycle = data.appearance === "light" ? "24h" : "12h";
        timePreferences.timeLocale = data.layout === "rtl" ? "ar_EG" : "en_US";
        ShellTime.preferenceProvider = timePreferences;
        const window = createTemporaryObject(harness, testCase, {width: data.layout === "wide" ? 1160 : 480, height: data.layout === "wide" ? 850 : 600});
        verify(window !== null);
        window.view.LayoutMirroring.enabled = data.layout === "rtl";
        window.view.LayoutMirroring.childrenInherit = true;
        window.view.selectDay("2026-09-24");
        window.calendar.events = data.view === "empty" ? [] : window.sampleEvents();
        window.view.setView(["day", "week", "agenda"].indexOf(data.view) >= 0 ? data.view : data.view === "empty" ? "agenda" : "week");
        if (data.view === "search") {
            window.calendar.errorMessage = "One calendar is offline. Search includes its previously downloaded events.";
            findChild(window, "calendarSearch").text = "planning";
            tryCompare(window.view, "searchQuery", "planning");
        } else if (data.view === "overflow") {
            const events = [];
            for (let index = 0; index < 205; ++index)
                events.push(window.event({key: "many-" + index, start: new Date(2026, 8, 21 + index % 7, 8 + Math.floor(index / 7) % 10),
                    end: new Date(2026, 8, 21 + index % 7, 9 + Math.floor(index / 7) % 10)}));
            window.calendar.events = events;
        } else if (["mail", "update", "cancel"].includes(data.view)) {
            const key = "a".repeat(64);
            const existing = window.event({title: "Dinner with friends", location: "Garden Terrace", uid: "hs-mail-" + key});
            window.view.requestedMailEvent = data.view === "mail" ? window.mailEvent()
                : data.view === "cancel" ? {mailKey: key, action: "cancel", sequence: 3, invitationUid: "dinner@example.invalid"}
                : window.mailEvent({action: "update", conflictCount: 1, sequence: 2});
            tryCompare(window.calendar, "reviewCount", 1);
            window.calendar.finishMailReview(data.view === "mail" ? {} : existing);
            tryCompare(window.view.eventEditor, "opened", true);
            compare(window.calendar.saveCount, 0);
            compare(window.calendar.deletedEvent, null);
        } else if (data.view === "staged") {
            window.view.timelineCalendar.proposeTimed(window.calendar.events[0], 1, 30, false);
            tryCompare(window.view.eventEditor, "opened", true);
        }
        waitForRendering(window.view);
        window.view.timelineCalendar.timelineFlickable.contentY = 7 * 72;
        wait(60);
        const path = "/tmp/hyprshelld-calendar-views-scale-" + Math.round(window.view.Screen.devicePixelRatio * 100) + "-" + data.tag + ".png";
        let complete = false;
        let saved = false;
        window.captureRoot.grabToImage(result => { saved = result.saveToFile(path); complete = true; }, Qt.size(window.width, window.height));
        tryVerify(() => complete, 5000);
        verify(saved, path);
    }
    function cleanup() { ShellTheme.previewMode = ""; ShellTime.preferenceProvider = null; }
}
