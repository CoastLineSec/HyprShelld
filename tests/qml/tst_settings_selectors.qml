import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsSelectors"
    when: windowShown

    Component {
        id: harness
        ApplicationWindow {
            id: window
            width: 720
            height: 480
            visible: true
            palette: ShellPalette {}
            property bool rtl: false
            property bool contrast: false
            property bool scheduling: false
            property alias style: preferences.controlStyle
            property alias mode: modes.mode
            property alias compact: modes.compact
            property alias effectiveMode: modes.effectiveMode
            property string requested: ""
            property int writes: 0

            QtObject {
                id: preferences
                property string controlStyle: "simple"
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding {
                target: ControlMetrics
                property: "contrastPreference"
                value: window.contrast ? Qt.HighContrast : 0
            }

            Column {
                width: parent.width
                LayoutMirroring.enabled: window.rtl
                LayoutMirroring.childrenInherit: true
                ShellButton { objectName: "first"; text: "First" }
                Settings.ThemeModeSelector {
                    id: modes
                    visible: !window.scheduling
                    width: parent.width
                    serviceAvailable: true
                    mode: "light"
                    onModeRequested: mode => { window.requested = mode; window.writes++; }
                }
                Settings.ThemeAutomationCard {
                    visible: window.scheduling
                    width: parent.width
                    source: "schedule"
                    scheduleMode: "location"
                    nightLightReady: false
                    serviceAvailable: true
                    onSettingsRequested: (source, mode, dark, light, location) => {
                        window.requested = [source, mode, location].join("/");
                        window.writes++;
                    }
                }
                ShellButton { objectName: "last"; text: "Last" }
            }
        }
    }

    function openWindow(properties = {}) {
        const window = createTemporaryObject(harness, test, properties);
        verify(window);
        window.requestActivate();
        tryCompare(window, "active", true);
        verify(waitForPolish(window));
        return window;
    }

    function test_tabAndPendingSelection() {
        const window = openWindow();
        const light = findChild(window.contentItem, "themeMode-light");
        const dark = findChild(window.contentItem, "themeMode-dark");
        findChild(window.contentItem, "first").forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryCompare(light, "visualFocus", true);
        verify(light.Accessible.checkable && light.Accessible.checked);
        compare(light.Accessible.role, Accessible.RadioButton);
        compare(light.Accessible.name, "Light");
        keyClick(Qt.Key_Tab);
        tryCompare(findChild(window.contentItem, "last"), "activeFocus", true);
        keyClick(Qt.Key_Backtab);
        tryCompare(light, "visualFocus", true);
        compare(window.writes, 0);
        keyClick(Qt.Key_Down);
        tryCompare(dark, "visualFocus", true);
        verify(light.Accessible.checked && !dark.Accessible.checked);
        compare(window.requested, "dark");
        compare(window.writes, 1);
        keyClick(Qt.Key_Up);
        tryCompare(light, "visualFocus", true);
        compare(window.writes, 1);
        dark.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(window.writes, 2);
        window.mode = "dark";
        verify(dark.Accessible.checked && !light.Accessible.checked);
        verify(dark.visualFocus);
    }

    function test_savedModeAndPreviewGeometry_data() {
        return [{tag: "primary", compact: true}, {tag: "advanced", compact: false}];
    }

    function test_savedModeAndPreviewGeometry(data) {
        const window = openWindow({mode: "automatic", effectiveMode: "light", compact: data.compact});
        const prefix = data.compact ? "desktopMode-" : "themeMode-";
        const buttons = ["light", "dark", "automatic"].map(id => findChild(window.contentItem, prefix + id));
        verify(buttons[0].x < buttons[1].x && buttons[1].x < buttons[2].x);
        for (const button of buttons) {
            const mini = findChild(button, button.objectName + "Preview");
            const border = findChild(button, button.objectName + "Outline");
            verify(mini.width > 0 && mini.height > 0 && mini.cornerRadius > 0);
            compare(border.x, mini.x);
            compare(border.y, mini.y);
            compare(border.width, mini.width);
            compare(border.height, mini.height);
            compare(border.radius, mini.cornerRadius);
            compare(mini.split, button === buttons[2]);
        }
        for (const effective of ["light", "dark"]) {
            window.effectiveMode = effective;
            verify(buttons[2].Accessible.checked && !buttons[0].checked && !buttons[1].checked);
        }
        findChild(window.contentItem, "first").forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryCompare(buttons[2], "visualFocus", true);
        compare(window.writes, 0);
        keyClick(Qt.Key_Right);
        compare(window.requested, "light");
        compare(window.writes, 1);
        verify(buttons[2].checked && !buttons[0].checked);
    }

    function test_mirroredFocusAndContrast() {
        const window = openWindow({rtl: true});
        const light = findChild(window.contentItem, "themeMode-light");
        const dark = findChild(window.contentItem, "themeMode-dark");
        const outline = findChild(window.contentItem, "themeMode-darkFocus");
        verify(dark.x < light.x);
        light.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Left);
        tryCompare(dark, "visualFocus", true);
        verify(outline.visible);
        compare(window.requested, "dark");
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            window.style = style;
            window.contrast = true;
            compare(dark.background.radius, ControlMetrics.fieldRadius);
            compare(light.background.border.color, ShellTheme.onSurface);
            verify(light.background.border.width > dark.background.border.width);
            compare(outline.border.width, 3);
            compare(outline.border.color, ShellTheme.onSurface);
            verify(light.Accessible.checked && outline.visible);
            window.contrast = false;
            compare(outline.border.width, 2);
        }
        keyClick(Qt.Key_Right);
        tryCompare(light, "visualFocus", true);
        verify(!outline.visible);
        compare(window.writes, 1);
    }

    function test_groupWithoutAvailableSelection() {
        const window = openWindow({mode: "unknown"});
        const automatic = findChild(window.contentItem, "themeMode-automatic");
        const light = findChild(window.contentItem, "themeMode-light");
        const first = findChild(window.contentItem, "first");
        first.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryCompare(light, "visualFocus", true);
        verify(!light.checked);
        first.forceActiveFocus();
        window.mode = "automatic";
        automatic.enabled = false;
        keyClick(Qt.Key_Tab);
        tryCompare(light, "visualFocus", true);
        compare(window.writes, 0);
        keyClick(Qt.Key_Space);
        compare(window.requested, "light");
        compare(window.writes, 1);
        verify(automatic.checked && !light.checked);
    }

    function test_unavailableSourceAndScheduleGroups() {
        const window = openWindow({scheduling: true});
        const schedule = findChild(window.contentItem, "themeAutomationSource-schedule");
        const desktop = findChild(window.contentItem, "themeAutomationSource-desktop");
        verify(!findChild(window.contentItem, "themeAutomationSource-night-light").enabled);
        schedule.forceActiveFocus();
        keyClick(Qt.Key_Right);
        tryCompare(desktop, "visualFocus", true);
        compare(window.requested, "desktop/location/manual");
        const method = findChild(window.contentItem, "themeAutomationMethod-time");
        findChild(window.contentItem, "themeAutomationMethod-location").forceActiveFocus();
        keyClick(Qt.Key_Up);
        tryCompare(method, "visualFocus", true);
        compare(window.requested, "schedule/time/manual");
        const automatic = findChild(window.contentItem, "themeAutomationLocationSource-geoclue");
        findChild(window.contentItem, "themeAutomationLocationSource-manual").forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(automatic, "visualFocus", true);
        compare(automatic.Accessible.name, "GeoClue");
        verify(automatic.Accessible.description.length > 0);
        compare(window.requested, "schedule/location/geoclue");
        compare(window.writes, 3);
        verify(schedule.checked && !automatic.checked && !method.checked);
    }
}
