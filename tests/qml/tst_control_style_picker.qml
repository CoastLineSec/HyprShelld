import QtQuick
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ControlStylePicker"
    when: windowShown

    Component {
        id: harness
        Window {
            width: 760
            height: 620
            visible: true
            property alias picker: picker
            property alias config: config

            QtObject {
                id: config
                property bool available: true
                property bool controlStyleSupported: true
                property bool busy: false
                property string controlStyle: "simple"
                property string lastErrorOperation: ""
                property string lastErrorMessage: ""
                property string requested: ""
                property int resets: 0
                function setControlStyle(style) { requested = style; }
                function resetControlStyle() { ++resets; }
            }

            Settings.ControlStylePicker {
                id: picker
                width: parent.width
                configuration: config
            }
        }
    }

    function openPicker(width) {
        const window = createTemporaryObject(harness, testCase, { width: width });
        verify(window !== null);
        waitForRendering(window.picker);
        return window;
    }

    function test_serviceConfirmsSelectionAndReset() {
        const window = openPicker(760);
        const config = window.config;
        const reset = findChild(window.picker, "controlStyleReset");
        const simple = findChild(window.picker, "controlStyle-simple");
        const fluid = findChild(window.picker, "controlStyle-fluid");
        verify(simple.checked);
        verify(!reset.enabled);
        mouseClick(simple);
        compare(config.requested, "");
        mouseClick(findChild(fluid, "controlStyle-fluid-on"));
        compare(config.requested, "fluid");
        verify(simple.checked && !fluid.checked);
        config.busy = true;
        verify(!fluid.enabled);
        mouseClick(findChild(window.picker, "controlStyle-precise"));
        compare(config.requested, "fluid");
        config.controlStyle = "fluid";
        verify(fluid.checked && !simple.checked);
        verify(!reset.enabled);
        config.busy = false;
        mouseClick(reset);
        compare(config.resets, 1);
        verify(fluid.checked && !simple.checked);
        config.controlStyle = "simple";
        verify(simple.checked && !fluid.checked);
        verify(!reset.enabled);
    }

    function test_errorsAndOutagesPreserveSelection() {
        const window = openPicker(760);
        const config = window.config;
        const precise = findChild(window.picker, "controlStyle-precise");
        const status = findChild(window.picker, "controlStyleStatus");
        config.controlStyle = "precise";
        config.lastErrorMessage = "Could not save";
        config.lastErrorOperation = "shared-typography";
        verify(!status.visible);
        config.lastErrorOperation = "control-style";
        verify(status.visible);
        compare(status.text, config.lastErrorMessage);
        compare(status.Accessible.role, Accessible.AlertMessage);
        compare(status.textFormat, Text.PlainText);
        config.lastErrorOperation = "";
        config.available = false;
        verify(status.visible);
        verify(precise.checked && !precise.enabled);
        verify(!findChild(window.picker, "controlStyleReset").enabled);
        config.controlStyleSupported = false;
        config.available = true;
        verify(status.visible && !precise.enabled);
        config.controlStyleSupported = true;
        verify(!status.visible && precise.enabled && precise.checked);
        compare(config.requested, "");
    }

    function test_keyboardMovesBetweenRows() {
        const window = openPicker(430);
        window.requestActivate();
        tryCompare(window, "active", true);
        findChild(window.picker, "controlStyle-simple").forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(findChild(window.picker, "controlStyle-structured"), "activeFocus", true);
        compare(window.config.requested, "structured");
        window.config.busy = true;
        window.config.controlStyle = "structured";
        window.config.busy = false;
        tryCompare(findChild(window.picker, "controlStyle-structured"), "activeFocus", true);
        keyClick(Qt.Key_Right);
        tryCompare(findChild(window.picker, "controlStyle-precise"), "activeFocus", true);
        compare(window.config.requested, "precise");
        keyClick(Qt.Key_Up);
        tryCompare(findChild(window.picker, "controlStyle-fluid"), "activeFocus", true);
        compare(window.config.requested, "fluid");
        verify(findChild(window.picker, "controlStyle-structured").checked);
    }

    function test_choicePreviews_data() {
        return [
            { tag: "desktop", width: 760, columns: 4 },
            { tag: "compact", width: 430, columns: 2 },
            { tag: "narrow", width: 290, columns: 1 }
        ];
    }

    function test_choicePreviews(data) {
        const window = openPicker(data.width);
        const styles = ["Simple", "Fluid", "Structured", "Precise"];
        const rows = new Set();
        for (const name of styles) {
            const id = name.toLowerCase();
            const choice = findChild(window.picker, "controlStyle-" + id);
            compare(choice.Accessible.role, Accessible.RadioButton);
            verify(choice.Accessible.checkable);
            compare(choice.Accessible.name, name);
            compare(choice.checked, id === "simple");
            verify(choice.height >= 44 && choice.width >= 44);
            rows.add(choice.y);
            for (const state of ["on", "off"]) {
                const preview = findChild(choice, choice.objectName + "-" + state);
                compare(preview.controlStyle, id);
                compare(preview.checked, state === "on");
                verify(preview.width > 0 && preview.height > 0);
                const position = preview.mapToItem(choice, 0, 0);
                verify(position.x >= 0 && position.x + preview.width <= choice.width);
            }
        }
        compare(rows.size, styles.length / data.columns);
    }

    Component {
        id: tabsHarness
        Window {
            width: 340
            height: 120
            visible: true
            property alias tabs: tabs
            property alias preferences: preferences

            QtObject {
                id: preferences
                property string controlStyle: "simple"
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }

            Settings.SettingsTabBar {
                id: tabs
                width: parent.width
                Settings.SettingsTabButton { text: "Global" }
                Settings.SettingsTabButton { text: "Devices" }
                Settings.SettingsTabButton { text: "Gestures" }
            }
        }
    }

    function test_tabStyleChangesPreserveSelectionAndKeyboardFocus() {
        const window = createTemporaryObject(tabsHarness, testCase);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        const tabs = window.tabs;
        const selected = tabs.itemAt(1);
        mouseClick(selected);
        compare(tabs.currentIndex, 1);
        selected.forceActiveFocus();
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            window.preferences.controlStyle = style;
            compare(tabs.currentIndex, 1);
            verify(selected.activeFocus && selected.checked);
            verify(selected.height >= 44 && selected.width >= 44);
            compare(findChild(selected, "tabUnderline").visible, style === "structured");
            compare(selected.background.radius === selected.background.height / 2, style === "fluid");
            keyClick(Qt.Key_Right);
            tryCompare(tabs, "currentIndex", 2);
            verify(tabs.itemAt(2).activeFocus);
            compare(tabs.itemAt(2).background.border.width, 2);
            keyClick(Qt.Key_Left);
            tryCompare(tabs, "currentIndex", 1);
            compare(selected.background.border.width, 2);
            compare(tabs.background.border.width, ControlMetrics.highContrast || style === "precise" ? 1 : 0);
            compare(findChild(tabs.itemAt(2), "tabUnderline").visible, false);
        }
    }
}
