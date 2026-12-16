import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import HyprShelld.Client
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsStyles"
    when: windowShown

    QtObject {
        id: preferences
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
        property bool available: true
        property bool effectiveAppearanceSupported: false
        property bool controlStyleSupported: true
        property bool busy: false
        property string lastErrorOperation: ""
        function setControlStyle(value) { controlStyle = value; }
    }

    Component {
        id: sample
        ApplicationWindow {
            width: 620
            height: 480
            visible: true
            palette: ShellPalette {}
            property alias entry: entry
            property alias card: card
            property alias row: row
            property alias modes: modes
            property int requests: 0
            id: window

            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Settings.SettingsNavigationItem {
                id: entry
                width: 176
                height: 44
                text: "Input"
                checked: true
            }
            Column {
                x: 196 + SettingsMetrics.pageInset
                width: window.width - 196 - 2 * SettingsMetrics.pageInset
                spacing: SettingsMetrics.sectionGap
                Settings.SettingsSectionBackground {
                    id: card
                    width: parent.width
                    height: row.implicitHeight + 2 * SettingsMetrics.sectionPadding
                    Settings.SettingsToggleRow {
                        id: row
                        anchors.fill: parent
                        anchors.margins: SettingsMetrics.sectionPadding
                        title: "Num Lock by default"
                        description: "Engage Num Lock when Hyprland sets up a keyboard."
                        controlObjectName: "numLock"
                        onValueModified: value => {
                            window.requests++;
                            checked = value;
                        }
                    }
                }
                Settings.ThemeModeSelector {
                    id: modes
                    width: parent.width
                    mode: "dark"
                    effectiveMode: "dark"
                    serviceAvailable: true
                    busy: false
                }
            }
        }
    }

    function init() {
        preferences.controlStyle = "simple";
        preferences.appearanceMode = "dark";
    }

    function test_styleChangeKeepsFocusAndValue() {
        const window = createTemporaryObject(sample, test);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        const toggle = findChild(window, "numLock");
        toggle.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        verify(window.row.checked);
        const radii = new Set();
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            preferences.controlStyle = style;
            waitForRendering(window.row);
            verify(toggle.activeFocus && toggle.checked);
            compare(window.requests, 1);
            compare(window.row.background.visible, style === "structured");
            compare(window.entry.Accessible.role, Accessible.PageTab);
            verify(window.entry.checked);
            compare(window.entry.filled, style === "fluid");
            compare(window.entry.background.radius === 0, style === "precise");
            compare(!!window.card.gradient, style === "fluid" && !ControlMetrics.highContrast);
            radii.add(window.card.radius);
            for (const mode of ["light", "dark"]) {
                preferences.appearanceMode = mode;
                compare(window.card.color, ShellTheme.card);
                if (style === "fluid") {
                    compare(window.entry.ink, ShellTheme.primaryForeground);
                    compare(window.entry.background.color, ShellTheme.primary);
                }
            }
            window.card.emphasis = ShellTheme.errorOutline;
            compare(window.card.border.color, ShellTheme.errorOutline);
            verify(window.card.border.width >= 1);
            window.card.emphasis = "transparent";
            verify(toggle.height >= 44 && toggle.width >= 44);
            const origin = toggle.mapToItem(window.row, 0, 0);
            verify(origin.x >= 0 && origin.x + toggle.width <= window.row.width + 1);
        }
        compare(radii.size, 4);
        keyClick(Qt.Key_Space);
        verify(!window.row.checked);
        compare(window.requests, 2);
    }

    function test_compactModePreviews() {
        const window = createTemporaryObject(sample, test);
        verify(window !== null);
        for (const style of ["precise", "structured", "fluid", "simple"]) {
            preferences.controlStyle = style;
            waitForRendering(window.modes);
            for (const mode of ["automatic", "light", "dark"]) {
                const option = findChild(window.modes, "themeMode-" + mode);
                const point = option.mapToItem(window.modes, 0, 0);
                verify(point.x >= 0 && point.x + option.width <= window.modes.width + 1);
                verify(option.height >= option.implicitContentHeight + option.topPadding + option.bottomPadding);
                compare(option.checked, mode === "dark");
            }
        }
    }

    Component {
        id: appearance
        Window {
            width: 423
            height: 480
            visible: true
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Settings.AppearancePage {
                anchors.fill: parent
                identityConfiguration: ConfigClient
            }
        }
    }

    function test_stylePickerStaysInViewAfterReflow() {
        const window = createTemporaryObject(appearance, test);
        verify(window !== null);
        const picker = findChild(window, "controlStylePicker");
        picker.configuration = preferences;
        const view = findChild(window, "appearanceOptionsScrollView").contentItem;
        for (const size of [[423, 480], [603, 640]]) {
            window.width = size[0];
            window.height = size[1];
            waitForRendering(picker);
            for (const style of ["fluid", "structured", "precise", "simple"]) {
                const option = findChild(picker, "controlStyle-" + style);
                const y = option.mapToItem(view.contentItem, 0, 0).y;
                view.contentY = Math.round(y - (view.height - option.height) / 2);
                waitForRendering(picker);
                mouseClick(option);
                tryCompare(preferences, "controlStyle", style);
                waitForRendering(picker);
                tryVerify(() => {
                    const top = option.mapToItem(view, 0, 0).y;
                    return top >= -1 && top + option.height <= view.height + 1;
                });
            }
        }
    }
}
