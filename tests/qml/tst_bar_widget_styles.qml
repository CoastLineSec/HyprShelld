import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/bard/components" as Components

TestCase {
    id: test
    name: "BarWidgetStyles"
    when: windowShown

    Component {
        id: sample
        ApplicationWindow {
            id: window
            visible: true
            width: 520
            height: 150
            property string style: "simple"
            property string mode: "dark"
            property bool contrast: false
            property alias bell: bell
            property alias clock: clock
            property alias title: title
            property alias mute: mute
            property alias tray: tray
            property alias pill: pill

            QtObject {
                id: preferences
                property string controlStyle: window.style
                property string appearanceMode: window.mode
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
            Binding { target: ControlMetrics; property: "contrastPreference"; value: window.contrast ? Qt.HighContrast : 0 }

            Components.DeclarativeComponentFactory {
                id: pill
                property int requests: 0
                x: 20
                y: 105
                width: implicitWidth
                height: implicitHeight
                displayText: "<b>Unit conversion</b>"
                tooltipText: "Convert units"
                maximumWidth: 150
                instanceId: "converter"
                onPanelRequested: ++requests
            }

            Row {
                x: 20
                y: 20
                spacing: 8
                NotificationButton { id: bell; notificationCount: 4 }
                TimeWidget { id: clock; vertical: true; width: 28; clockRunning: false }
                ActiveWindowWidget {
                    id: title
                    displaySettings: ActiveWindowWidgetSettings.defaults
                    appName: "Editor"
                }
                AudioButton {
                    id: mute
                    audio: ({ available: true, volume: 40, muted: true })
                    muteControl: true
                }
                TrayButton {
                    id: tray
                    client: null
                    entry: ({token: "music", title: "Music", status: "NeedsAttention"})
                    width: 26
                    height: 38
                }
            }
        }
    }

    function openWindow(properties = {}) {
        const window = createTemporaryObject(sample, test, properties);
        verify(!!window);
        window.requestActivate();
        tryCompare(window, "active", true);
        mouseMove(window.contentItem, 1, 1);
        return window;
    }

    function test_styleSwitchKeepsSelectionAndFocus_data() {
        return [{tag: "light"}, {tag: "dark"}];
    }

    function test_styleSwitchKeepsSelectionAndFocus(data) {
        const window = openWindow({ mode: data.tag });
        const button = window.bell;
        const surface = button.background;
        const label = button.Accessible.description;
        const dot = findChild(button, "notificationUnreadDot");
        button.selected = true;
        button.forceActiveFocus(Qt.TabFocusReason);
        for (const [style, radius] of [["fluid", 16], ["structured", 5], ["precise", 4], ["simple", 9]]) {
            window.style = style;
            compare(surface.radius, radius);
            compare(surface.width, 40);
            compare(surface.height, 32);
            compare(surface.y, 4);
            compare(findChild(surface, "barWidgetAccent").visible, style === "structured");
            compare(findChild(surface, "barWidgetSheen").visible, style === "fluid");
            verify(button.visualFocus && button.Accessible.checked);
            compare(button.Accessible.description, label);
            verify(dot.visible);
            compare(dot.color, ShellTheme.primary);
            compare(surface.border.width, 2);
            compare(surface.border.color, ShellTheme.accentText);
            window.contrast = true;
            compare(surface.border.width, 3);
            compare(surface.border.color, ShellTheme.onSurface);
            verify(!findChild(surface, "barWidgetSheen").visible);
            window.contrast = false;
        }
    }

    function test_pointerFeedbackAndSelection() {
        const window = openWindow();
        const button = window.bell;
        const surface = button.background;
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            window.style = style;
            compare(surface.color.a, 0);
            compare(surface.border.width, 0);
            mouseMove(button, 12, 18);
            tryCompare(button, "hovered", true);
            compare(surface.color, ShellTheme.surfaceHover);
            compare(surface.border.width, style === "precise" || style === "fluid" ? 1 : 0);
            mousePress(button, 12, 18);
            compare(surface.color, ShellTheme.surfacePressed);
            mouseRelease(button, 12, 18);
            button.selected = true;
            mouseMove(window.contentItem, 1, 1);
            tryCompare(button, "hovered", false);
            compare(surface.color.a, 1);
            verify(!Qt.colorEqual(surface.color, ShellTheme.surfaceHover));
            compare(surface.border.width, style === "structured" ? 0 : 1);
            window.contrast = true;
            compare(surface.border.width, 2);
            compare(surface.border.color, ShellTheme.onSurface);
            button.selected = false;
            window.contrast = false;
        }
    }

    function test_declarativePillKeepsPlainTextAndActivationBoundary() {
        const window = openWindow({style: "structured"});
        const pill = window.pill;
        const label = findChild(pill, "declarativeTextPillLabel");
        const accent = findChild(pill, "barWidgetAccent");
        const size = Qt.size(pill.width, pill.height);
        compare(label.text, pill.displayText);
        compare(label.textFormat, Text.PlainText);
        compare(pill.color, ShellTheme.floating);
        compare(pill.border.color, ShellTheme.primary);
        pill.selected = true;
        mouseClick(pill);
        compare(pill.requests, 0);
        verify(!accent.visible);
        pill.panelKind = BarWidgetPopout.UnitConverter;
        mouseClick(pill);
        compare(pill.requests, 1);
        verify(accent.visible);
        window.style = "fluid";
        verify(!accent.visible);
        compare(pill.radius, pill.height / 2);
        compare(Qt.size(pill.width, pill.height), size);
        pill.interactive = false;
        mouseClick(pill);
        compare(pill.requests, 1);
    }

    function test_narrowSideClockAndSpecialControls() {
        const window = openWindow({style: "fluid"});
        window.clock.selected = true;
        const clock = findChild(window.clock, "timeWidgetControl");
        compare(clock.background.radius, 14);
        compare(clock.background.height, window.clock.height);
        compare(clock.background.width, 28);
        verify(clock.background.selected);
        compare(window.mute.background.color, ShellTheme.track);
        verify(window.mute.Accessible.checked);
        compare(window.tray.background.width, 26);
        compare(window.tray.background.height, 32);
        verify(findChild(window.tray, "trayAttention").visible);
        const title = findChild(window.title, "activeWindowBackground");
        mouseMove(window.title, 10, 10);
        compare(title.color.a, 0);
        window.title.menuAvailable = true;
        tryCompare(title, "color", ShellTheme.surfaceHover);
        window.title.selected = true;
        window.style = "structured";
        verify(findChild(title, "barWidgetAccent").visible);
    }
}
