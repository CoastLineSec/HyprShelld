import QtQuick
import QtTest
import "../../src/bard" as Bard

TestCase {
    id: testCase
    name: "BarStartupReveal"
    when: windowShown

    Component {
        id: fixtureComponent

        Item {
            id: fixture
            property bool savedAutoHide: true
            property alias reporter: fakeReporter
            property alias gate: gate
            visible: !savedAutoHide || gate.active
            width: 100
            height: 24

            QtObject {
                id: fakeReporter
                signal contextChecked(bool available)
                signal finished(bool delivered)
            }
            Bard.BarStartupReveal {
                id: gate
                reporter: fakeReporter
            }
        }
    }

    function makeFixture() {
        return createTemporaryObject(fixtureComponent, testCase.Window.window.contentItem);
    }

    function test_delayedDiscoveryWithSavedAutoHide() {
        const fixture = makeFixture();
        verify(fixture !== null);
        compare(fixture.gate.minimumDuration, 250);
        compare(fixture.gate.reportTimeout, 10000);
        fixture.gate.firstFramePresented = true;
        // Discovery later than the former 250ms grace must still observe a
        // visible, already rendered bar and be allowed to report its frame.
        wait(350);
        verify(fixture.visible);
        fixture.reporter.contextChecked(true);
        verify(fixture.visible);
        fixture.reporter.finished(true);
        tryVerify(() => !fixture.visible);
    }

    function test_missingContextWaitsForFirstFrameAndMinimum() {
        const fixture = makeFixture();
        fixture.gate.minimumDuration = 40;
        fixture.reporter.contextChecked(false);
        wait(60);
        verify(fixture.visible);
        fixture.gate.firstFramePresented = true;
        verify(fixture.visible);
        tryVerify(() => !fixture.visible);
    }

    function test_failedDeliveryReleasesReveal() {
        const fixture = makeFixture();
        fixture.gate.minimumDuration = 5;
        fixture.gate.firstFramePresented = true;
        fixture.reporter.contextChecked(true);
        wait(15);
        verify(fixture.visible);
        fixture.reporter.finished(false);
        tryVerify(() => !fixture.visible);
    }

    function test_deadlineBoundsUnfinishedReport() {
        const fixture = makeFixture();
        fixture.gate.minimumDuration = 5;
        fixture.gate.reportTimeout = 50;
        fixture.gate.firstFramePresented = true;
        fixture.reporter.contextChecked(true);
        tryVerify(() => !fixture.visible);
        verify(fixture.gate.reportResolved);
    }

    function test_alwaysVisiblePreferenceSurvivesResolution() {
        const fixture = makeFixture();
        fixture.savedAutoHide = false;
        fixture.gate.minimumDuration = 5;
        fixture.gate.firstFramePresented = true;
        fixture.reporter.contextChecked(false);
        tryVerify(() => !fixture.gate.active);
        verify(fixture.visible);
    }
}
