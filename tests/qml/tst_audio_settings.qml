pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "AudioSettings"
    when: windowShown

    component Endpoint: QtObject {
        property bool available: true
        property string selectedDevice: "desk"
        property int volume: 51
        property int maximumVolume: 150
        property bool muted: false
        property bool devicePending: false
        property string deviceError: ""
        property var calls: []
        function selectDevice(token) { calls = ["default", token]; }
        function toggleMute() { calls = ["mute"]; }
        function setVolume(volume) { calls = ["volume", volume]; }
    }

    Component {
        id: fixture
        Window {
            id: window
            width: 600
            height: 700
            visible: true
            readonly property alias page: page
            readonly property alias service: service
            Endpoint { id: speaker }
            Endpoint { id: microphone; selectedDevice: "mic"; maximumVolume: 100 }
            QtObject {
                id: service
                property bool available: true
                property bool pending: false
                property string error: ""
                property bool showVirtualDevices: false
                property bool monoEnabled: false
                property bool monoAvailable: true
                property string serverName: "PulseAudio"
                property var outputs: [
                    { token: "desk", originalName: "USB Audio", alias: "Desk", selected: true, hidden: false, virtualDevice: false, maximum: 150 },
                    { token: "bridge", originalName: "Studio bridge", alias: "", selected: false, hidden: false, virtualDevice: true, maximum: 100 },
                    { token: "hdmi", originalName: "Display", alias: "", selected: false, hidden: true, virtualDevice: false, maximum: 105 }
                ]
                property var inputs: [
                    { token: "mic", originalName: "Microphone", alias: "", selected: true, hidden: false, virtualDevice: false, maximum: 100 }
                ]
                property var cards: [{ token: "card", label: "USB Audio", disabled: false }]
                property var calls: []
                function setDeviceAlias(input, token, alias) { calls = ["alias", input, token, alias]; return true; }
                function setDeviceHidden(input, token, hidden) { calls = ["hide", input, token, hidden]; return true; }
                function setOutputMaximum(token, maximum) { calls = ["maximum", token, maximum]; return true; }
                function setShowVirtualDevices(show) { calls = ["virtual", show]; return true; }
                function setCardEnabled(token, enabled) { calls = ["card", token, enabled]; return true; }
                function setMonoEnabled(enabled) { calls = ["mono", enabled]; return true; }
                function refresh() { calls = ["refresh"]; }
            }
            Settings.AudioSettingsPage {
                id: page
                anchors.fill: parent
                settings: service
                inputClient: microphone
                outputClient: speaker
            }
        }
    }

    function setup() {
        const window = createTemporaryObject(fixture, null);
        verify(window);
        waitForRendering(window.page);
        return window;
    }
    function field(window, name) {
        const item = findChild(window.page, name);
        verify(item, "Missing " + name);
        return item;
    }
    function test_deviceVisibilityAndRouteAreIndependent() {
        const window = setup();
        compare(findChild(window.page, "rename-bridge"), null);
        field(window, "showVirtualAudioControl").click();
        compare(window.service.calls, ["virtual", true]);
        compare(field(window, "showVirtualAudioControl").checked, false);
        window.service.showVirtualDevices = true;
        field(window, "select-bridge").click();
        compare(window.page.outputClient.calls, ["default", "bridge"]);
        field(window, "hide-mic").click();
        compare(window.service.calls, ["hide", true, "mic", true]);
        field(window, "outputHiddenDevices").click();
        field(window, "restore-hdmi").click();
        compare(window.service.calls, ["hide", false, "hdmi", false]);
        compare(window.page.inputClient.calls, []);
    }
    function test_aliasRestoresOriginalAndValidatesLiveToken() {
        const window = setup();
        field(window, "rename-desk").click();
        const dialog = field(window, "audioRenameDialog");
        tryCompare(dialog, "opened", true);
        const edit = field(window, "audioAliasField");
        compare(edit.text, "Desk");
        edit.text = "";
        field(window, "audioAliasSave").click();
        compare(window.service.calls, ["alias", false, "desk", ""]);
        window.page.editName(true, "mic");
        tryCompare(dialog, "opened", true);
        edit.text = "  Podcast mic  ";
        keyClick(Qt.Key_Return);
        compare(window.service.calls, ["alias", true, "mic", "Podcast mic"]);
        window.page.editName(true, "mic");
        edit.text = "New name";
        window.service.inputs = [];
        verify(!field(window, "audioAliasSave").enabled);
    }
    function test_conflictingRenamePreservesDraft() {
        const window = setup();
        window.page.editName(false, "desk");
        const edit = field(window, "audioAliasField");
        edit.text = "External speakers";
        window.service.outputs = [Object.assign({}, window.service.outputs[0], {alias: "New alias"})];
        verify(!field(window, "audioAliasSave").enabled);
        compare(edit.text, "External speakers");
        compare(window.service.calls, []);
    }
    function test_limitsAndMasterControls() {
        const window = setup();
        const maximum = field(window, "maximum-desk");
        compare(maximum.from, 100);
        compare(maximum.to, 200);
        compare(maximum.stepSize, 5);
        maximum.forceActiveFocus();
        keyClick(Qt.Key_Up);
        compare(window.service.calls, ["maximum", "desk", 155]);
        compare(maximum.value, 150);
        compare(field(window, "outputLevel").to, 150);
        compare(field(window, "inputLevel").to, 100);
        field(window, "inputMute").click();
        compare(window.page.inputClient.calls, ["mute"]);
        compare(window.page.outputClient.calls, []);
    }
    function test_cardRequiresConfirmationAndDisconnectCancels() {
        const window = setup();
        const trigger = field(window, "profile-card");
        trigger.click();
        const dialog = field(window, "disableAudioCardDialog");
        tryCompare(dialog, "opened", true);
        compare(window.service.calls, []);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        trigger.click();
        field(window, "confirmDisableAudioCard").click();
        compare(window.service.calls, ["card", "card", false]);
        window.service.cards = [{token: "card", label: "USB Audio", disabled: true}];
        field(window, "profile-card").click();
        compare(window.service.calls, ["card", "card", true]);
        window.service.cards = [{token: "card", label: "USB Audio", disabled: false}];
        field(window, "profile-card").click();
        window.service.cards = [];
        verify(!field(window, "confirmDisableAudioCard").enabled);
    }
    function test_compactLayoutAndDisconnectedServer() {
        const window = setup();
        window.width = 345;
        window.service.serverName = "";
        const notice = field(window, "audioServerStatus");
        verify(notice.text.includes("PulseAudio"));
        verify(field(window, "showVirtualAudioControl").enabled);
        for (const name of ["outputLevel", "maximum-desk", "showVirtualAudioControl", "rename-desk", "hide-desk"]) {
            const control = field(window, name);
            const x = control.mapToItem(window.page, 0, 0).x;
            verify(x >= 0 && x + control.width <= window.page.width, name + " fits the narrow page");
        }
        window.service.pending = true;
        verify(!field(window, "rename-desk").enabled);
        verify(!field(window, "showVirtualAudioControl").enabled);
    }

    function test_capabilitiesAndUnavailableService() {
        const window = setup();
        field(window, "monoAudioControl").click();
        compare(window.service.calls, ["mono", true]);
        window.service.monoAvailable = false;
        verify(!field(window, "monoAudioControl").enabled);
        window.service.available = false;
        verify(!field(window, "showVirtualAudioControl").enabled);
        verify(!field(window, "rename-desk").enabled);
        field(window, "retryAudioSettings").click();
        compare(window.service.calls, ["refresh"]);
    }
}
