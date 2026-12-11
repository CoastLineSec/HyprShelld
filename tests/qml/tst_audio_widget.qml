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
        property real decibels: NaN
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
        client.decibels = NaN;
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

    function test_percentageStaysTogetherOnANarrowSideBar() {
        const buttonFace = createTemporaryObject(button, testCase, {edge: "right", width: 32,
            displaySettings: {showLevel: true, layout: "stacked", emphasis: "value", unit: "percent"}});
        client.volume = 79;
        const label = findChild(buttonFace, "audioFaceValue");
        compare(label.text, "79%");
        verify(label.contentWidth <= label.width + 1 && !label.truncated);
    }

    function test_readoutTracksConfiguredGain() {
        const b = createTemporaryObject(button, testCase);
        const label = findChild(b, "audioFaceValue");
        verify(!label.visible);
        compare(b.implicitWidth, 40);
        b.displaySettings = {showLevel: true, unit: "decibels"};
        compare(label.text, "45%");
        client.decibels = -20.83;
        compare(label.text, (-20.8).toLocaleString(Qt.locale(), "f", 1) + " dB");
        client.muted = true;
        verify(b.Accessible.description.includes(label.text));
        verify(b.Accessible.description.includes("Muted"));
        b.microphone = true;
        verify(b.Accessible.description.includes("Microphone muted"));
        client.volume = 0;
        client.decibels = -144.4;
        compare(label.text, (-144.4).toLocaleString(Qt.locale(), "f", 1) + " dB");
        client.decibels = -Infinity;
        compare(label.text, "−∞ dB");
        client.decibels = -0.01;
        compare(label.text, (0).toLocaleString(Qt.locale(), "f", 1) + " dB");
        client.decibels = 6.05;
        compare(label.text, "+" + (6.1).toLocaleString(Qt.locale(), "f", 1) + " dB");
        client.available = false;
        compare(label.text, "—");
        b.muteControl = true;
        verify(!label.visible);
        compare(client.requests.length, 0);
    }

    function test_faceGeometry_data() {
        return [
            {tag: "top-inline", edge: "top", thickness: 40, layout: "inline", column: false, order: "icon-first"},
            {tag: "bottom-inline-reversed", edge: "bottom", thickness: 24, layout: "inline", column: false, order: "value-first"},
            {tag: "bottom-stacked", edge: "bottom", thickness: 24, layout: "stacked", column: true, order: "icon-first"},
            {tag: "top-stacked-reversed", edge: "top", thickness: 40, layout: "stacked", column: true, order: "value-first"},
            {tag: "left-wide", edge: "left", thickness: 96, layout: "inline", column: false, order: "value-first"},
            {tag: "right-stack", edge: "right", thickness: 40, layout: "stacked", column: true, order: "icon-first"},
            {tag: "left-narrow", edge: "left", thickness: 24, layout: "inline", column: true, order: "icon-first"},
            {tag: "right-narrow", edge: "right", thickness: 24, layout: "inline", column: true, order: "value-first"}
        ];
    }
    function test_faceGeometry(data) {
        const b = createTemporaryObject(button, testCase, {edge: data.edge});
        client.decibels = -146.2;
        const icon = findChild(b, "audioFaceIcon");
        const label = findChild(b, "audioFaceValue");
        if (b.vertical)
            b.width = data.thickness;
        else
            b.height = data.thickness;
        const widths = [];
        const sizes = [];
        for (const emphasis of ["icon", "equal", "value"]) {
            b.displaySettings = {showLevel: true, unit: "decibels", order: data.order, layout: data.layout, emphasis: emphasis};
            wait(0);
            const first = data.order === "icon-first" ? icon : label;
            const second = data.order === "icon-first" ? label : icon;
            verify(data.column ? first.y + first.height <= second.y + 0.01
                               : first.x + first.width <= second.x + 0.01);
            for (const item of [icon, label]) {
                const a = item.mapToItem(b, 0, 0);
                const z = item.mapToItem(b, item.width, item.height);
                verify(a.x >= -1 && a.y >= -1 && z.x <= b.width + 1 && z.y <= b.height + 1);
            }
            verify(label.contentWidth <= label.width + 1);
            verify(label.contentHeight <= label.height + 1);
            verify(!label.truncated && label.rotation === 0);
            widths.push(icon.width);
            sizes.push(label.font.pixelSize);
        }
        verify(widths[0] > widths[1] && widths[1] > widths[2]);
        verify(sizes[0] < sizes[1] && sizes[1] < sizes[2]);
        mouseClick(b, b.width / 2, b.height / 2, Qt.MiddleButton);
        mouseWheel(b, b.width / 2, b.height / 2, 0, 120);
        compare(client.requests, ["mute", "adjust 5"]);
    }

    function test_stackAlignmentWithinWidget_data() {
        return [
            {tag: "top-short-mic", mic: true, edge: "top", width: 136, height: 24, layout: "stacked", rtl: false},
            {tag: "bottom-rtl-speaker", mic: false, edge: "bottom", width: 136, height: 48, layout: "stacked", rtl: true},
            {tag: "left-forced-mic", mic: true, edge: "left", width: 24, height: 86, layout: "inline", rtl: true},
            {tag: "right-wide-speaker", mic: false, edge: "right", width: 96, height: 86, layout: "stacked", rtl: false}
        ];
    }

    function test_stackAlignmentWithinWidget(data) {
        const b = createTemporaryObject(button, testCase, {microphone: data.mic, edge: data.edge,
            width: data.width, height: data.height});
        b.LayoutMirroring.enabled = data.rtl;
        b.LayoutMirroring.childrenInherit = true;
        client.decibels = -16.5;
        const icon = findChild(b, "audioFaceIcon");
        const value = findChild(b, "audioFaceValue");
        const inset = b.vertical ? 1 : 6;
        for (const order of ["value-first", "icon-first"]) {
            for (const alignment of ["left", "center", "right"]) {
                b.displaySettings = {showLevel: true, layout: data.layout, order: order,
                    emphasis: "icon", unit: "decibels", stackAlignment: alignment};
                verify(b.stackedReadout);
                const f = alignment === "left" ? 0 : alignment === "right" ? 1 : 0.5;
                compare(value.effectiveHorizontalAlignment,
                    f === 0 ? Text.AlignLeft : f === 1 ? Text.AlignRight : Text.AlignHCenter);
                for (const row of [icon, value])
                    fuzzyCompare(row.mapToItem(b, row.width * f, 0).x, inset + f * (b.width - 2 * inset), 0.51);
                verify(order === "value-first" ? value.y < icon.y : icon.y < value.y);
                verify(value.contentWidth <= value.width + 1 && !value.truncated);
            }
        }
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
