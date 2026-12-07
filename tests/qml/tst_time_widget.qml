import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "TimeWidget"
    when: windowShown

    QtObject {
        id: preferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en_US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
        property bool timeShowSeconds: false
        property bool available: true
        property bool timePreferencesReady: true
    }
    SignalSpy { id: requested; signalName: "requested" }
    Component {
        id: windowComponent
        Window {
            width: 300
            height: 180
            visible: true
            property alias widget: widget
            TimeWidget {
                id: widget
                x: 20
                y: 20
                width: implicitWidth
                height: implicitHeight
                clockRunning: false
                currentTime: new Date(2026, 8, 12, 3, 42, 9)
                animationsEnabled: false
            }
        }
    }
    function init() {
        preferences.timeHourCycle = "12h";
        preferences.timeLocale = "en_US";
        preferences.timeLeadingZero = false;
        preferences.timeShowPeriod = true;
        preferences.timeShowSeconds = false;
        preferences.available = true;
        preferences.timePreferencesReady = true;
        ShellTime.preferenceProvider = preferences;
    }
    function cleanup() {
        ShellTime.preferenceProvider = null;
        requested.target = null;
        requested.clear();
        ShellTheme.previewMode = "";
    }
    function test_precisionAndGlobalFormattingRetainPeriodChoice() {
        const window = createTemporaryObject(windowComponent, testCase);
        verify(window !== null);
        const widget = window.widget;
        compare(widget.displayText.replace(/\s/g, " "), "3:42 AM");
        preferences.timeShowSeconds = true;
        compare(widget.displayText.replace(/\s/g, " "), "3:42:09 AM");
        preferences.timeLeadingZero = true;
        compare(widget.displayText.replace(/\s/g, " "), "03:42:09 AM");
        preferences.timeHourCycle = "24h";
        compare(widget.displayText, "03:42:09");
        compare(preferences.timeShowPeriod, true);
        preferences.timeHourCycle = "12h";
        compare(widget.displayText.replace(/\s/g, " "), "03:42:09 AM");
        preferences.timeShowPeriod = false;
        compare(widget.displayText, "03:42:09");
        compare(findChild(widget, "timeWidgetControl").Accessible.name.replace(/\s/g, " "), "03:42:09 AM");
        preferences.timeLeadingZero = false;
        compare(widget.displayText, "3:42:09");
        preferences.timeHourCycle = "24h";
        compare(widget.displayText, "03:42:09");
        compare(findChild(widget, "timeWidgetControl").Accessible.name, "03:42:09");
    }
    function test_stackedClock_data() {
        return [
            {tag: "24h-midnight", hour: 0, cycle: "24h", locale: "en_US", zero: false, seconds: false,
                period: true, expected: ["00", "42"]},
            {tag: "12h-noon", hour: 12, cycle: "12h", locale: "en_US", zero: false, seconds: false,
                period: true, expected: ["12", "42", "PM"]},
            {tag: "12h-padded-seconds", hour: 3, cycle: "12h", locale: "en_US", zero: true, seconds: true,
                period: true, expected: ["03", "42", "09", "AM"]},
            {tag: "12h-no-period", hour: 15, cycle: "12h", locale: "fi_FI", zero: false, seconds: true,
                period: false, expected: ["3", "42", "09"]},
            {tag: "prefix-period", hour: 2, cycle: "12h", locale: "zh_CN", zero: false, seconds: false,
                period: true, expected: ["2", "42", "上午"]},
            {tag: "localized-digits", hour: 19, cycle: "24h", locale: "ar_EG", zero: false, seconds: true,
                period: false, expected: ["١٩", "٤٢", "٠٩"]}
        ];
    }
    function test_stackedClock(data) {
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        widget.vertical = true;
        widget.width = 24;
        widget.currentTime = new Date(2026, 8, 12, data.hour, 42, 9);
        preferences.timeHourCycle = data.cycle;
        preferences.timeLocale = data.locale;
        preferences.timeLeadingZero = data.zero;
        preferences.timeShowSeconds = data.seconds;
        preferences.timeShowPeriod = data.period;
        const label = findChild(widget, "timeWidgetLabel");
        const button = findChild(widget, "timeWidgetControl");
        compare(label.text, data.expected.join("\n"));
        compare(label.lineCount, data.expected.length);
        verify(label.paintedWidth <= widget.width);
        verify(label.paintedHeight <= widget.height);
        compare(button.Accessible.name, ShellTime.formatAccessibleTime(widget.currentTime, data.seconds));
        verify(!button.Accessible.name.includes("\n"));

        preferences.available = false;
        preferences.timePreferencesReady = false;
        compare(label.text, "");
        compare(button.Accessible.name, "Time settings");
        preferences.available = true;
        widget.vertical = false;
        compare(label.text, widget.displayText);
        compare(widget.implicitHeight, 40);
    }

    function test_unknownClockRetainsAccessibleSettingsControl() {
        preferences.available = false;
        preferences.timePreferencesReady = false;
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        const button = findChild(widget, "timeWidgetControl");
        compare(widget.displayText, "");
        verify(widget.width >= 44);
        compare(button.Accessible.name, "Time settings");
        requested.target = widget;
        mouseClick(button);
        compare(requested.count, 1);
        preferences.timeHourCycle = "24h";
        preferences.timePreferencesReady = true;
        compare(widget.displayText, "03:42");
        compare(button.Accessible.name, "03:42");
        compare(preferences.available, false);
    }
    function test_sharedPrecisionAndFormattingReachAllWidgets() {
        const first = createTemporaryObject(windowComponent, testCase).widget;
        const second = createTemporaryObject(windowComponent, testCase).widget;
        preferences.timeLeadingZero = true;
        preferences.timeShowPeriod = false;
        compare(first.displayText, "03:42");
        compare(second.displayText, first.displayText);
        compare(ShellTime.formatMinutes(3 * 60 + 42), first.displayText);
        preferences.timeShowSeconds = true;
        compare(first.displayText, "03:42:09");
        compare(second.displayText, first.displayText);
        compare(ShellTime.formatTime(first.currentTime), first.displayText);
        verify(ShellTime.formatDateTime(first.currentTime).endsWith(second.displayText));
        preferences.timeLocale = "fi_FI";
        compare(first.displayText, "03.42.09");
        compare(second.displayText, "03.42.09");
        // Schedules retain minute precision; visible clocks share seconds.
        compare(ShellTime.formatMinutes(3 * 60 + 42), "03.42");
        verify(ShellTime.formatDateTime(first.currentTime).endsWith(second.displayText));
        preferences.timeShowPeriod = true;
        const period = ShellTime.formatter.dayPeriods[0];
        verify(first.displayText.indexOf(period) >= 0);
        verify(second.displayText.indexOf(period) >= 0);
        compare(first.showSeconds, true);
        compare(second.showSeconds, true);
        first.visible = false;
        preferences.timeShowSeconds = false;
        compare(first.showSeconds, false);
        compare(second.showSeconds, false);
        first.visible = true;
        compare(first.displayText, second.displayText);
    }
    function test_clockDemandStopsWhenWidgetOrWindowIsHidden() {
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        const clock = findChild(widget, "timeWidgetClock");
        verify(clock !== null);
        compare(clock.running, false);
        widget.clockRunning = true;
        tryCompare(clock, "running", true);
        preferences.timeShowSeconds = true;
        compare(clock.seconds, true);
        widget.visible = false;
        compare(clock.running, false);
        widget.visible = true;
        compare(clock.running, true);
        window.hide();
        tryCompare(clock, "running", false);
        window.show();
        tryCompare(clock, "running", true);
        widget.width = 0;
        compare(clock.running, false);
    }
    function test_accessiblePointerAndKeyboardRequest_data() {
        return [{tag: "horizontal", vertical: false}, {tag: "side", vertical: true}];
    }
    function test_accessiblePointerAndKeyboardRequest(data) {
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        widget.vertical = data.vertical;
        const control = findChild(widget, "timeWidgetControl");
        verify(control !== null);
        compare(control.Accessible.name, widget.displayText);
        compare(control.Accessible.description, "Open Time settings");
        verify(data.vertical ? control.height >= 44 : control.width >= 44);
        requested.target = widget;
        mouseClick(control);
        compare(requested.count, 1);
        window.requestActivate();
        tryCompare(window, "active", true);
        control.forceActiveFocus();
        tryCompare(control, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(requested.count, 2);
        widget.interactive = false;
        mouseClick(control);
        compare(requested.count, 2);
    }
    function test_semanticThemeAndStableSecondDigits() {
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        preferences.timeShowSeconds = true;
        const label = findChild(widget, "timeWidgetLabel");
        const width = widget.implicitWidth;
        widget.currentTime = new Date(2026, 8, 12, 3, 42, 58);
        fuzzyCompare(widget.implicitWidth, width, 0.1);
        for (const mode of ["dark", "light"]) {
            ShellTheme.previewMode = mode;
            compare(label.color, ShellTheme.onSurface);
        }
    }
}
