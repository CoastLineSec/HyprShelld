pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "AudioOsd"
    visible: true
    when: windowShown
    width: 480
    height: 180

    QtObject {
        id: output
        property bool available: true
        property real volume: 40
        property bool muted: false
        signal feedbackRequested()
        signal feedbackCancelled()
    }
    Component {
        id: indicator
        VolumeIndicator {
            audio: output
            presentationAllowed: true
            reducedMotion: true
        }
    }

    function init() {
        output.available = true;
        output.volume = 40;
        output.muted = false;
    }

    function test_initialAndSilentUpdatesDoNotMapSurface() {
        const meter = createTemporaryObject(indicator, testCase);
        verify(!meter.active);
        compare(meter.holdDuration, 3000);
        output.volume = 75;
        output.muted = true;
        verify(!meter.active);
        output.feedbackRequested();
        verify(meter.active);
        compare(meter.levelText, "Muted");
        compare(meter.Accessible.name, "Audio muted");
        output.feedbackCancelled();
        verify(!meter.active);
        compare(meter.opacity, 0);
        verify(!meter.activeFocus);
    }

    function test_lossOfFocusAndLockNeverRedisplayOldFeedback() {
        const first = createTemporaryObject(indicator, testCase);
        const second = createTemporaryObject(indicator, testCase, {presentationAllowed: false});
        output.feedbackRequested();
        verify(first.active && !second.active);
        first.presentationAllowed = false;
        second.presentationAllowed = true;
        verify(!first.active && !second.active);
        output.feedbackRequested();
        verify(!first.active && second.active);
        second.presentationAllowed = false;
        output.feedbackRequested();
        second.presentationAllowed = true;
        verify(!first.active && !second.active);
        output.feedbackRequested();
        verify(second.active);
        output.available = false;
        verify(!second.active);
        output.available = true;
        verify(!second.active);
    }

    function test_burstRestartsTimerAndReducedMotionHidesImmediately() {
        const meter = createTemporaryObject(indicator, testCase, {holdDuration: 250});
        output.feedbackRequested();
        wait(150);
        output.volume = 51;
        output.feedbackRequested();
        wait(150);
        verify(meter.active);
        compare(meter.opacity, 1);
        compare(meter.levelText, "51%");
        tryCompare(meter, "active", false);
        compare(meter.opacity, 0);
    }

    function test_lockAndNewEventsInterruptFade() {
        const meter = createTemporaryObject(indicator, testCase, {holdDuration: 75, reducedMotion: false});
        output.feedbackRequested();
        tryVerify(() => meter.opacity > 0 && meter.opacity < 1);
        output.feedbackRequested();
        compare(meter.opacity, 1);
        tryVerify(() => meter.opacity > 0 && meter.opacity < 1);
        meter.presentationAllowed = false;
        compare(meter.opacity, 0);
        meter.presentationAllowed = true;
        verify(!meter.active);
    }

    function test_levelBounds_data() {
        return [0, 1, 49, 50, 99, 100, 135, 3276800, 4294967295].map(value => ({tag: String(value), value}));
    }
    function test_levelBounds(data) {
        const meter = createTemporaryObject(indicator, testCase, {width: 196});
        const track = findChild(meter, "volumeTrack");
        const fill = findChild(meter, "volumeFill");
        const label = findChild(meter, "volumeLevel");
        output.volume = data.value;
        output.feedbackRequested();
        verify(meter.active);
        compare(meter.boosted, data.value > 100);
        compare(label.text, data.value + "%");
        verify(track.width > 0 && track.x + track.width <= label.x);
        fuzzyCompare(fill.width, track.width * Math.min(100, data.value) / 100, 0.01);
        verify(fill.width <= track.width && fill.width >= 0);
        output.muted = true;
        output.feedbackRequested();
        verify(!meter.boosted);
        compare(label.text, "Muted");
    }
}
