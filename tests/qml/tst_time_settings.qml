pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "TimeSettings"
    when: windowShown
    QtObject {
        id: preferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en-US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
        property bool timeShowSeconds: false
    }
    Component { id: inputComponent; TimeInput { width: 280; accessibleLabel: "Schedule"; objectName: "timeInput" } }
    Component {
        id: inputWindowComponent
        Window {
            width: 400; height: 160; visible: true
            property alias input: input
            TimeInput {
                id: input
                objectName: "timeInput"
                width: 280
                anchors.centerIn: parent
                accessibleLabel: "Schedule"
            }
        }
    }
    Component {
        id: boundInputComponent
        Item {
            property string saved: "09:00"
            property alias input: input
            TimeInput {
                id: input
                width: 280
                text: parent.saved
                onTextEdited: canonical => parent.saved = canonical
            }
        }
    }
    Component {
        id: nightComponent
        Window {
            width: 700; height: 1000; visible: true
            property alias card: card
            Settings.NightLightCard {
                id: card
                width: parent.width
                automatic: true
                nightLightEnabled: true
                hyprsunsetAvailable: true
                serviceAvailable: true
            }
        }
    }
    Component {
        id: themeComponent
        Window {
            width: 700; height: 1000; visible: true
            property alias card: card
            Settings.ThemeAutomationCard {
                id: card
                width: parent.width
                source: "schedule"
                serviceAvailable: true
            }
        }
    }
    Component {
        id: rotationComponent
        Window {
            width: 700; height: 1000; visible: true
            property alias editor: editor
            property alias card: card
            QtObject {
                id: editor
                property var selectedAssignment: ({rotation: {folder: "", schedule: "daily", intervalMinutes: 60, dailyTime: "09:00", paused: false}})
                property var draft: ({folders: [], enabled: true})
                property var runtime: ({available: true})
                property var selectedRotation: null
                property bool assignmentEditable: true
                property bool rotationSupported: true
                property bool draftDirty: false
                property bool rotationActionsEnabled: false
                property bool rotationPauseEnabled: false
                property int layoutDirection: Qt.LeftToRight
                property int width: 700
                function setRotation(key, value) {
                    const assignment = JSON.parse(JSON.stringify(selectedAssignment));
                    assignment.rotation[key] = value;
                    selectedAssignment = assignment;
                }
            }
            Settings.WallpaperRotationCard { id: card; width: parent.width; editor: editor }
        }
    }
    Component {
        id: pageComponent
        Window {
            width: 423; height: 480; visible: true
            property alias page: page
            QtObject {
                id: systemLocale
                property bool ready: true
                property bool busy: false
                property bool inherited: true
                property string currentLocale: "en_US.UTF-8"
                property string errorText: ""
                property var calls: []
                property var choices: [
                    {value: "en_US.UTF-8", label: "English (US)", region: "en", example: "09/23/28 04:05 PM"},
                    {value: "de_DE.UTF-8", label: "Deutsch", region: "de", example: "23.09.2028 16:05"}
                ]
                signal applied()
                function isCurrent(value) { return value === currentLocale; }
                function apply(value) { calls.push(value); }
                function refresh() { calls.push("refresh"); }
            }
            Settings.TimePage {
                id: page
                anchors.fill: parent
                systemLocaleService: systemLocale
                serviceAvailable: true
                preferencesSupported: true
                secondsSupported: true
                showSeconds: preferences.timeShowSeconds
                hourCycle: preferences.timeHourCycle
                localeName: preferences.timeLocale
                leadingZero: preferences.timeLeadingZero
                showPeriod: preferences.timeShowPeriod
            }
        }
    }
    SignalSpy { id: editSpy; signalName: "textEdited" }
    SignalSpy { id: requestSpy; signalName: "preferencesRequested" }
    SignalSpy { id: widgetSpy; signalName: "settingsRequested" }
    SignalSpy { id: resetSpy; signalName: "resetRequested" }
    SignalSpy { id: secondsSpy; signalName: "secondsRequested" }

    function init() {
        preferences.timeHourCycle = "12h";
        preferences.timeLocale = "en-US";
        preferences.timeLeadingZero = false;
        preferences.timeShowPeriod = true;
        preferences.timeShowSeconds = false;
        ShellTime.preferenceProvider = preferences;
    }
    function cleanup() {
        editSpy.target = null;
        requestSpy.target = null;
        widgetSpy.target = null;
        resetSpy.target = null;
        secondsSpy.target = null;
        editSpy.clear(); requestSpy.clear(); widgetSpy.clear(); resetSpy.clear();
        secondsSpy.clear();
        ShellTime.preferenceProvider = null;
        ShellTheme.previewMode = "";
    }

    function test_selectorPreservesEverySavedMinute() {
        const input = createTemporaryObject(inputComponent, testCase);
        verify(input !== null);
        editSpy.target = input;
        for (const cycle of ["12h", "24h"]) {
            preferences.timeHourCycle = cycle;
            for (let minute = 0; minute < 1440; ++minute) {
                const canonical = String(Math.floor(minute / 60)).padStart(2, "0") + ":" + String(minute % 60).padStart(2, "0");
                input.text = canonical;
                compare(input.minuteOfDay, minute);
                compare(input.text, canonical);
                compare(findChild(input, "timeInputHour").currentIndex,
                    cycle === "12h" ? (Math.floor(minute / 60) + 11) % 12 : Math.floor(minute / 60));
                compare(findChild(input, "timeInputMinute").currentIndex, minute % 60);
                compare(findChild(input, "timeInputPeriod").currentIndex, Math.floor(minute / 720));
            }
        }
        compare(editSpy.count, 0);
    }

    function test_midnightNoonAndRegionalChange() {
        const input = createTemporaryObject(inputComponent, testCase);
        input.selectTime(11, 17, 0);
        compare(input.draftText, "00:17");
        input.selectTime(11, 17, 1);
        compare(input.draftText, "12:17");
        input.selectTime(0, 5, 1);
        compare(input.draftText, "13:05");
        preferences.timeHourCycle = "24h";
        preferences.timeLocale = "ar-EG";
        compare(input.draftText, "13:05");
        compare(findChild(input, "timeInputPeriod").visible, false);
        input.selectTime(23, 59, 0);
        compare(input.draftText, "23:59");
        input.enabled = false;
        input.selectTime(1, 0, 0);
        compare(input.draftText, "23:59");
        compare(input.text, "00:00");
    }

    function test_authoritativeResetAfterSelectionRetainsBinding() {
        const owner = createTemporaryObject(boundInputComponent, testCase);
        const input = owner.input;
        input.selectTime(9, 37, 0);
        compare(owner.saved, "10:37");
        compare(input.text, "10:37");
        compare(input.draftText, "10:37");
        owner.saved = "06:15";
        compare(input.text, "06:15");
        compare(input.draftText, "06:15");
        compare(input.minuteOfDay, 375);
        input.selectTime(11, 0, 1);
        owner.saved = "00:00";
        compare(input.draftText, "00:00");
    }

    function test_wallpaperAssignmentChangeAfterSelection() {
        const window = createTemporaryObject(rotationComponent, testCase);
        verify(window !== null);
        const input = findChild(window.card, "wallpaperRotationDailyTime");
        input.selectTime(9, 37, 0);
        compare(window.editor.selectedAssignment.rotation.dailyTime, "10:37");
        compare(input.draftText, "10:37");
        window.editor.selectedAssignment = {rotation: {folder: "", schedule: "daily", intervalMinutes: 30, dailyTime: "21:08", paused: true}};
        compare(input.text, "21:08");
        compare(input.draftText, "21:08");
        compare(input.minuteOfDay, 1268);
    }

    function test_themeInvalidPairDraftSurvivesRegionalChange() {
        const window = createTemporaryObject(themeComponent, testCase);
        const card = window.card;
        const input = findChild(card, "themeAutomationDarkStartField");
        widgetSpy.target = card;
        input.selectTime(5, 0, 0);
        compare(card.darkStartDraft, "06:00");
        card.applyTimeDraft();
        verify(card.timeValidationText.length > 0);
        compare(widgetSpy.count, 0);
        preferences.timeHourCycle = "24h";
        preferences.timeLocale = "ar-EG";
        compare(input.draftText, "06:00");
        compare(card.darkStartDraft, "06:00");
        compare(card.darkStartMinute, 1080);
        verify(card.timeValidationText.length > 0);
        compare(widgetSpy.count, 0);
        card.darkStartMinute = 19 * 60 + 17;
        compare(card.darkStartDraft, "19:17");
        compare(input.draftText, "19:17");
    }

    function test_nightLightConfirmationWhileFocusedKeepsBinding() {
        preferences.timeHourCycle = "24h";
        const window = createTemporaryObject(nightComponent, testCase);
        const card = window.card;
        const input = findChild(card, "nightLightDarkStartField");
        const hour = findChild(input, "nightLightDarkStartFieldHour");
        widgetSpy.target = card;
        window.requestActivate();
        tryCompare(window, "active", true);
        hour.forceActiveFocus();
        tryCompare(input, "activeFocus", true);
        input.selectTime(20, 15, 0);
        compare(widgetSpy.count, 1);
        compare(widgetSpy.signalArguments[0][3], 1215);
        compare(input.draftText, "18:00");
        card.darkStartMinute = 1215;
        compare(input.activeFocus, true);
        compare(input.text, "20:15");
        compare(input.draftText, "20:15");
        card.darkStartMinute = 1080;
        compare(input.draftText, "18:00");
        // A synchronous confirmation must not be replaced with the old value.
        card.settingsRequested.connect((enabled, automatic, mode, dark) => { card.darkStartMinute = dark; });
        input.selectTime(19, 17, 0);
        compare(input.draftText, "19:17");
        compare(input.text, "19:17");
    }

    function test_nightLightInvalidDraftSurvivesRegionalChange() {
        const window = createTemporaryObject(nightComponent, testCase);
        const card = window.card;
        const input = findChild(card, "nightLightDarkStartField");
        widgetSpy.target = card;
        input.selectTime(5, 0, 0);
        compare(input.draftText, "06:00");
        verify(card.darkTimeErrorText.length > 0);
        preferences.timeHourCycle = "24h";
        preferences.timeLocale = "de-DE";
        compare(input.draftText, "06:00");
        compare(card.darkStartMinute, 1080);
        verify(card.darkTimeErrorText.length > 0);
        compare(widgetSpy.count, 0);
        // Existing programmatic canonical input remains supported.
        input.text = "21:43";
        compare(input.draftText, "21:43");
        input.editingFinished();
        compare(widgetSpy.count, 1);
        compare(widgetSpy.signalArguments[0][3], 1303);
    }

    function test_keyboardSelectionAndDisabledState() {
        const window = createTemporaryObject(pageComponent, testCase);
        const page = window.page;
        requestSpy.target = page;
        const selector = findChild(page, "timeHourCycleSelector");
        verify(selector !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        selector.forceActiveFocus();
        tryCompare(selector, "activeFocus", true);
        keyClick(Qt.Key_Down);
        compare(requestSpy.count, 1);
        compare(requestSpy.signalArguments[0][0], "24h");
        compare(requestSpy.signalArguments[0][1], "en-US");
        page.hourCycle = "24h";
        page.busy = true;
        compare(selector.enabled, false);
        page.busy = false;
        page.serviceAvailable = false;
        compare(selector.enabled, false);
        verify(findChild(page, "timePreferencesPreview").text.length > 0);
    }

    function showDisplayPreferences(page) {
        const view = findChild(page, "timeSettingsScroll").contentItem;
        const preview = findChild(page, "timePreferencesPreview");
        view.contentY = Math.min(preview.mapToItem(view.contentItem, 0, 0).y, view.contentHeight - view.height);
        waitForRendering(page);
    }

    function test_systemDefaultIsIndependentOfPersonalSettings() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const page = window.page;
        const service = page.systemLocaleService;
        const button = findChild(page, "systemTimeLocaleApply");
        requestSpy.target = page;
        resetSpy.target = page;
        waitForRendering(page);
        verify(!button.enabled);
        preferences.timeLocale = "de-DE";
        preferences.timeHourCycle = "24h";
        showDisplayPreferences(page);
        mouseClick(findChild(page, "timePreferencesReset"));
        compare(resetSpy.count, 1);
        compare(service.calls, []);
        page.serviceAvailable = false;
        verify(!findChild(page, "timeLocaleSelector").enabled);
        verify(button.enabled);
        const view = findChild(page, "timeSettingsScroll").contentItem;
        waitForPolish(page);
        view.contentY = view.contentHeight - view.height;
        waitForRendering(page);
        mouseClick(button);
        compare(service.calls, ["de_DE.UTF-8"]);
        compare(requestSpy.count, 0);
        compare(page.hourCycle, "24h");
        compare(page.localeName, "de-DE");
    }

    function test_allTimeSettingsHaveOneDestination() {
        const window = createTemporaryObject(pageComponent, testCase);
        const page = window.page;
        secondsSpy.target = page;
        for (const name of ["timeHourCycleSelector", "timeLocaleSelector",
                            "timeLeadingZeroSelector", "timeShowPeriodSelector",
                            "timeWidgetShowSeconds"])
            verify(findChild(page, name) !== null, name);
        for (const removed of ["timeOpenWidgetSettings", "timeWidgetOpenTime",
                               "timeWidgetSettingsCard", "timeWidgetPreview",
                               "timeWidgetShowPeriod", "timeWidgetLeadingZero",
                               "timeWidgetReset", "timeSecondsError"])
            compare(findChild(page, removed), null, removed);
        const seconds = findChild(page, "timeWidgetShowSeconds");
        verify(seconds !== null);
        verify(seconds.enabled);
        preferences.timeHourCycle = "24h";
        verify(seconds.enabled);
        preferences.timeShowSeconds = true;
        verify(findChild(page, "timePreferencesReset").enabled);
        compare(seconds.checked, true);
        // Time preferences do not depend on whether a bar widget is present.
        verify(!("widgetEnabled" in page));
        verify(!("widgetAvailable" in page));
        verify(seconds.enabled);
        verify(findChild(page, "timeHourCycleSelector").enabled);
        verify(findChild(page, "timeLocaleSelector").enabled);
        verify(!findChild(page, "timeSecondsStatus").visible);
        compare(page.showSeconds, true);
        compare(secondsSpy.count, 0);
    }

    function test_sharedTwelveHourOptionsAndTwentyFourHourPadding() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const page = window.page;
        const leading = findChild(page, "timeLeadingZeroSelector");
        const period = findChild(page, "timeShowPeriodSelector");
        requestSpy.target = page;
        page.preferencesRequested.connect((cycle, region, zero, showPeriod) => {
            preferences.timeHourCycle = cycle;
            preferences.timeLocale = region;
            preferences.timeLeadingZero = zero;
            preferences.timeShowPeriod = showPeriod;
        });
        waitForRendering(page);
        verify(leading.visible && leading.enabled);
        verify(period.visible && period.enabled);
        showDisplayPreferences(page);
        mouseClick(leading);
        compare(preferences.timeLeadingZero, true);
        compare(Array.from(requestSpy.signalArguments[0]), ["12h", "en-US", true, true]);
        mouseClick(period);
        compare(preferences.timeShowPeriod, false);
        compare(Array.from(requestSpy.signalArguments[1]), ["12h", "en-US", true, false]);
        const sample = new Date(2026, 8, 12, 9, 41, 12);
        compare(ShellTime.formatTime(sample), "09:41");
        compare(ShellTime.formatMinutes(581), "09:41");
        preferences.timeHourCycle = "24h";
        preferences.timeLeadingZero = false;
        verify(!leading.visible && !leading.enabled);
        verify(!period.visible && !period.enabled);
        compare(ShellTime.formatTime(sample), "09:41");
        compare(ShellTime.formatMinutes(581), "09:41");
        preferences.timeHourCycle = "12h";
        verify(leading.visible && period.visible);
        compare(leading.checked, false);
        compare(period.checked, false);
        compare(ShellTime.formatTime(sample), "9:41");
        compare(requestSpy.count, 2);
    }

    function test_sharedResetIncludesSecondsAndEveryDisplayPreference() {
        preferences.timeHourCycle = "12h";
        preferences.timeLocale = "fi-FI";
        preferences.timeLeadingZero = true;
        preferences.timeShowPeriod = false;
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const card = window.page;
        preferences.timeShowSeconds = true;
        resetSpy.target = card;
        card.resetRequested.connect(() => {
            preferences.timeHourCycle = "24h";
            preferences.timeLocale = "";
            preferences.timeLeadingZero = false;
            preferences.timeShowPeriod = true;
            preferences.timeShowSeconds = false;
        });
        waitForRendering(card);
        showDisplayPreferences(card);
        mouseClick(findChild(card, "timePreferencesReset"));
        compare(resetSpy.count, 1);
        compare(card.showSeconds, false);
        compare(preferences.timeHourCycle, "24h");
        compare(preferences.timeLocale, "");
        compare(preferences.timeLeadingZero, false);
        compare(preferences.timeShowPeriod, true);
        compare(ShellTime.showSeconds, false);
    }

    function test_scheduleSelectorsKeepPeriodAndSharePadding() {
        const window = createTemporaryObject(inputWindowComponent, testCase);
        const input = window.input;
        input.text = "09:41";
        waitForRendering(input);
        editSpy.target = input;
        preferences.timeShowPeriod = false;
        preferences.timeLeadingZero = true;
        compare(findChild(input, "timeInputHour").currentText, "09");
        verify(findChild(input, "timeInputPeriod").visible);
        compare(input.text, "09:41");
        preferences.timeHourCycle = "24h";
        preferences.timeLeadingZero = false;
        compare(findChild(input, "timeInputHour").currentText, "09");
        verify(!findChild(input, "timeInputPeriod").visible);
        compare(input.text, "09:41");
        input.text = "21:41";
        preferences.timeHourCycle = "12h";
        preferences.timeLeadingZero = true;
        preferences.timeLocale = "ar-EG";
        compare(findChild(input, "timeInputHour").currentText, "٠٩");
        compare(findChild(input, "timeInputMinute").currentText, "٤١");
        compare(findChild(input, "timeInputPeriod").currentIndex, 1);
        verify(findChild(input, "timeInputPeriod").visible);
        compare(input.text, "21:41");
        preferences.timeLocale = "ja-JP";
        compare(findChild(input, "timeInputHour").currentText, "09");
        compare(findChild(input, "timeInputMinute").currentText, "41");
        compare(findChild(input, "timeInputPeriod").currentIndex, 1);
        compare(input.text, "21:41");
        compare(editSpy.count, 0);
    }

    function test_failedSharedDisplaySaveRetainsAuthoritativeSelections() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const page = window.page;
        const leading = findChild(page, "timeLeadingZeroSelector");
        const period = findChild(page, "timeShowPeriodSelector");
        requestSpy.target = page;
        page.preferencesRequested.connect(() => { page.busy = true; });
        waitForRendering(page);
        showDisplayPreferences(page);
        mouseClick(leading);
        compare(requestSpy.count, 1);
        compare(leading.checked, false);
        page.errorText = "The shared time format could not be saved.";
        page.busy = false;
        waitForRendering(page);
        mouseClick(period);
        compare(requestSpy.count, 2);
        compare(period.checked, true);
        page.busy = false;
        page.leadingZero = true;
        page.showPeriod = false;
        compare(leading.checked, true);
        compare(period.checked, false);
        page.preferencesSupported = false;
        verify(!leading.enabled && !period.enabled);
    }

    function test_failedPreferenceSaveRetainsAuthoritativeSelections() {
        const window = createTemporaryObject(pageComponent, testCase);
        const page = window.page;
        requestSpy.target = page;
        page.preferencesRequested.connect(() => { page.busy = true; });
        const hour = findChild(page, "timeHourCycleSelector");
        window.requestActivate();
        tryCompare(window, "active", true);
        hour.forceActiveFocus();
        tryCompare(hour, "activeFocus", true);
        keyClick(Qt.Key_Down);
        compare(requestSpy.count, 1);
        compare(requestSpy.signalArguments[0][0], "24h");
        compare(hour.currentIndex, 0);
        page.errorText = "The time format could not be saved.";
        page.busy = false;
        compare(hour.currentIndex, 0);
        const locale = findChild(page, "timeLocaleSelector");
        const original = locale.currentIndex;
        locale.forceActiveFocus();
        tryCompare(locale, "activeFocus", true);
        keyClick(Qt.Key_Down);
        compare(requestSpy.count, 2);
        verify(requestSpy.signalArguments[1][1] !== page.localeName);
        compare(locale.currentIndex, original);
        page.errorText = "The regional time format could not be saved.";
        page.busy = false;
        compare(locale.currentIndex, original);
        verify(findChild(page, "timePreferencesError").visible);
        page.hourCycle = "24h";
        compare(hour.currentIndex, 1);
        page.localeName = "de";
        compare(locale.currentValue, "de");
    }

    function test_failedSecondsSaveUsesSharedBusyAndErrorState() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const card = window.page;
        secondsSpy.target = card;
        card.secondsRequested.connect(() => { card.busy = true; });
        const precision = findChild(card, "timeWidgetShowSeconds");
        window.requestActivate();
        tryCompare(window, "active", true);
        precision.forceActiveFocus();
        tryCompare(precision, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(secondsSpy.count, 1);
        compare(Array.from(secondsSpy.signalArguments[0]), [true]);
        compare(precision.checked, false);
        verify(!findChild(card, "timeHourCycleSelector").enabled);
        verify(!precision.enabled);
        card.errorText = "The seconds preference could not be saved.";
        card.busy = false;
        verify(findChild(card, "timePreferencesError").visible);
        compare(findChild(card, "timePreferencesError").text, card.errorText);
        preferences.timeShowSeconds = true;
        compare(precision.checked, true);
    }

    function test_singlePreviewFollowsAllTimeChoices() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const page = window.page;
        const preview = findChild(page, "timePreferencesPreview");
        const clock = findChild(page, "timeSettingsClock");
        page.secondsRequested.connect(seconds => { preferences.timeShowSeconds = seconds; });
        waitForRendering(page);
        compare(preview.text, ShellTime.formatTime(clock.now, false));
        showDisplayPreferences(page);
        mouseClick(findChild(page, "timeWidgetShowSeconds"));
        compare(page.showSeconds, true);
        compare(clock.seconds, true);
        compare(preview.text, ShellTime.formatTime(clock.now, true));
        preferences.timeHourCycle = "24h";
        preferences.timeLocale = "ar-EG";
        compare(preview.text, ShellTime.formatTime(clock.now, true));
        verify(preview.text.includes("٠") || /[١-٩]/.test(preview.text));
        page.visible = false;
        compare(clock.running, false);
    }

    function test_sharedSecondsFailsClosedWithOneServiceAndBusyState() {
        const window = createTemporaryObject(pageComponent, testCase);
        const page = window.page;
        const seconds = findChild(page, "timeWidgetShowSeconds");
        const hour = findChild(page, "timeHourCycleSelector");
        page.secondsSupported = false;
        verify(!seconds.enabled && hour.enabled);
        verify(findChild(page, "timeSecondsStatus").visible);
        page.secondsSupported = true;
        for (const state of ["recovered", "defaulted"]) {
            page.recoveryState = state;
            verify(!findChild(page, "timeSecondsStatus").visible);
            verify(seconds.enabled && hour.enabled);
        }
        page.busy = true;
        verify(!seconds.enabled && !hour.enabled);
        page.busy = false;
        page.serviceAvailable = false;
        verify(!seconds.enabled && !hour.enabled);
        preferences.timeShowSeconds = true;
        compare(seconds.checked, true);
        compare(seconds.enabled, false);
        page.serviceAvailable = true;
        page.preferencesSupported = false;
        verify(!seconds.enabled && !hour.enabled);
        page.preferencesSupported = true;
        verify(seconds.enabled && hour.enabled);
    }

    function test_failedSharedResetDoesNotOptimisticallyClearSeconds() {
        const window = createTemporaryObject(pageComponent, testCase, {width: 720, height: 1000});
        const page = window.page;
        preferences.timeShowSeconds = true;
        preferences.timeLeadingZero = true;
        preferences.timeShowPeriod = false;
        page.resetRequested.connect(() => {
            page.errorText = "Time preferences could not be reset.";
        });
        resetSpy.target = page;
        waitForRendering(page);
        showDisplayPreferences(page);
        mouseClick(findChild(page, "timePreferencesReset"));
        compare(resetSpy.count, 1);
        compare(page.showSeconds, true);
        compare(findChild(page, "timeWidgetShowSeconds").checked, true);
        compare(preferences.timeLeadingZero, true);
        compare(preferences.timeShowPeriod, false);
        verify(findChild(page, "timePreferencesError").visible);
    }

    function test_compactLayouts_data() {
        return [
            {tag: "dark-ltr", mode: "dark", rtl: false},
            {tag: "light-ltr", mode: "light", rtl: false},
            {tag: "dark-rtl", mode: "dark", rtl: true},
            {tag: "light-rtl", mode: "light", rtl: true}
        ];
    }
    function test_compactLayouts(data) {
        ShellTheme.previewMode = data.mode;
        const window = createTemporaryObject(pageComponent, testCase);
        const page = window.page;
        page.LayoutMirroring.enabled = data.rtl;
        page.LayoutMirroring.childrenInherit = true;
        waitForRendering(page);
        const selectors = ["timeHourCycleSelector", "timeLocaleSelector", "timeLeadingZeroSelector", "timeShowPeriodSelector", "timeWidgetShowSeconds"];
        for (const name of selectors) {
            const control = findChild(page, name);
            const point = control.mapToItem(page, 0, 0);
            verify(point.x >= 0, name);
            verify(point.x + control.width <= page.width + 0.5, name);
            verify(control.height >= 44, name);
        }
        const reset = findChild(page, "timePreferencesReset");
        resetSpy.target = page;
        let flickable = reset.parent;
        while (flickable && flickable.contentY === undefined)
            flickable = flickable.parent;
        verify(flickable !== null);
        verify(flickable.contentHeight > flickable.height);
        flickable.contentY = flickable.contentHeight - flickable.height;
        waitForRendering(page);
        const resetPoint = reset.mapToItem(page, 0, 0);
        verify(resetPoint.y >= 0);
        verify(resetPoint.y + reset.height <= page.height + 0.5);
        verify(resetPoint.x >= 0);
        verify(resetPoint.x + reset.width <= page.width + 0.5);
        mouseClick(reset);
        compare(resetSpy.count, 1);
        compare(findChild(page, "timeWidgetReset"), null);
        ShellTheme.previewMode = "";
    }
}
