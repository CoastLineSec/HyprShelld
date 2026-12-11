import QtQuick
import QtQuick.Window
import QtQuick.Controls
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
        compare(findChild(widget, "timeWidgetControl").Accessible.name.replace(/\s/g, " "),
            "Saturday, September 12, 2026, 03:42:09 AM");
        preferences.timeLeadingZero = false;
        compare(widget.displayText, "3:42:09");
        preferences.timeHourCycle = "24h";
        compare(widget.displayText, "03:42:09");
        compare(findChild(widget, "timeWidgetControl").Accessible.name, "Saturday, September 12, 2026, 03:42:09");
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
        compare(button.Accessible.name, ShellTime.formatDate(widget.currentTime, "long") + ", "
            + ShellTime.formatAccessibleTime(widget.currentTime, data.seconds));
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

    function test_faces_data() {
        return [
            { tag: "time-only-US", mode: "time", style: "short", locale: "en_US", verticalDate: "" },
            { tag: "date-only-US", mode: "date", style: "short", locale: "en_US", verticalDate: "09\n12" },
            { tag: "combined-British-long", mode: "date-time", style: "long", locale: "en_GB", verticalDate: "12\n09" },
            { tag: "combined-Japanese-custom", mode: "date-time", style: "custom", locale: "ja_JP", verticalDate: "09\n12" },
            { tag: "Arabic-digits", mode: "date", style: "short", locale: "ar_EG", verticalDate: "١٢\n٠٩" }
        ];
    }

    function test_faces(data) {
        const window = createTemporaryObject(windowComponent, testCase);
        const widget = window.widget;
        preferences.timeLocale = data.locale;
        widget.widgetSettings = { displayMode: data.mode, dateStyle: data.style, customDateFormat: "yyyy-MM-dd" };
        const timeLabel = findChild(widget, "timeWidgetLabel");
        const dateLabel = findChild(widget, "timeWidgetDateLabel");
        const button = findChild(widget, "timeWidgetControl");
        compare(timeLabel.visible, data.mode !== "date");
        compare(dateLabel.visible, data.mode !== "time");
        const l = Qt.locale(data.locale);
        const dateFormat = data.style === "custom" ? "yyyy-MM-dd" : data.style === "long" ? Locale.LongFormat : Locale.ShortFormat;
        const expectedDate = widget.currentTime.toLocaleDateString(l, dateFormat);
        const expectedTime = ShellTime.formatTime(widget.currentTime, false);
        compare(widget.displayText, data.mode === "date" ? expectedDate : data.mode === "time"
            ? expectedTime : expectedTime + " • " + expectedDate);
        compare(dateLabel.text, data.mode === "time" ? "" : expectedDate);
        compare(button.Accessible.name, widget.currentTime.toLocaleDateString(l, Locale.LongFormat)
            + ", " + ShellTime.formatAccessibleTime(widget.currentTime, false));
        verify(button.ToolTip.text.includes(button.Accessible.name));
        widget.vertical = true;
        widget.width = 24;
        if (dateLabel.visible) {
            compare(dateLabel.text, data.verticalDate);
            compare(dateLabel.lineCount, 2);
            verify(dateLabel.paintedWidth <= widget.width);
            if (timeLabel.visible) {
                tryVerify(() => dateLabel.y >= timeLabel.y + timeLabel.height);
            }
            tryVerify(() => dateLabel.y + dateLabel.height <= widget.height);
        }
        compare(button.Accessible.name, widget.fullDateTime);
        verify(!button.Accessible.name.includes("\n"));
    }

    function configuredFace(overrides) {
        const settings = Object.assign({}, TimeWidgetSettings.legacyDefaults, overrides);
        verify(TimeWidgetSettings.valid(settings));
        return settings;
    }

    function test_combinedLayout_data() {
        const rows = [];
        for (const edge of ["horizontal", "side"]) {
            for (const layout of ["inline", "stacked"]) {
                for (const order of ["date-first", "time-first"]) {
                    for (const emphasis of layout === "stacked" ? ["equal", "time", "date"] : ["date"]) {
                        rows.push({tag: [edge, layout, order, emphasis].join("-"), edge, layout, order, emphasis});
                    }
                }
            }
        }
        return rows;
    }

    function test_combinedLayout(data) {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        const side = data.edge === "side";
        const stacked = data.layout === "stacked";
        widget.vertical = side;
        widget.widgetSettings = configuredFace({displayMode: "date-time", dateStyle: "long", clickAction: "calendar",
            layout: data.layout, order: data.order, emphasis: data.emphasis});
        const time = findChild(widget, "timeWidgetLabel");
        const date = findChild(widget, "timeWidgetDateLabel");
        const first = data.order === "time-first" ? time : date;
        const last = first === time ? date : time;
        if (side || stacked) {
            verify(first.y + first.height <= last.y);
            fuzzyCompare(first.x + first.width / 2, last.x + last.width / 2, 0.1);
        } else {
            verify(first.x + first.width < last.x);
            fuzzyCompare(first.y + first.height / 2, last.y + last.height / 2, 0.1);
        }
        if (stacked && data.emphasis !== "equal") {
            const large = data.emphasis === "time" ? time : date;
            const small = large === time ? date : time;
            verify(large.font.pixelSize > small.font.pixelSize);
            verify(large.font.weight > small.font.weight);
            compare(small.color, ShellTheme.onSurfaceMuted);
        } else {
            compare(time.font.pixelSize, date.font.pixelSize);
            compare(time.font.weight, date.font.weight);
        }
        compare(findChild(widget, "timeWidgetControl").Accessible.name, widget.fullDateTime);
        verify(!widget.fullDateTime.includes("\n"));
        compare(time.truncated, false);
        compare(date.truncated, false);
    }

    function test_stackAlignmentWithinWidget_data() {
        return [
            {tag: "top-short", side: false, layout: "stacked", height: 24, rtl: false},
            {tag: "bottom-mirrored", side: false, layout: "stacked", height: 48, rtl: true},
            {tag: "left-forced", side: true, layout: "inline", width: 64, rtl: false},
            {tag: "right-mirrored", side: true, layout: "stacked", width: 32, rtl: true}
        ];
    }

    function test_stackAlignmentWithinWidget(data) {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        widget.vertical = data.side;
        widget.width = data.side ? data.width : 230;
        if (!data.side)
            widget.height = data.height;
        widget.LayoutMirroring.enabled = data.rtl;
        widget.LayoutMirroring.childrenInherit = true;
        const time = findChild(widget, "timeWidgetLabel");
        const date = findChild(widget, "timeWidgetDateLabel");
        const inset = data.side ? 4 : 10;
        for (const order of ["time-first", "date-first"]) {
            for (const alignment of ["left", "center", "right"]) {
                const f = alignment === "left" ? 0 : alignment === "right" ? 1 : 0.5;
                widget.widgetSettings = Object.assign({}, TimeWidgetSettings.legacyDefaults, {displayMode: "date-time", dateStyle: "short",
                    layout: data.layout, order: order, emphasis: "date", stackAlignment: alignment});
                for (const row of [time, date]) {
                    compare(row.effectiveHorizontalAlignment,
                        f === 0 ? Text.AlignLeft : f === 1 ? Text.AlignRight : Text.AlignHCenter);
                    fuzzyCompare(row.mapToItem(widget, row.width * f, 0).x,
                        inset + f * (widget.width - 2 * inset), 0.51);
                }
                verify(order === "time-first" ? time.y < date.y : date.y < time.y);
            }
        }
    }

    function test_stackedRowsFitSmallBars() {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        widget.widgetSettings = configuredFace({displayMode: "date-time", dateStyle: "long", layout: "stacked",
            order: "date-first", emphasis: "time"});
        preferences.timeLocale = "de_DE";
        preferences.timeShowSeconds = true;
        widget.width = 120;
        const time = findChild(widget, "timeWidgetLabel");
        const date = findChild(widget, "timeWidgetDateLabel");
        for (const height of [24, 32, 40]) {
            widget.height = height;
            for (const row of [date, time]) {
                const topLeft = row.mapToItem(widget, 0, 0);
                const bottomRight = row.mapToItem(widget, row.width, row.height);
                verify(topLeft.x >= -0.01 && topLeft.y >= -0.01);
                verify(bottomRight.x <= widget.width + 0.01 && bottomRight.y <= height + 0.01);
            }
            verify(date.mapToItem(widget, 0, date.height).y <= time.mapToItem(widget, 0, 0).y + 0.01);
            compare(time.truncated, false);
            compare(date.truncated, true);
        }
    }

    function test_singleFacesIgnoreCombinedPreferences() {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        for (const mode of ["time", "date"]) {
            widget.widgetSettings = configuredFace({displayMode: mode, dateStyle: "short", layout: "stacked",
                order: "date-first", emphasis: mode});
            const label = findChild(widget, mode === "time" ? "timeWidgetLabel" : "timeWidgetDateLabel");
            compare(widget.displayText, label.text);
            compare(label.font.pixelSize, 14);
            // A control's content item can round its geometry to the nearest pixel.
            const center = label.mapToItem(widget, label.width / 2, label.height / 2);
            fuzzyCompare(center.x, widget.width / 2, 0.5);
            fuzzyCompare(center.y, widget.height / 2, 0.5);
        }
    }

    function test_longCustomDateElidesWithoutConsumingTime_data() {
        return [{tag: "time-first", order: "time-first"}, {tag: "date-first", order: "date-first"}];
    }

    function test_longCustomDateElidesWithoutConsumingTime(data) {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        const timeLabel = findChild(widget, "timeWidgetLabel");
        const dateLabel = findChild(widget, "timeWidgetDateLabel");
        widget.widgetSettings = configuredFace({displayMode: "date-time", dateStyle: "custom", order: data.order,
            customDateFormat: "'<b>Calendar</b>' dddd, d MMMM yyyy"});
        compare(dateLabel.textFormat, Text.PlainText);
        verify(dateLabel.text.startsWith("<b>Calendar</b>"));
        widget.width = 152;
        tryCompare(dateLabel, "truncated", true);
        compare(timeLabel.truncated, false);
        tryVerify(() => dateLabel.x + dateLabel.width <= widget.width);
        verify(widget.fullDateTime.includes("September"));
    }

    function test_customDateRollsOverWithClockAndLocale() {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        preferences.timeHourCycle = "24h";
        preferences.timeShowSeconds = true;
        widget.widgetSettings = { displayMode: "date-time", dateStyle: "custom", customDateFormat: "dddd, d MMMM yyyy" };
        widget.currentTime = new Date(2028, 1, 28, 23, 59, 59);
        compare(widget.displayText, "23:59:59 • Monday, 28 February 2028");
        widget.currentTime = new Date(2028, 1, 29, 0, 0, 0);
        compare(widget.displayText, "00:00:00 • Tuesday, 29 February 2028");
        preferences.timeLocale = "de_DE";
        compare(widget.displayText, "00:00:00 • Dienstag, 29 Februar 2028");
        widget.vertical = true;
        compare(findChild(widget, "timeWidgetDateLabel").text, "29\n02");
        widget.widgetSettings = {};
        compare(widget.showsDate, false);
        compare(widget.displayText, "00:00:00");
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
        compare(button.Accessible.name, "Saturday, September 12, 2026, 03:42");
        compare(preferences.available, false);
    }
    function test_calendarActionTracksTheOpenInstance() {
        const widget = createTemporaryObject(windowComponent, testCase).widget;
        const button = findChild(widget, "timeWidgetControl");
        widget.widgetSettings = {displayMode: "time", dateStyle: "short", customDateFormat: "yyyy-MM-dd",
            clickAction: "calendar"};
        compare(button.Accessible.description, "Open calendar");
        verify(button.Accessible.checkable && !button.Accessible.checked);
        verify(button.ToolTip.text.includes("Open calendar"));
        widget.selected = true;
        compare(button.Accessible.description, "Close calendar");
        verify(button.Accessible.checked);
        verify(button.ToolTip.text.includes("Close calendar"));
        widget.widgetSettings = {displayMode: "date", dateStyle: "short", customDateFormat: "yyyy-MM-dd"};
        compare(button.Accessible.description, "Open Time settings");
        verify(!button.Accessible.checkable && !button.Accessible.checked);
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
        compare(control.Accessible.name, ShellTime.formatDate(widget.currentTime, "long") + ", " + widget.displayText);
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
