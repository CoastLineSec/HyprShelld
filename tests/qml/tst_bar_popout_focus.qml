import QtQuick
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
            pointerInside: true
            interval: 40
            onDismissRequested: ++dismissals
        }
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
        panel.pointerInside = false;
        verify(panel.running);
        panel.pointerInside = true;
        verify(!panel.running);
        panel.pointerInside = false;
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
