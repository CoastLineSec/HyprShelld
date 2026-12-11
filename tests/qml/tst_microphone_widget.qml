pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "MicrophoneWidget"
    when: windowShown
    visible: true
    width: 400
    height: 360

    QtObject {
        id: mic
        property bool available: true
        property bool muted: true
        property int volume: 35
        property bool devicePending: false
        property string deviceError: ""
        property string selectedDevice: "desk"
        property var devices: [{ token: "desk", label: "Desk microphone" },
                               { token: "usb", label: "USB headset" }]
        property var requests: []
        function adjustVolume(delta) { requests.push("gain " + delta); }
        function setVolume(level) { requests.push("set " + level); }
        function toggleMute() { requests.push("toggle"); }
        function selectDevice(token) { requests.push("select " + token); }
        function refreshDevices() { requests.push("refresh"); }
    }

    Component {
        id: button
        AudioButton { microphone: true; audio: mic }
    }
    Component {
        id: panel
        AudioPanel { microphone: true; audio: mic }
    }

    function init() {
        mic.requests = [];
        mic.available = true;
        mic.muted = true;
        mic.devicePending = false;
        mic.deviceError = "";
        mic.selectedDevice = "desk";
    }

    function test_barReportsMuteAndAdjustsOnlyGain() {
        const b = createTemporaryObject(button, testCase);
        compare(b.objectName, "microphoneButton");
        compare(b.Accessible.name, "Microphone");
        compare(b.status, "Microphone muted · 35%");
        mouseWheel(b, 20, 20, 0, 120);
        compare(mic.requests, ["gain 5"]);
        mouseClick(b, 20, 20, Qt.MiddleButton);
        compare(mic.requests, ["gain 5", "toggle"]);
        mic.muted = false;
        compare(b.status, "Microphone unmuted · 35%");
        mic.available = false;
        compare(b.status, "Choose a microphone");
        mouseClick(b, 20, 20, Qt.MiddleButton);
        mouseWheel(b, 20, 20, 0, -120);
        compare(mic.requests.length, 2);
    }

    function test_panelSelectsInputAndPreservesMuteDuringGainAdjustment() {
        const p = createTemporaryObject(panel, testCase);
        const list = findChild(p, "microphoneInputs");
        const mute = findChild(p, "microphoneMute");
        const slider = findChild(p, "microphoneSlider");
        compare(p.objectName, "microphonePanel");
        verify(!findChild(p, "audioOutputs"));
        compare(mute.Accessible.name, "Unmute microphone");
        compare(slider.Accessible.name, "Microphone gain");
        mouseClick(slider, slider.width / 2, slider.height / 2);
        tryCompare(mic, "requests", ["set 50"]);
        tryVerify(() => !!list.itemAtIndex(1));
        verify(waitForRendering(list));
        tryCompare(list, "currentIndex", 0);
        list.forceActiveFocus();
        tryCompare(list, "activeFocus", true);
        keyClick(Qt.Key_Down);
        tryCompare(list, "currentIndex", 1);
        keyClick(Qt.Key_Return);
        compare(mic.requests, ["set 50", "select usb"]);
        verify(list.itemAtIndex(0).checked && !list.itemAtIndex(1).checked);
        mic.devicePending = true;
        verify(!mute.enabled && !slider.enabled);
        mouseClick(mute);
        compare(mic.requests.length, 2);
        mic.selectedDevice = "usb";
        mic.devicePending = false;
        verify(list.itemAtIndex(1).checked);
        compare(mute.Accessible.name, "Unmute microphone");
        p.enabled = false;
        mouseClick(mute);
        compare(mic.requests.length, 2);
    }

    function test_canChooseMicrophoneWhenNoDefaultIsAvailable() {
        mic.available = false;
        mic.selectedDevice = "";
        const p = createTemporaryObject(panel, testCase);
        verify(!findChild(p, "microphoneSlider").enabled);
        const list = findChild(p, "microphoneInputs");
        tryVerify(() => !!list.itemAtIndex(0));
        mouseClick(list.itemAtIndex(0));
        compare(mic.requests, ["select desk"]);
    }

    function test_unavailableHasMicrophoneSpecificRecovery() {
        mic.available = false;
        mic.selectedDevice = "";
        const p = createTemporaryObject(panel, testCase);
        const devices = mic.devices;
        mic.devices = [];
        const b = createTemporaryObject(button, testCase);
        compare(b.status, "No microphone available");
        b.visible = false;
        tryVerify(() => findChild(p, "microphoneEmpty").visible);
        compare(findChild(p, "microphoneEmpty").text, "No microphones available");
        verify(!findChild(p, "microphoneMute").enabled);
        mic.deviceError = "Could not read inputs.";
        mouseClick(findChild(p, "microphoneRetry"));
        compare(mic.requests, ["refresh"]);
        mic.devices = devices;
    }
}
