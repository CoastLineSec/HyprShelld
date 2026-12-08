import QtQuick
import QtTest
import "../../src/bard" as Bard

TestCase {
    id: testCase
    name: "BarRevealLease"
    when: windowShown

    Component {
        id: leaseComponent
        Bard.BarRevealLease { autoHideEnabled: true }
    }

    Component {
        id: inputComponent
        Bard.BarRevealInput {
            width: 40
            height: 20
            property int tapCount: 0
            onTouchTapped: ++tapCount
        }
    }

    function test_touchHoldOnlyForTouchscreenTaps() {
        const input = createTemporaryObject(inputComponent, testCase.Window.window.contentItem);
        mouseMove(input, 10, 10);
        verify(input.edgeHovered);
        mouseClick(input, 10, 10);
        compare(input.tapCount, 0);
        mouseMove(input, 50, 25);
        verify(!input.edgeHovered);

        const touch = touchEvent(input);
        touch.press(0, input, 10, 10).commit();
        verify(input.edgeHovered);
        touch.release(0, input, 10, 10).commit();
        compare(input.tapCount, 1);
        verify(!input.edgeHovered);
    }

    function makeLease(gap) {
        return createTemporaryObject(leaseComponent, testCase.Window.window.contentItem,
                                     {floatingGap: gap});
    }

    function test_attachedBarUsesStandardDelay() {
        const lease = makeLease(0);
        lease.edgeHovered = true;
        verify(lease.revealed);
        lease.edgeHovered = false;
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_slowCrossingKeepsBarVisible() {
        const lease = makeLease(32);
        lease.edgeHovered = true;
        lease.edgeHovered = false;
        compare(lease.delayInterval, 890);
        wait(650);
        verify(lease.revealed);
        lease.bodyHovered = true;
        wait(300);
        verify(lease.revealed);
        lease.bodyHovered = false;
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_leavingGapWithoutReachingBarIsBounded() {
        const lease = makeLease(32);
        lease.edgeHovered = true;
        lease.edgeHovered = false;
        verify(lease.revealed);
        tryVerify(() => !lease.revealed, 1200);
    }

    function test_popoutPinsBarAndRestoresStandardDelay() {
        const lease = makeLease(32);
        lease.edgeHovered = true;
        lease.edgeHovered = false;
        lease.popoutActive = true;
        wait(300);
        verify(lease.revealed);
        lease.popoutActive = false;
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_enableWhileUsingBarKeepsDismissalDelay() {
        const lease = makeLease(32);
        lease.bodyHovered = true;
        lease.autoHideEnabled = false;
        lease.autoHideEnabled = true;
        verify(lease.revealed);
        lease.bodyHovered = false;
        verify(lease.revealed);
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_pointerHistoryWhileAlwaysVisibleDoesNotReveal() {
        const lease = makeLease(32);
        lease.autoHideEnabled = false;
        lease.bodyHovered = true;
        lease.bodyHovered = false;
        lease.autoHideEnabled = true;
        verify(!lease.revealed);
    }

    function test_disabledAndEdgeChangeClearLease() {
        const lease = makeLease(32);
        lease.edgeHovered = true;
        lease.edgeHovered = false;
        lease.autoHideEnabled = false;
        verify(!lease.revealed);
        lease.autoHideEnabled = true;
        lease.edgeHovered = true;
        lease.reset();
        verify(!lease.revealed);
    }
}
