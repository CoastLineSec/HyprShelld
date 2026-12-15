pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings
import "../../src/settings/BarWidgetOrder.js" as WidgetOrder

TestCase {
    id: testCase
    name: "NightLightWidget"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 560
            height: 520
            visible: true
            property alias button: button
            property alias panel: panel
            property alias config: config
            property alias editor: editor
            property int menus: 0
            property bool dismissed: false
            property bool openedSettings: false
            property var saved: null
            QtObject {
                id: config
                property bool available: true
                property bool nightLightRoutineSupported: true
                property bool hyprsunsetAvailable: true
                property bool busy: false
                property bool nightLightEnabled: false
                property bool nightLightAutomatic: true
                property string nightLightOverride: "auto"
                property string nightLightStatus: "day"
                property string nightLightRuntimeState: "ready"
                property string nightLightScheduleMode: "location"
                property string nightLightNextTransition: "2026-12-15T17:45:00"
                property int nightLightCurrentTemperature: 5600
                property int nightLightTemperature: 4000
                property int nightLightCurrentBrightness: 87
                property string lastErrorOperation: ""
                property string lastErrorMessage: ""
                property int writes: 0
                function setNightLightEnabled(on) { ++writes; nightLightEnabled = on; }
                function setNightLightTemperature(kelvin) { ++writes; nightLightTemperature = kelvin; }
                function setNightLightOverride(mode) { ++writes; nightLightOverride = mode; }
            }
            NightLightButton {
                id: button
                provider: config
                onMenuRequested: ++window.menus
            }
            NightLightPanel {
                id: panel
                x: 80
                y: 80
                trigger: button
                onDismissRequested: window.dismissed = true
                onSettingsRequested: window.openedSettings = true
            }
            Settings.BarDeviceWidgetDialog {
                id: editor
                barEdge: "left"
                barHeight: 40
                factory: "night-light"
                definitions: [{key: "display", type: "enum", options: [
                    {value: "icon", label: "Icon only"},
                    {value: "icon-temperature", label: "Icon and temperature"}
                ]}]
                savedSettings: ({})
                writable: true
                busy: false
                errorText: ""
                onSettingsRequested: values => { window.saved = values; }
            }
        }
    }

    function test_display_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge, edge}));
    }

    function test_display(data) {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        button.edge = data.edge;
        const vertical = ["left", "right"].includes(data.edge);
        const label = findChild(button, "nightLightTemperature");
        const icon = findChild(button, "nightLightIcon");
        verify(!label.visible && icon.visible);
        compare(button.displaySettings, {display: "icon"});
        button.displaySettings = {display: "icon-temperature"};
        compare(label.text, "Off");
        verify(!button.Accessible.checked);
        mouseClick(button);
        verify(win.config.nightLightEnabled && button.Accessible.checked);
        compare(label.text, "5600 K");
        verify(button.summary.includes("5600 K"));
        verify(button.summary.split("\n").length <= 5);
        compare(label.rotation, 0);
        waitForRendering(win.contentItem);
        verify(vertical ? label.y > icon.y : label.x > icon.x);
        for (const child of [label, icon]) {
            const start = child.mapToItem(button, 0, 0);
            const end = child.mapToItem(button, child.width, child.height);
            verify(start.x >= -0.5 && end.x <= button.width + 0.5);
            verify(start.y >= -0.5 && end.y <= button.height + 0.5);
        }
        mouseClick(button, 14, 14, Qt.RightButton);
        compare(win.menus, 1);
        compare(win.config.writes, 1);
        mouseClick(button);
        compare(win.config.writes, 2);
        verify(!win.config.nightLightEnabled);
    }

    function test_scheduleActions() {
        const win = createTemporaryObject(fixture, null);
        win.requestActivate();
        tryCompare(win, "active", true);
        const panel = win.panel;
        const config = win.config;
        const field = name => findChild(panel, "nightLight" + name);
        verify(!field("Slider").enabled && !field("Warm").visible);
        mouseClick(field("Toggle"));
        verify(config.nightLightEnabled);
        compare(config.writes, 1);
        verify(field("NextChange").text.includes(ShellTime.formatDateTime(new Date(config.nightLightNextTransition), false)));
        verify(field("Applied").text.includes("5600 K") && field("Applied").text.includes("87%"));
        field("Slider").forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(config.nightLightTemperature, 4100);
        compare(config.writes, 2);
        const slider = field("Slider");
        mousePress(slider, slider.width / 2, slider.height / 2);
        mouseMove(slider, slider.width - 4, slider.height / 2);
        compare(config.writes, 2);
        mouseRelease(slider, slider.width - 4, slider.height / 2);
        compare(config.writes, 3);
        compare(config.nightLightTemperature, 6000);
        for (const action of ["Warm", "Pause"]) {
            verify(field(action).visible && !field("Resume").visible);
            field(action).click();
            compare(config.nightLightOverride, action.toLowerCase());
            verify(!field("Warm").visible && !field("Pause").visible);
            verify(field("NextChange").text.includes("Resumes"));
            field("Resume").click();
            compare(config.nightLightOverride, "auto");
        }
        config.nightLightNextTransition = "";
        verify(!field("Warm").visible && !field("Pause").visible && !field("NextChange").visible);
        config.nightLightNextTransition = "invalid";
        verify(!field("Warm").visible && !field("Pause").visible);
        config.nightLightAutomatic = false;
        config.nightLightNextTransition = "2026-12-15T17:45:00";
        verify(!field("Warm").visible && field("Slider").enabled);
        field("Settings").click();
        verify(win.openedSettings);
        slider.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        verify(win.dismissed);
    }

    function test_unavailableAndBusy() {
        const win = createTemporaryObject(fixture, null);
        const config = win.config;
        const field = name => findChild(win.panel, "nightLight" + name);
        config.nightLightEnabled = true;
        for (const key of ["available", "hyprsunsetAvailable", "nightLightRoutineSupported", "busy"]) {
            config[key] = key === "busy";
            verify(!field("Slider").enabled && !field("Toggle").enabled);
            verify(field("Settings").enabled);
            mouseClick(win.button);
            compare(config.writes, 0);
            config[key] = key !== "busy";
        }
        compare(win.menus, 3);
        config.nightLightStatus = "external-daemon";
        config.nightLightCurrentTemperature = 0;
        verify(field("State").text.includes("another hyprsunset"));
        verify(!field("Applied").visible);
        config.lastErrorMessage = "Could not save this change.";
        config.lastErrorOperation = "another-operation";
        verify(!field("Error").visible);
        config.lastErrorOperation = "night-light";
        compare(field("Error").text, config.lastErrorMessage);
    }

    function test_widgetSettings() {
        const win = createTemporaryObject(fixture, null);
        const id = "io.github.coastlinesec.hyprshelld.night-light";
        const catalog = [{id, name: "Night Light", origin: "system", runtime: {factory: "night-light"},
            packageDigest: "aa", settingsDefinitions: win.editor.definitions}];
        const order = WidgetOrder.describe({
            revision: "17", components: {[id]: {enabled: true, packageDigest: "aa"}},
            instances: {first: {componentId: id, enabled: true, settings: {display: "icon"}}},
            layouts: {bars: {main: {regions: {start: ["first"], center: [], end: []}}}}
        }, catalog);
        verify(order.start[0].deviceOptions);
        const editor = win.editor;
        editor.edit("first");
        tryCompare(editor, "opened", true);
        const preview = findChild(editor.contentItem, "barNightLightDraftPreview");
        const field = findChild(editor.contentItem, "componentSettingEnum-display");
        const save = findChild(editor.footer, "saveBarNightLightWidget");
        const reset = findChild(editor.contentItem, "barNightLightReset");
        verify(!preview.enabled && !save.enabled && !reset.enabled);
        verify(preview.vertical);
        compare(field.currentIndex, 0);
        field.activated(1);
        verify(findChild(preview, "nightLightTemperature").visible);
        compare(preview.displaySettings.display, "icon-temperature");
        reset.click();
        compare(editor.draft, NightLightWidgetSettings.defaults);
        editor.draft = {display: "invalid"};
        verify(!save.enabled);
        field.activated(1);
        save.click();
        compare(win.saved, {display: "icon-temperature"});
        compare(win.config.writes, 0);
        editor.close();
    }
}
