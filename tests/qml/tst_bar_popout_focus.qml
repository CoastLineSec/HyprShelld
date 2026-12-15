import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Window
import QtTest
import "../../src/bard" as Bard

TestCase {
    id: testCase
    name: "BarPopoutFocus"
    when: windowShown

    Item { id: first }
    Item { id: second }
    Component {
        id: fixture
        Bard.BarPopoutFocus {
            property int dismissals: 0
            trigger: first
            focused: false
            panel: null
            pointerInsidePanelOrBar: true
            interval: 40
            onDismissRequested: ++dismissals
        }
    }

    Component {
        id: menuFixture
        Window {
            width: 300
            height: 260
            visible: true
            property alias picker: picker
            property alias guard: guard
            Item {
                id: panelBody
                HoverHandler { id: hover }
                anchors.fill: parent
                Basic.ComboBox {
                    id: picker
                    x: 16
                    y: 16
                    width: 200
                    model: ["All drives", "nvme0n1", "sda"]
                }
            }
            Bard.BarPopoutFocus {
                id: guard
                property int dismissals: 0
                trigger: picker
                panel: panelBody
                focused: true
                pointerInsidePanelOrBar: hover.hovered
                onDismissRequested: ++dismissals
            }
        }
    }

    function test_menuHoverStaysInsidePanel() {
        const win = createTemporaryObject(menuFixture, null);
        const picker = win.picker;
        const guard = win.guard;
        waitForRendering(win.contentItem);
        mouseMove(picker, 20, 12);
        tryVerify(() => guard.pointerInside && guard.acquired);
        mouseClick(picker);
        tryCompare(picker.popup, "opened", true);
        const menu = picker.popup.contentItem;
        mouseMove(menu, 20, 14);
        wait(guard.interval + 50);
        verify(guard.pointerInside);
        compare(guard.dismissals, 0);
        mouseClick(menu, 20, 14);
        tryCompare(picker.popup, "visible", false);
        // Qt can restore panel hover on a later frame after the overlay closes.
        // Check beyond the same handoff delay that the bar and frame use.
        wait(guard.interval + 50);
        verify(guard.pointerInside);
        compare(guard.dismissals, 0);
        guard.focused = false;
        tryCompare(guard, "dismissals", 1);
    }

    function test_focusMustBeAcquiredBeforeDismissal() {
        const panel = createTemporaryObject(fixture, testCase);
        verify(panel.needsFocus);
        wait(100);
        compare(panel.dismissals, 0);
        panel.focused = true;
        verify(!panel.needsFocus);
        panel.focused = false;
        verify(!panel.needsFocus);
        tryCompare(panel, "dismissals", 1);
        verify(!panel.needsFocus);
    }

    function test_clickFocusAndGapCrossing() {
        const panel = createTemporaryObject(fixture, testCase);
        panel.focused = true;
        panel.pointerInsidePanelOrBar = false;
        verify(panel.running);
        panel.pointerInsidePanelOrBar = true;
        verify(!panel.running);
        panel.pointerInsidePanelOrBar = false;
        tryCompare(panel, "dismissals", 1);
        verify(!panel.needsFocus);
    }

    function test_transientLossAndReplacement() {
        const panel = createTemporaryObject(fixture, testCase);
        panel.focused = true;
        panel.focused = false;
        verify(panel.running);
        panel.focused = true;
        verify(!panel.running);
        panel.focused = false;
        panel.trigger = second;
        verify(panel.needsFocus);
        verify(!panel.running);
        panel.focused = true;
        panel.focused = false;
        panel.trigger = null;
        verify(!panel.running);
        verify(!panel.needsFocus);
        wait(100);
        compare(panel.dismissals, 0);
    }
}
