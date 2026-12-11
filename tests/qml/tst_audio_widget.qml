pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "AudioWidget"
    when: windowShown
    visible: true
    width: 520
    height: 450

    QtObject {
        id: client
        property bool available: true
        property int volume: 45
        property bool muted: false
        property bool devicePending: false
        property string deviceError: ""
        property string selectedDevice: "desk"
        property var devices: []
        property var requests: []
        function toggleMute() { requests.push("mute"); }
        function adjustVolume(delta) { requests.push("adjust " + delta); }
        function setVolume(level) { requests.push("volume " + level); }
        function selectDevice(token) { requests.push("select " + token); }
        function refreshDevices() { requests.push("refresh"); }
    }

    function init() {
        client.available = true;
        client.volume = 45;
        client.muted = false;
        client.devicePending = false;
        client.deviceError = "";
        client.selectedDevice = "desk";
        client.devices = [{token: "desk", label: "Desk speakers"},
                          {token: "headphones", label: "Headphones"}];
        client.requests = [];
    }

    Component {
        id: button
        AudioButton {
            audio: client
            property int openings: 0
            onClicked: ++openings
        }
    }
    Component {
        id: popout
        AudioPanel { audio: client }
    }

    function test_quickControls() {
        const control = createTemporaryObject(button, testCase);
        compare(control.status, "Volume 45%");
        mouseClick(control);
        compare(control.openings, 1);
        mouseClick(control, 20, 20, Qt.MiddleButton);
        mouseWheel(control, 20, 20, 0, 120);
        mouseWheel(control, 20, 20, 0, -240);
        mouseWheel(control, 20, 20, 120, 0);
        compare(client.requests, ["mute", "adjust 5", "adjust -10"]);
        compare(control.openings, 1);
        client.muted = true;
        compare(control.status, "Muted · 45%");
        client.available = false;
        compare(control.status, "No audio output");
        mouseClick(control, 20, 20, Qt.MiddleButton);
        mouseWheel(control, 20, 20, 0, 120);
        compare(client.requests.length, 3);
        mouseClick(control);
        compare(control.openings, 2);
        control.enabled = false;
        client.available = true;
        mouseClick(control);
        mouseWheel(control, 20, 20, 0, 120);
        compare(control.openings, 2);
        compare(client.requests.length, 3);
    }

    function test_levelAndMuteFollowObservedState() {
        const panel = createTemporaryObject(popout, testCase);
        const slider = findChild(panel, "audioSlider");
        const percent = findChild(panel, "audioPercentage");
        compare(slider.value, 45);
        mouseClick(findChild(panel, "audioMute"));
        compare(client.requests, ["mute"]);
        compare(percent.text, "45%");
        client.muted = true;
        client.volume = 131;
        compare(slider.value, 100);
        compare(percent.text, "Muted · 131%");
        client.muted = false;
        compare(percent.text, "131%");
        compare(percent.color, ShellTheme.warning);
        compare(client.requests, ["mute"]);
        client.volume = 12;
        mouseClick(slider, slider.width / 2, slider.height / 2);
        tryCompare(client, "requests", ["mute", "volume 50"]);
        client.volume = 50;
        compare(slider.value, 50);
    }

    function test_dragDoesNotFollowAnotherDevice() {
        const panel = createTemporaryObject(popout, testCase);
        const slider = findChild(panel, "audioSlider");
        mousePress(slider, slider.width * 0.45, 20);
        mouseMove(slider, slider.width * 0.7, 20);
        tryVerify(() => client.requests.length > 0);
        const sent = client.requests.length;
        client.selectedDevice = "headphones";
        client.volume = 24;
        mouseMove(slider, slider.width * 0.85, 20);
        mouseRelease(slider, slider.width * 0.85, 20);
        wait(65);
        compare(client.requests.length, sent);
        compare(slider.value, 24);
    }

    function test_pendingAndUnplug() {
        const panel = createTemporaryObject(popout, testCase);
        const list = findChild(panel, "audioOutputs");
        tryVerify(() => !!list.itemAtIndex(1));
        const first = list.itemAtIndex(0);
        const second = list.itemAtIndex(1);
        verify(first.checked && !second.checked);
        mouseClick(first);
        compare(client.requests, []);
        mouseClick(second);
        compare(client.requests, ["select headphones"]);
        verify(first.checked && !second.checked);
        client.devicePending = true;
        verify(!findChild(panel, "audioSlider").enabled);
        mouseClick(second);
        compare(client.requests.length, 1);
        client.devicePending = false;
        client.selectedDevice = "headphones";
        verify(second.checked && !first.checked);
        client.devices = [];
        client.selectedDevice = "";
        client.available = false;
        tryVerify(() => findChild(panel, "audioEmpty").visible);
        verify(!findChild(panel, "audioMute").enabled);
        client.deviceError = "Could not read outputs.";
        const retry = findChild(panel, "audioRetry");
        verify(retry.visible);
        mouseClick(retry);
        compare(client.requests, ["select headphones", "refresh"]);
    }

    function test_keyboardAndLongNames() {
        const items = [];
        for (let i = 0; i < 12; ++i)
            items.push({token: String(i), label: "<b>Output</b> " + "full name ".repeat(7) + i});
        client.devices = items;
        client.selectedDevice = "9";
        const panel = createTemporaryObject(popout, testCase, {width: 240});
        const list = findChild(panel, "audioOutputs");
        tryCompare(list, "currentIndex", 9);
        tryVerify(() => !!list.itemAtIndex(9));
        verify(list.contentHeight > list.height);
        const label = list.itemAtIndex(9).contentItem;
        compare(label.textFormat, Text.PlainText);
        verify(label.truncated);
        list.forceActiveFocus();
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(client.requests, ["select 10"]);
        compare(client.selectedDevice, "9");
        client.devices = items.slice(0, 1);
        client.selectedDevice = "0";
        tryCompare(list, "currentIndex", 0);
        tryCompare(list, "contentY", 0);
    }
}
