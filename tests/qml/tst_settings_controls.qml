import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsControls"
    when: windowShown

    QtObject {
        id: preferences
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
        property bool available: false
    }

    Component {
        id: sample
        ApplicationWindow {
            id: window
            visible: true
            width: 420
            height: 360
            palette: ShellPalette {}
            property bool settings: true
            property bool animations: true
            property bool rtl: false
            property int edits: 0
            property alias search: search
            property alias slider: slider
            property alias view: view
            property var vertical: view.ScrollBar.vertical
            property var horizontal: view.ScrollBar.horizontal

            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: SettingsMetrics; property: "active"; value: window.settings }
            Binding { target: SettingsMetrics; property: "animationsEnabled"; value: window.animations }
            Settings.SettingsSearchField {
                id: search
                objectName: "query"
                x: 20
                y: 16
                width: 300
                LayoutMirroring.enabled: window.rtl
                placeholderText: "Search shortcuts"
                onTextEdited: window.edits++
            }
            ShellSlider {
                id: slider
                x: 20
                y: 72
                width: horizontal ? 300 : 44
                height: horizontal ? 44 : 260
                LayoutMirroring.enabled: window.rtl
                value: 50
                to: 100
                stepSize: 5
            }
            Settings.SettingsScrollView {
                id: view
                x: 90
                y: 130
                width: 260
                height: 180
                contentWidth: 1100
                contentHeight: 2200
                clip: true
                Item { width: 1100; height: 2200 }
            }
        }
    }

    function openWindow(properties = {}) {
        preferences.controlStyle = "simple";
        const window = createTemporaryObject(sample, test, properties);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        waitForPolish(window.view);
        return window;
    }

    function test_motionPreferences() {
        const window = openWindow({settings: false});
        preferences.controlStyle = "fluid";
        compare(window.slider.handle.width, 25);
        compare(SettingsMetrics.popupDuration, 0);
        window.settings = true;
        compare(window.slider.handle.width, ControlMetrics.highContrast ? 25 : 30);
        verify(!SettingsMetrics.prefersReducedMotion({}));
        if (Qt.ReducedMotion !== undefined)
            verify(SettingsMetrics.prefersReducedMotion({motionPreference: Qt.ReducedMotion}));
        const reduce = SettingsMetrics.prefersReducedMotion(Application.styleHints.accessibility);
        let previous = -1;
        for (const style of ["precise", "structured", "simple", "fluid"]) {
            preferences.controlStyle = style;
            const immediate = reduce || style === "precise";
            compare(SettingsMetrics.feedbackDuration === 0, immediate);
            compare(SettingsMetrics.popupDuration === 0, immediate);
            if (!reduce)
                verify(SettingsMetrics.popupDuration > previous);
            previous = SettingsMetrics.popupDuration;
        }
        window.animations = false;
        compare(SettingsMetrics.popupDuration, 0);
        compare(SettingsMetrics.feedbackDuration, 0);
    }

    function test_search() {
        const window = openWindow();
        const field = window.search;
        const clear = findChild(field, "queryClear");
        verify(clear);
        compare(clear.visible, false);
        compare(field.leftPadding, 38);
        field.forceActiveFocus();
        keyClick(Qt.Key_A);
        compare(window.edits, 1);
        tryCompare(clear, "visible", true);
        compare(field.rightPadding, clear.width);
        mouseClick(clear);
        compare(field.text, "");
        compare(window.edits, 2);
        verify(field.activeFocus);
        keyClick(Qt.Key_B);
        window.rtl = true;
        compare(clear.x, 0);
        compare(field.leftPadding, clear.width);
        compare(field.rightPadding, 38);
        keyClick(Qt.Key_Escape);
        compare(field.text, "");
        compare(window.edits, 4);
        field.text = "Saved";
        field.readOnly = true;
        verify(!clear.visible);
        keyClick(Qt.Key_Escape);
        compare(field.text, "Saved");
        field.width = 100;
        compare(field.rightPadding, 10);
    }

    function test_slider() {
        const window = openWindow();
        const slider = window.slider;
        slider.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        compare(slider.value, 55);
        const widths = [20, ControlMetrics.highContrast ? 25 : 30, 20, 14];
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            preferences.controlStyle = style;
            compare(slider.handle.width, widths.shift());
            compare(slider.value, 55);
            verify(slider.activeFocus);
        }
        mouseDrag(slider, slider.handle.x + slider.handle.width / 2, 22, 90, 0);
        verify(slider.value > 75);
        verify(slider.handle.x > slider.width / 2);
        window.rtl = true;
        verify(slider.handle.x < slider.width / 2);
        slider.orientation = Qt.Vertical;
        verify(slider.handle.y < slider.height / 2);
        compare(slider.handle.height, 14);
        slider.value = 0;
        verify(slider.handle.y > slider.height - 40);
    }

    function test_scroll() {
        const window = openWindow();
        const vertical = window.vertical;
        const horizontal = window.horizontal;
        tryCompare(vertical, "visible", true);
        tryCompare(horizontal, "visible", true);
        verify(vertical.contentItem.height >= 27);
        const width = vertical.width;
        mouseDrag(vertical, width / 2, 10, 0, 70);
        verify(window.view.contentItem.contentY > 0);
        mouseDrag(horizontal, 10, horizontal.height / 2, 70, 0);
        verify(window.view.contentItem.contentX > 0);
        const y = window.view.contentItem.contentY;
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            preferences.controlStyle = style;
            compare(vertical.width, width);
            compare(window.view.contentItem.contentY, y);
        }
        horizontal.policy = ScrollBar.AlwaysOff;
        verify(!horizontal.visible);
        window.view.contentHeight = 50;
        tryCompare(vertical, "visible", false);
    }
}
