import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: test
    name: "SettingsDropdowns"
    when: windowShown

    QtObject {
        id: preferences
        property string controlStyle: "simple"
        property bool available: false
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
    }

    Component {
        id: sample
        ApplicationWindow {
            id: window
            visible: true
            width: 360
            height: 320
            palette: ShellPalette {}
            property bool settings: true
            property bool rtl: false
            property alias choice: choice
            property int activations: 0
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: SettingsMetrics; property: "active"; value: window.settings }
            ShellComboBox {
                id: choice
                x: 30
                y: 16
                width: 240
                LayoutMirroring.enabled: window.rtl
                LayoutMirroring.childrenInherit: true
                model: ["First", "Second", "Third"]
                currentIndex: 1
                onActivated: window.activations++
            }
        }
    }

    function openWindow(properties = {}) {
        const window = createTemporaryObject(sample, test, properties);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        waitForPolish(window.choice);
        wait(0);
        compare(window.choice.currentIndex, 1);
        window.choice.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(window.choice, "activeFocus", true);
        return window;
    }

    function test_keyboardAndPointer_data() {
        return ["simple", "fluid", "structured", "precise"].map(style => ({ tag: style, style }));
    }

    function test_keyboardAndPointer(data) {
        preferences.controlStyle = data.style;
        const window = openWindow();
        const choice = window.choice;
        keyClick(Qt.Key_Space);
        tryCompare(choice.popup, "opened", true);
        compare(choice.popup.width, choice.width);
        const list = choice.popup.contentItem;
        const selected = list.itemAtIndex(1);
        verify(selected.height >= (data.style === "precise" ? 40 : 44));
        compare(selected.background.radius, ControlMetrics.radius(selected.height));
        if (data.style === "fluid") {
            compare(selected.background.color, ShellTheme.primary);
            compare(selected.palette.text, ShellTheme.primaryForeground);
        }
        keyClick(Qt.Key_Down);
        tryCompare(choice, "highlightedIndex", 2);
        verify(selected.selectedOption && !selected.highlighted);
        verify(list.itemAtIndex(2).highlighted && !list.itemAtIndex(2).selectedOption);
        compare(choice.currentIndex, 1);
        keyClick(Qt.Key_Escape);
        tryCompare(choice.popup, "visible", false);
        compare(window.activations, 0);
        mouseClick(choice);
        tryCompare(choice.popup, "opened", true);
        mouseClick(list.itemAtIndex(0));
        tryCompare(choice.popup, "visible", false);
        compare(choice.currentIndex, 0);
        compare(window.activations, 1);
    }

    function test_longListAndMirroring() {
        preferences.controlStyle = "fluid";
        const window = openWindow({ rtl: true });
        const choice = window.choice;
        choice.textRole = "label";
        choice.model = Array.from({ length: 100 }, (_, i) => ({ label: "Item " + i }));
        choice.currentIndex = 80;
        keyClick(Qt.Key_Space);
        tryCompare(choice.popup, "opened", true);
        const list = choice.popup.contentItem;
        verify(list.ScrollBar.vertical.visible && !list.ScrollIndicator.vertical.visible);
        verify(choice.popup.height <= window.height);
        verify(choice.popup.leftPadding > choice.popup.rightPadding);
        verify(choice.indicator.x < choice.width / 2);
        const selected = list.itemAtIndex(80);
        verify(selected !== null);
        compare(selected.text, "Item 80");
        verify(selected.rightPadding > selected.leftPadding);
        verify(selected.y >= list.contentY && selected.y + selected.height <= list.contentY + list.height);
        preferences.controlStyle = "precise";
        tryCompare(choice.popup.background, "radius", ControlMetrics.menuRadius);
        compare(choice.currentIndex, 80);
        compare(window.activations, 0);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        tryCompare(choice.popup, "visible", false);
        compare(choice.currentIndex, 81);
        compare(window.activations, 1);
    }

    Component {
        id: customOption
        ShellItemDelegate {
            required property int index
            required property string modelData
            width: ListView.view.width
            text: "Choice " + modelData
            implicitHeight: 48
        }
    }

    function test_customDelegateAndScroll() {
        preferences.controlStyle = "structured";
        const window = openWindow();
        const choice = window.choice;
        choice.delegate = customOption;
        choice.model = Array.from({ length: 50 }, (_, i) => String(i));
        choice.currentIndex = 0;
        mouseClick(choice);
        tryCompare(choice.popup, "opened", true);
        const list = choice.popup.contentItem;
        const scroll = list.ScrollBar.vertical;
        verify(scroll.visible);
        compare(list.itemAtIndex(0).text, "Choice 0");
        verify(choice.popup.rightPadding > choice.popup.leftPadding);
        mouseDrag(scroll, scroll.width / 2, 10, 0, 130);
        tryVerify(() => list.contentY > 100);
        const option = list.itemAt(12, list.contentY + 80);
        verify(option !== null);
        const index = option.index;
        mouseClick(option);
        tryCompare(choice.popup, "visible", false);
        compare(choice.currentIndex, index);
        compare(window.activations, 1);
    }

    function test_shellRetainsItsOriginalMenu() {
        preferences.controlStyle = "fluid";
        const window = openWindow({ settings: false });
        const choice = window.choice;
        mouseClick(choice);
        tryCompare(choice.popup, "opened", true);
        const list = choice.popup.contentItem;
        verify(!list.ScrollBar.vertical.visible && list.ScrollIndicator.vertical.visible);
        const selected = list.itemAtIndex(1);
        compare(selected.background.radius, ControlMetrics.fieldRadius);
        compare(selected.palette.text, ShellTheme.onSurface);
        compare(choice.indicator.scale, 1);
    }
}
