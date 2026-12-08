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

    function makeLease(gap) {
        return createTemporaryObject(leaseComponent, testCase.Window.window.contentItem,
                                     {floatingGap: gap});
    }

    function test_attachedBarUsesStandardDelay() {
        const lease = makeLease(0);
        lease.setEdgeHovered(true);
        verify(lease.revealed);
        lease.setEdgeHovered(false);
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_slowCrossingKeepsBarVisible() {
        const lease = makeLease(32);
        lease.setEdgeHovered(true);
        lease.setEdgeHovered(false);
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
        lease.setEdgeHovered(true);
        lease.setEdgeHovered(false);
        verify(lease.revealed);
        tryVerify(() => !lease.revealed, 1200);
    }

    function test_popoutPinsBarAndRestoresStandardDelay() {
        const lease = makeLease(32);
        lease.setEdgeHovered(true);
        lease.setEdgeHovered(false);
        lease.popoutActive = true;
        wait(300);
        verify(lease.revealed);
        lease.popoutActive = false;
        compare(lease.delayInterval, 250);
        tryVerify(() => !lease.revealed);
    }

    function test_disabledAndEdgeChangeClearLease() {
        const lease = makeLease(32);
        lease.setEdgeHovered(true);
        lease.setEdgeHovered(false);
        lease.autoHideEnabled = false;
        verify(!lease.revealed);
        lease.autoHideEnabled = true;
        lease.setEdgeHovered(true);
        lease.reset();
        verify(!lease.revealed);
    }
}
