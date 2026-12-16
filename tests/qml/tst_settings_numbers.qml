import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsNumbers"
    when: windowShown

    Component {
        id: sample
        ApplicationWindow {
            id: window
            width: 540
            height: 360
            visible: true
            property bool settings: true
            property bool contrast: false
            property bool rtl: false
            property string style: "simple"
            property int modifications: 0
            property alias spin: spin
            property alias before: before
            property alias compact: compact
            property alias decimal: decimal

            QtObject {
                id: preferences
                property string controlStyle: window.style
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: SettingsMetrics; property: "active"; value: window.settings }
            Binding { target: SettingsMetrics; property: "contrastPreference"; value: window.contrast ? Qt.HighContrast : 0 }
            Column {
                spacing: 8
                ShellButton { id: before; text: "Previous" }
                ShellSpinBox {
                    id: spin
                    LayoutMirroring.enabled: window.rtl
                    width: 140
                    editable: true
                    from: -400
                    to: 400
                    value: -26
                    Accessible.name: "Horizontal offset"
                    Accessible.description: "Logical pixels"
                    onValueModified: ++window.modifications
                }
                ShellSpinBox {
                    id: compact
                    width: 118
                    from: 1970
                    to: 9999
                    value: 2026
                    locale: Qt.locale("C")
                    font.pixelSize: 16
                    Accessible.name: "Year"
                }
                Settings.RuleDecimalField {
                    id: decimal
                    minimumValue: 0.1
                    maximumValue: 10
                    accessibleName: "Scale"
                }
                Settings.RuleSafeIntegerField {
                    width: 500
                    controlObjectName: "reservedPixels"
                    accessibleName: "Reserved pixels"
                    onValueModified: value => this.value = value
                }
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

    function test_focusAndEditing() {
        const window = openWindow();
        const spin = window.spin;
        window.before.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Tab);
        verify(spin.activeFocus && spin.contentItem.activeFocus);
        compare(spin.contentItem.Accessible.name, spin.Accessible.name);
        compare(spin.contentItem.Accessible.description, spin.Accessible.description);
        keyClick(Qt.Key_Up);
        compare(spin.value, -25);
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick(Qt.Key_7);
        keyClick(Qt.Key_5);
        compare(window.modifications, 1);
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            window.style = style;
            for (const contrast of [false, true]) {
                window.contrast = contrast;
                compare(spin.background.border.width, contrast ? 3 : 2);
                compare(spin.background.border.color, contrast ? ShellTheme.onSurface : ShellTheme.accentText);
                compare(spin.background.radius, ControlMetrics.radius(spin.height));
                verify(spin.contentItem.activeFocus);
                compare(spin.contentItem.text, "75");
                compare(spin.value, -25);
                verify(window.compact.contentItem.implicitWidth <= window.compact.contentItem.width);
            }
        }
        keyClick(Qt.Key_Return);
        compare(spin.value, 75);
        compare(window.modifications, 2);
        keyClick(Qt.Key_Tab);
        verify(window.compact.activeFocus);
        keyClick(Qt.Key_Down);
        compare(window.compact.value, 2025);
        mouseClick(spin.contentItem);
        verify(spin.contentItem.activeFocus);
        compare(spin.background.border.width, 3);
    }

    function test_mirroredButtonsAndLimits() {
        const window = openWindow({rtl: true});
        const spin = window.spin;
        compare(spin.up.indicator.x, 0);
        compare(spin.down.indicator.x + spin.down.indicator.width, spin.width);
        spin.value = spin.to;
        verify(!spin.up.indicator.enabled);
        mouseClick(spin.up.indicator);
        compare(window.modifications, 0);
        mouseClick(spin.down.indicator);
        compare(spin.value, 399);
        compare(window.modifications, 1);
        spin.enabled = false;
        mouseClick(spin.down.indicator);
        compare(window.modifications, 1);
    }

    function test_ruleHints() {
        const window = openWindow({contrast: true});
        verify(window.decimal.Accessible.description.includes("0.1"));
        verify(window.decimal.Accessible.description.includes("10"));
        const integer = findChild(window.contentItem, "reservedPixels");
        integer.forceActiveFocus();
        integer.selectAll();
        keyClick(Qt.Key_0);
        keyClick(Qt.Key_2);
        verify(integer.Accessible.description.includes("9007199254740991"));
        compare(integer.text, "02");
        integer.selectAll();
        keyClick(Qt.Key_2);
        compare(integer.Accessible.description, "Enter a whole number.");
    }

    function test_otherApplicationsKeepBasicEditor() {
        const window = openWindow({settings: false, style: "fluid"});
        compare(window.spin.background.radius, ControlMetrics.fieldRadius);
        compare(window.spin.implicitHeight, 40);
        verify(window.spin.contentItem instanceof TextInput);
        verify(!(window.spin.contentItem instanceof TextField));
    }
}
