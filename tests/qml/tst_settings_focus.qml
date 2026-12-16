import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsFocus"
    when: windowShown

    Component {
        id: sample
        ApplicationWindow {
            id: window
            visible: true
            width: 480
            height: 370
            palette: ShellPalette {}
            property bool settings: true
            property bool contrast: false
            property string style: "simple"
            property string mode: "dark"
            property alias first: first
            property alias field: field
            property alias last: last
            property alias scroll: scroll
            property alias toggle: toggle
            property alias mark: mark
            property alias slider: slider
            property alias entry: entry
            property alias grouped: grouped

            QtObject {
                id: preferences
                property string controlStyle: window.style
                property string appearanceMode: window.mode
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: ControlMetrics; property: "active"; value: window.settings }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
            Binding { target: ControlMetrics; property: "contrastPreference"; value: window.contrast ? Qt.HighContrast : 0 }

            Settings.SettingsScrollView {
                id: scroll
                width: parent.width
                height: 140
                contentWidth: availableWidth
                clip: true
                Column {
                    width: scroll.availableWidth - 20
                    spacing: 8
                    ShellButton { id: first; text: "Edit profile" }
                    Item { width: 1; height: 210 }
                    Settings.SettingsSearchField { id: field; placeholderText: "Find device" }
                    Item { width: 1; height: 210 }
                    ShellButton { id: last; text: "Apply"; highlighted: true }
                }
            }
            Column {
                y: 150
                Row {
                    ShellSwitch { id: toggle; text: "Show volume" }
                    ShellCheckBox { id: mark; text: "Muted"; checked: true }
                }
                ShellSlider { id: slider; value: 0.5; width: 200 }
                Settings.SettingsNavigationItem { id: entry; text: "Audio"; width: 180; height: 44; checked: true }
                ShellChoice { id: grouped; model: ["AM", "PM"]; currentIndex: 0 }
            }
        }
    }

    function openWindow(properties = {}) {
        const window = createTemporaryObject(sample, test, properties);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        verify(waitForPolish(window));
        return window;
    }

    function test_tabRevealsControl() {
        const window = openWindow();
        const view = window.scroll;
        const viewport = view.contentItem;
        function expectVisible(control) {
            tryCompare(control, "activeFocus", true);
            tryVerify(() => {
                const y = control.mapToItem(viewport, 0, 0).y;
                return y >= 0 && y + control.height <= viewport.height;
            }, 1000, "The focused control must be completely visible");
        }
        window.first.forceActiveFocus(Qt.TabFocusReason);
        expectVisible(window.first);
        keyClick(Qt.Key_Tab);
        expectVisible(window.field);
        keyClick(Qt.Key_Tab);
        expectVisible(window.last);
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
        expectVisible(window.field);
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier);
        expectVisible(window.first);
        compare(viewport.contentY, 0);
        window.last.forceActiveFocus(Qt.MouseFocusReason);
        wait(0);
        compare(viewport.contentY, 0);
    }

    function test_contrastAndFocus_data() {
        return ["simple", "fluid", "structured", "precise"].map(style => ({tag: style, style}));
    }

    function test_contrastAndFocus(data) {
        const window = openWindow({style: data.style});
        for (const mode of ["dark", "light"]) {
            window.mode = mode;
            window.first.forceActiveFocus(Qt.TabFocusReason);
            window.contrast = false;
            compare(window.first.background.border.width, 2);
            compare(window.first.background.border.color, ShellTheme.accentText);
            window.contrast = true;
            verify(window.first.visualFocus);
            compare(window.first.background.border.width, 3);
            compare(window.first.background.border.color, ShellTheme.onSurface);
            window.field.forceActiveFocus(Qt.TabFocusReason);
            compare(window.field.background.border.width, 3);
            compare(window.field.background.border.color, ShellTheme.onSurface);
            window.last.forceActiveFocus(Qt.TabFocusReason);
            compare(window.last.background.border.color, ShellTheme.primaryForeground);
            window.entry.forceActiveFocus(Qt.TabFocusReason);
            compare(window.entry.background.border.color, window.entry.ink);
            compare(window.entry.background.border.width, 3);
            verify(window.mark.checked);
            compare(window.mark.indicator.border.color, ShellTheme.onSurface);
            compare(window.toggle.indicator.color, ShellTheme.card);
            window.toggle.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            compare(window.toggle.indicator.color, ShellTheme.onSurface);
            keyClick(Qt.Key_Space);
            verify(!window.toggle.checked);
            compare(window.slider.value, 0.5);
            compare(window.slider.background.border.width, 1);
            verify(!window.slider.handle.gradient);
            window.grouped.forceActiveFocus(Qt.TabFocusReason);
            if (!window.grouped.useMenu)
                compare(window.grouped.background.border.width, 3);
        }
    }

    function test_otherApplicationsKeepTheirPresentation() {
        const window = openWindow({settings: false, contrast: true, style: "fluid"});
        compare(ControlMetrics.highContrast, ControlMetrics.systemContrast === Qt.HighContrast);
        window.first.forceActiveFocus(Qt.TabFocusReason);
        compare(window.first.background.border.width, 2);
        compare(window.first.background.border.color, ShellTheme.primary);
        compare(window.slider.handle.width, 25);
        verify(!window.toggle.indicator.strongContrast);
    }
}
