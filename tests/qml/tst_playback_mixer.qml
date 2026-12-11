pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: suite
    name: "PlaybackMixer"
    when: windowShown
    visible: true
    width: 400
    height: 440

    property int opened: 0
    ListModel {
        id: apps
        property string error: ""
        property bool loading: false
        property var actions: []
        function setVolume(token, level) { actions = actions.concat(["level " + token + " " + level]); }
        function setMuted(token, value) { actions = actions.concat(["mute " + token + " " + value]); }
        function refresh() { actions = actions.concat(["refresh"]); }
    }
    Component {
        id: panel
        AudioPanel {
            audio: ({available: true, volume: 63, muted: false, devicePending: false,
                deviceError: "", devices: [{token: "desk", label: "Speakers"}], selectedDevice: "desk"})
            playbackContent: Component {
                PlaybackMixer {
                    client: apps
                    Component.onCompleted: ++suite.opened
                }
            }
        }
    }
    function init() {
        apps.clear();
        apps.error = "";
        apps.actions = [];
        apps.append({token: "music", label: "Music", volume: 43, muted: true});
        apps.append({token: "browser", label: "Browser", volume: 83, muted: false});
        opened = 0;
    }
    function test_applicationPageFollowsPanelLifetime() {
        const p = createTemporaryObject(panel, suite);
        const change = findChild(p, "audioPageSwitch");
        compare(opened, 0);
        compare(change.text, "Applications");
        mouseClick(change);
        tryCompare(suite, "opened", 1);
        compare(change.text, "Outputs");
        const list = findChild(p, "playbackApps");
        tryVerify(() => !!list.itemAtIndex(1));
        const mute = findChild(p, "playbackMute-music");
        const gain = findChild(p, "playbackVolume-browser");
        compare(mute.Accessible.name, "Unmute Music");
        compare(gain.value, 83);
        mouseClick(mute);
        mouseClick(gain, gain.width / 2, gain.height / 2);
        tryCompare(apps, "actions", ["mute music false", "level browser 50"]);
        apps.remove(0);
        tryCompare(list, "count", 1);
        tryVerify(() => !findChild(p, "playbackMute-music"));
        mouseClick(change);
        tryVerify(() => !findChild(p, "playbackApps"));
        mouseClick(change);
        tryCompare(suite, "opened", 2);
        p.enabled = false;
        tryVerify(() => !findChild(p, "playbackApps"));
        p.enabled = true;
        verify(!p.applicationsPage);
    }
    function test_keyboardCanReachOffscreenApplications() {
        for (let i = 0; i < 8; ++i)
            apps.append({token: "app" + i, label: "App " + i, volume: 40, muted: false});
        const p = createTemporaryObject(panel, suite);
        mouseClick(findChild(p, "audioPageSwitch"));
        const list = findChild(p, "playbackApps");
        verify(waitForRendering(list));
        list.forceActiveFocus();
        for (let i = 0; i < 9; ++i)
            keyClick(Qt.Key_Down);
        tryCompare(list, "currentIndex", 9);
        keyClick(Qt.Key_Space);
        compare(apps.actions, ["mute app7 true"]);
        keyClick(Qt.Key_Return);
        const gain = findChild(p, "playbackVolume-app7");
        tryCompare(gain, "activeFocus", true);
        keyClick(Qt.Key_Right);
        tryCompare(apps, "actions", ["mute app7 true", "level app7 41"]);
    }
    function test_microphoneDoesNotLoadPlayback() {
        const p = createTemporaryObject(panel, suite, {microphone: true});
        verify(!findChild(p, "audioPageSwitch").visible);
        p.applicationsPage = true;
        compare(opened, 0);
    }
}
