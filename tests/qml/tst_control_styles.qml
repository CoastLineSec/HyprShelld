import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/email" as Email
import "../../src/calendard" as CalendarApp

TestCase {
    id: testCase
    name: "SharedControlStyles"
    when: windowShown
    property var originalProvider: null

    QtObject {
        id: preferences
        property string controlStyle: "simple"
        property bool available: true
        property string appearanceMode: "dark"
        property bool effectiveAppearanceSupported: true
        property string effectiveAppearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: "dark"
    }

    Component {
        id: harness
        ApplicationWindow {
            visible: true
            width: 500
            height: 530
            property alias contents: samples

            Column {
                id: samples
                width: parent.width
                spacing: 5
                Row {
                    ShellSwitch { objectName: "toggle"; checked: true }
                    ShellCheckBox { objectName: "check"; text: "Show seconds" }
                    ShellRadioButton { objectName: "radio"; text: "Local" }
                }
                Row {
                    spacing: 10
                    ShellComboBox {
                        objectName: "region"
                        width: 180
                        model: ["Follow system", "English", "Suomi"]
                    }
                    ShellChoice {
                        objectName: "cycle"
                        width: 220
                        model: ["12-hour", "24-hour"]
                        currentIndex: 0
                    }
                }
                Row {
                    spacing: 8
                    ShellButton { objectName: "button"; text: "Apply" }
                    Email.EmailButton { objectName: "email"; text: "Compose" }
                    CalendarApp.CalendarButton { objectName: "calendar"; text: "Today" }
                    BarCalendarAction { objectName: "widget"; text: "Add" }
                }
                ShellTextField { objectName: "editor"; text: "draft" }
                ShellSlider { objectName: "slider"; value: 0.4 }
                ShellSpinBox { objectName: "spin"; value: 16 }
                ShellTextArea { objectName: "notes"; text: "Notes" }
                ShellSwitchDelegate { objectName: "delegate"; text: "Sharing" }
            }
        }
    }

    function init() {
        originalProvider = ShellTheme.appearanceProvider;
        preferences.controlStyle = "simple";
        preferences.available = true;
        preferences.effectiveAppearanceMode = "dark";
        ShellTheme.appearanceProvider = preferences;
    }

    function cleanup() {
        ShellTheme.appearanceProvider = originalProvider;
    }

    function openWindow() {
        const w = createTemporaryObject(harness, testCase);
        verify(w !== null);
        w.requestActivate();
        tryCompare(w, "active", true);
        tryVerify(() => w.contents.width > 0);
        waitForPolish(w.contents);
        wait(0);
        return w;
    }

    function test_liveStyleLeavesDraftFocusAndPaletteIntact() {
        const w = openWindow();
        const editor = findChild(w, "editor");
        editor.forceActiveFocus();
        editor.select(1, 4);
        const accent = ShellTheme.primary;
        for (const [key, radius, rail] of [["fluid", 20, 45], ["precise", 4, 36],
                                          ["structured", 5, 40], ["simple", 9, 41]]) {
            preferences.controlStyle = key;
            compare(ShellTheme.controlStyle, key);
            compare(findChild(w, "toggle").indicator.width, rail);
            compare(findChild(w, "delegate").indicator.width, rail);
            compare(findChild(w, "button").background.radius, radius);
            for (const name of ["calendar", "email", "widget"]) {
                const button = findChild(w, name);
                compare(button.background.radius, key === "fluid" ? button.height / 2 : radius);
            }
            compare(editor.background.radius, ControlMetrics.fieldRadius);
            compare(findChild(w, "notes").background.radius, ControlMetrics.fieldRadius);
            compare(findChild(w, "slider").background.height, ControlMetrics.railHeight);
            compare(findChild(w, "spin").value, 16);
            compare(findChild(w, "slider").value, 0.4);
            verify(editor.activeFocus);
            compare(editor.selectedText, "raf");
            compare(ShellTheme.primary, accent);
            compare(ShellTheme.effectiveMode, "dark");
        }
        preferences.controlStyle = "fluid";
        preferences.effectiveAppearanceMode = "light";
        compare(ShellTheme.controlStyle, "fluid");
        preferences.available = false;
        compare(ShellTheme.controlStyle, "fluid");
        preferences.controlStyle = "invalid";
        compare(ShellTheme.controlStyle, "simple");
        ShellTheme.appearanceProvider = null;
        compare(ShellTheme.controlStyle, "simple");
    }

    function test_interactions_data() {
        return ["simple", "structured", "precise", "fluid"].map(style => ({tag: style, style}));
    }

    function test_interactions(data) {
        preferences.controlStyle = data.style;
        const w = openWindow();
        const toggle = findChild(w, "toggle");
        mouseClick(toggle.indicator);
        verify(!toggle.checked);
        toggle.forceActiveFocus();
        tryCompare(toggle, "activeFocus", true);
        keyClick(Qt.Key_Space);
        verify(toggle.checked);
        toggle.enabled = false;
        mouseClick(toggle.indicator);
        verify(toggle.checked);
        for (const name of ["check", "radio", "delegate"]) {
            const control = findChild(w, name);
            mouseClick(control);
            verify(control.checked, name);
        }
        const format = findChild(w, "cycle");
        let request = -1;
        format.activated.connect(index => request = index);
        if (data.style !== "structured") {
            verify(!format.useMenu);
            mouseClick(findChild(format, "cycleOption1"));
            compare(request, 1);
            compare(format.currentIndex, 0);
            verify(findChild(format, "cycleOption0").checked);
        } else {
            verify(format.useMenu);
        }
        format.width = 70;
        verify(format.useMenu);
        const region = findChild(w, "region");
        region.forceActiveFocus();
        keyClick(Qt.Key_Space);
        tryCompare(region.popup, "opened", true);
        compare(region.popup.background.radius, ControlMetrics.menuRadius);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        tryCompare(region.popup, "visible", false);
        compare(region.currentIndex, 1);
    }

    function test_mirroringReversesSwitchAndSlider() {
        const w = openWindow();
        const toggle = findChild(w, "toggle");
        const slider = findChild(w, "slider");
        for (const rtl of [false, true]) {
            w.contents.LayoutMirroring.enabled = rtl;
            w.contents.LayoutMirroring.childrenInherit = true;
            compare(toggle.indicator.visualPosition, rtl ? 0 : 1);
            compare(slider.handle.x > slider.width / 2 - slider.handle.width / 2, rtl);
        }
    }
}
