pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings
import "../../src/settings/BarWidgetOrder.js" as WidgetOrder

TestCase {
    name: "KeepAwakeWidget"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 560
            height: 540
            visible: true
            property alias button: button
            property alias panel: panel
            property alias controller: controller
            property alias editor: editor
            property int menus: 0
            property bool dismissed: false
            property bool openedSettings: false
            property var saved: null
            QtObject {
                id: controller
                property bool active: false
                property bool busy: false
                property bool displayAvailable: true
                property string duration: ""
                property string scope: ""
                property string errorMessage: ""
                property int remainingSeconds: 0
                property int writes: 0
                function start(time, mode) {
                    ++writes;
                    duration = time;
                    scope = mode;
                    remainingSeconds = time === "indefinite" ? -1 : Number(time) * 60;
                    active = true;
                }
                function stop() { ++writes; active = false; remainingSeconds = 0; }
            }
            KeepAwakeButton {
                id: button
                provider: controller
                onMenuRequested: ++window.menus
            }
            KeepAwakePanel {
                id: panel
                x: 110
                y: 80
                trigger: button
                onDismissRequested: window.dismissed = true
                onSettingsRequested: window.openedSettings = true
            }
            Settings.BarDeviceWidgetDialog {
                id: editor
                barEdge: "left"
                barHeight: 40
                factory: "keep-awake"
                definitions: [
                    {key: "duration", type: "enum", options: [
                        {value: "60", label: "1 hour"}, {value: "indefinite", label: "Until turned off"}]},
                    {key: "scope", type: "enum", options: [
                        {value: "both", label: "Both"}, {value: "display", label: "Display"}]},
                    {key: "display", type: "enum", options: [
                        {value: "icon", label: "Icon only"}, {value: "icon-remaining", label: "Time left"}]}
                ]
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
        const icon = findChild(button, "keepAwakeIcon");
        const label = findChild(button, "keepAwakeRemaining");
        compare(button.displaySettings, {display: "icon", duration: "60", scope: "both"});
        verify(!button.Accessible.checked && !label.visible && icon.visible);
        mouseClick(button);
        verify(button.Accessible.checked && !label.visible);
        compare(win.controller.duration, "60");
        compare(win.controller.scope, "both");
        button.displaySettings = {display: "icon-remaining", duration: "30", scope: "display"};
        verify(label.visible);
        compare(label.text, "60m");
        compare(label.rotation, 0);
        waitForRendering(win.contentItem);
        verify(vertical ? label.y > icon.y : label.x > icon.x);
        for (const child of [label, icon]) {
            const start = child.mapToItem(button, 0, 0);
            const end = child.mapToItem(button, child.width, child.height);
            verify(start.x >= -0.5 && end.x <= button.width + 0.5);
            verify(start.y >= -0.5 && end.y <= button.height + 0.5);
        }
        win.controller.remainingSeconds = 61;
        compare(label.text, "2m");
        win.controller.remainingSeconds = 59;
        compare(label.text, "59s");
        verify(button.summary.includes("59s"));
        mouseClick(button, 14, 14, Qt.RightButton);
        compare(win.menus, 1);
        compare(win.controller.writes, 1);
        mouseClick(button);
        verify(!win.controller.active && !label.visible);
        mouseClick(button);
        compare(win.controller.duration, "30");
        compare(win.controller.scope, "display");
    }

    function test_sessionActions() {
        const win = createTemporaryObject(fixture, null);
        win.requestActivate();
        tryCompare(win, "active", true);
        const controller = win.controller;
        const field = name => findChild(win.panel, "keepAwake" + name);
        waitForRendering(win.contentItem);
        verify(field("LockNotice").visible);
        mouseClick(field("Toggle"));
        verify(controller.active && field("Toggle").checked);
        for (const duration of ["15", "30", "60", "120", "indefinite"]) {
            const action = field("Duration-" + duration);
            mouseClick(action);
            compare(controller.duration, duration);
            compare(controller.scope, "both");
            verify(action.highlighted);
        }
        compare(controller.writes, 6);
        compare(field("State").text, "Until turned off");
        compare(win.button.remaining, "∞");
        compare(win.button.displaySettings.duration, "60");
        mouseClick(field("Toggle"));
        verify(!controller.active);
        mouseClick(field("Settings"));
        verify(win.openedSettings);
        field("Settings").forceActiveFocus();
        keyClick(Qt.Key_Escape);
        verify(win.dismissed);
        win.button.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(win.menus, 1);
        keyClick(Qt.Key_Return);
        verify(controller.active);
        compare(controller.duration, "60");
    }

    function test_busyUnavailableAndFailed() {
        const win = createTemporaryObject(fixture, null);
        const controller = win.controller;
        const field = name => findChild(win.panel, "keepAwake" + name);
        controller.busy = true;
        mouseClick(win.button);
        verify(!field("Toggle").enabled && !field("Duration-15").enabled);
        compare(controller.writes, 0);
        controller.busy = false;
        controller.displayAvailable = false;
        mouseClick(win.button);
        compare(win.menus, 1);
        verify(!field("Toggle").enabled && field("Settings").enabled);
        verify(field("State").text.includes("unavailable"));
        win.button.displaySettings = {display: "icon", duration: "15", scope: "suspend"};
        mouseClick(win.button);
        compare(controller.scope, "suspend");
        verify(field("Scope").text.includes("automatic suspend"));
        win.button.displaySettings = KeepAwakeWidgetSettings.defaults;
        verify(field("Toggle").enabled && !field("Duration-15").enabled);
        mouseClick(win.button);
        compare(controller.writes, 2);
        verify(!controller.active);
        controller.errorMessage = "The service is unavailable";
        compare(field("Error").text, controller.errorMessage);
        verify(field("Error").visible);
    }

    function test_widgetSettings() {
        const win = createTemporaryObject(fixture, null);
        const id = "io.github.coastlinesec.hyprshelld.keep-awake";
        const catalog = [{id, name: "Keep Awake", origin: "system", runtime: {factory: "keep-awake"},
            packageDigest: "aa", settingsDefinitions: win.editor.definitions}];
        const order = WidgetOrder.describe({
            revision: "17", components: {[id]: {enabled: true, packageDigest: "aa"}},
            instances: {first: {componentId: id, enabled: true, settings: KeepAwakeWidgetSettings.defaults}},
            layouts: {bars: {main: {regions: {start: ["first"], center: [], end: []}}}}
        }, catalog);
        verify(order.start[0].deviceOptions);
        const editor = win.editor;
        editor.edit("first");
        tryCompare(editor, "opened", true);
        const preview = findChild(editor.contentItem, "barKeepAwakeDraftPreview");
        const field = key => findChild(editor.contentItem, "componentSettingEnum-" + key);
        const save = findChild(editor.footer, "saveBarKeepAwakeWidget");
        const reset = findChild(editor.contentItem, "barKeepAwakeReset");
        verify(!preview.enabled && !save.enabled && !reset.enabled);
        verify(preview.vertical);
        field("display").activated(1);
        verify(findChild(preview, "keepAwakeRemaining").visible);
        field("duration").activated(1);
        compare(preview.remaining, "∞");
        reset.click();
        compare(editor.draft, KeepAwakeWidgetSettings.defaults);
        editor.draft = Object.assign({}, editor.draft, {display: "invalid"});
        verify(!save.enabled);
        for (const key of ["display", "scope", "duration"])
            field(key).activated(1);
        save.click();
        compare(win.saved, {display: "icon-remaining", scope: "display", duration: "indefinite"});
        compare(win.controller.writes, 0);
        editor.close();
    }
}
