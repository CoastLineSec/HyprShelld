import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "TimeFormatting"

    QtObject {
        id: preferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
    }

    QtObject {
        id: olderPreferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
    }

    QtObject {
        id: pendingPreferences
        property bool available: false
        property bool timePreferencesReady: false
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
        property bool timeShowSeconds: true
    }

    QtObject {
        id: display
        readonly property date sample: new Date(2026, 8, 12, 13, 7, 9)
        readonly property string timeText: ShellTime.formatTime(sample)
        readonly property string scheduleText: ShellTime.formatMinutes(13 * 60 + 7)
        readonly property string dateText: ShellTime.formatDateTime(sample, true)
        readonly property string accessibleText: ShellTime.formatAccessibleTime(sample)
        readonly property string morningText: ShellTime.formatTime(new Date(2026, 8, 12, 9, 7, 9))
    }

    TimeFormatter {
        id: draftFormatter
        hourCycle: "24h"
        localeName: "en_US"
    }

    function init() {
        preferences.timeHourCycle = "12h"
        preferences.timeLocale = "en_US"
        preferences.timeLeadingZero = false
        preferences.timeShowPeriod = true
        draftFormatter.leadingZero = false
        draftFormatter.showPeriod = true
        ShellTime.preferenceProvider = preferences
        pendingPreferences.available = false
        pendingPreferences.timePreferencesReady = false
        pendingPreferences.timeHourCycle = "12h"
    }

    function cleanup() {
        ShellTime.preferenceProvider = null
    }

    function test_constantDateBindingsFollowSavedPreferences() {
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "1:07 PM")
        compare(display.scheduleText.replace(/\s/g, " "), "1:07 PM")
        const oldDate = display.dateText
        preferences.timeHourCycle = "24h"
        tryCompare(display, "timeText", "13:07")
        compare(display.scheduleText, "13:07")
        verify(display.dateText !== oldDate)
        verify(display.dateText.indexOf("13:07:09") >= 0)
        compare(display.morningText, "09:07")
        preferences.timeLocale = "fi_FI"
        tryCompare(display, "timeText", "13.07")
        compare(display.scheduleText, "13.07")
        compare(display.morningText, "09.07")
    }

    function test_previewDoesNotChangeGlobalFormatting() {
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "1:07 PM")
        compare(draftFormatter.formatTime(display.sample), "13:07")
        compare(ShellTime.hourCycle, "12h")
        compare(preferences.timeHourCycle, "12h")
        draftFormatter.leadingZero = true
        draftFormatter.showPeriod = false
        compare(ShellTime.leadingZero, false)
        compare(ShellTime.showPeriod, true)
    }

    function test_globalPaddingAndPeriodReachEveryConsumer() {
        preferences.timeLeadingZero = true
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "01:07 PM")
        compare(display.scheduleText.replace(/\s/g, " "), "01:07 PM")
        verify(display.dateText.replace(/\s/g, " ").endsWith("01:07:09 PM"))
        preferences.timeShowPeriod = false
        tryCompare(display, "timeText", "01:07")
        compare(display.scheduleText, "01:07")
        verify(display.dateText.endsWith("01:07:09"))
        compare(display.accessibleText.replace(/\s/g, " "), "01:07 PM")
        compare(ShellTime.formatTime(display.sample, true), "01:07:09")
        preferences.timeLeadingZero = false
        tryCompare(display, "timeText", "1:07")
        compare(display.scheduleText, "1:07")
        verify(display.dateText.endsWith("1:07:09"))
        preferences.timeHourCycle = "24h"
        tryCompare(display, "morningText", "09:07")
        compare(display.accessibleText, "13:07")
        preferences.timeShowPeriod = true
        compare(display.morningText, "09:07")
        compare(display.scheduleText, "13:07")
        compare(ShellTime.leadingZero, false)
        compare(ShellTime.showPeriod, true)
        preferences.timeHourCycle = "12h"
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "1:07 PM")
        compare(ShellTime.formatMinutes(-1), "")
        compare(ShellTime.formatMinutes(1440), "")
    }

    function test_olderProviderUsesGlobalDefaults() {
        preferences.timeLeadingZero = true
        preferences.timeShowPeriod = false
        tryCompare(display, "timeText", "01:07")
        ShellTime.preferenceProvider = olderPreferences
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "1:07 PM")
        compare(ShellTime.leadingZero, false)
        compare(ShellTime.showPeriod, true)
        compare(display.scheduleText.replace(/\s/g, " "), "1:07 PM")
    }

    function test_firstSnapshotDoesNotFlashPlaceholderFormat() {
        ShellTime.preferenceProvider = pendingPreferences
        compare(display.timeText, "")
        compare(display.accessibleText, "")
        // A schedule selector remains usable while clock display is unknown.
        verify(display.scheduleText.length > 0)
        pendingPreferences.timeHourCycle = "24h"
        compare(display.timeText, "")
        pendingPreferences.timePreferencesReady = true
        pendingPreferences.available = true
        tryCompare(display, "timeText", "13:07:09")
        pendingPreferences.available = false
        compare(display.timeText, "13:07:09")
        compare(display.accessibleText, "13:07:09")
    }

    function test_availableLegacySnapshotRetainsFallback() {
        ShellTime.preferenceProvider = pendingPreferences
        compare(display.timeText, "")
        // A validated old-service snapshot establishes its compatibility values
        // even though the service has no writable Time preference capability.
        pendingPreferences.timePreferencesReady = true
        pendingPreferences.available = true
        tryVerify(() => display.timeText.replace(/\s/g, " ") === "1:07:09 PM")
        pendingPreferences.available = false
        compare(display.timeText.replace(/\s/g, " "), "1:07:09 PM")
        compare(display.accessibleText.replace(/\s/g, " "), "1:07:09 PM")
    }

    function test_localizedNumberAndPeriodProperties() {
        preferences.timeLocale = "ar_EG"
        tryCompare(ShellTime, "localeName", "ar_EG")
        compare(ShellTime.formatter.localizedNumber(7, 2), "٠٧")
        compare(ShellTime.formatter.dayPeriods.length, 2)
        verify(ShellTime.formatTime(display.sample).indexOf("١:٠٧") >= 0)
        preferences.timeLeadingZero = true
        preferences.timeShowPeriod = false
        tryCompare(display, "timeText", "٠١:٠٧")
        compare(display.scheduleText, "٠١:٠٧")
        verify(display.dateText.endsWith("٠١:٠٧:٠٩"))
        verify(display.accessibleText.indexOf(ShellTime.formatter.dayPeriods[1]) >= 0)
        preferences.timeLocale = "ko_KR"
        preferences.timeShowPeriod = true
        tryVerify(() => display.timeText.startsWith(ShellTime.formatter.dayPeriods[1]))
        compare(display.scheduleText, display.timeText)
    }
}
