pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "NetworkWidget"
    when: windowShown

    Component {
        id: fixture
        Window {
            visible: true
            width: 300
            height: 216
            property alias source: source
            property alias button: button
            property alias panel: panel
            QtObject {
                id: source
                property string kind: "wifi"
                property string connectionName: "<i>Guest Wi-Fi</i>"
                property string interfaceName: "wlan0"
                property int strength: 73
            }
            NetworkButton { id: button; network: source }
            NetworkPanel {
                id: panel
                anchors { top: button.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
                network: source
            }
        }
    }
    Component {
        id: chooserFixture
        Window {
            visible: true
            width: 348
            height: 424
            property alias panel: panel
            property alias wifi: wifi
            NetworkPanel {
                id: panel
                anchors.fill: parent
                network: ({kind: "disconnected"})
                wifi: wifi
            }
            QtObject {
                id: wifi
                property bool active: true
                property bool busy: false
                property string status: ""
                property string error: ""
                property var adapters: [{id: "wlan0", name: "Wireless", state: "Disconnected", connected: false}]
                property var networks: [
                    {id: "one", adapter: "wlan0", name: "<i>Garden</i>", security: "personal", strength: 72, saved: false, connected: false},
                    {id: "two", adapter: "wlan0", name: "Museum", security: "open", strength: 31, saved: false, connected: false},
                    {id: "three", adapter: "wlan0", name: "Office", security: "enterprise", strength: 90, saved: false, connected: false}
                ]
                property var radios: []
                property var wired: []
                property var savedNetworks: []
                property var action: []
                function setRadioEnabled(id, on) { action = ["radio", id, on]; }
                function setWiredConnected(id, on) { action = ["wired", id, on]; }
                function joinEnterprise(adapter, id, form) { action = [adapter, id, form.method, form.server, form.password.length]; busy = true; }
                function joinHidden(adapter, ssid, security, password) { action = ["hidden", adapter, ssid, security, password.length]; }
                function setAutoConnect(id, value) { action = ["auto", id, value]; }
                function forgetNetwork(id) { action = ["forget", id]; }
                property int scans: 0
                property int cancels: 0
                property var joined: []
                property string left: ""
                function scan(adapter) { scans++; }
                function join(adapter, id, secret) { joined = [adapter, id, secret.length]; busy = true; }
                function disconnectWifi(adapter) { left = adapter; busy = true; }
                function cancel() { cancels++; busy = false; }
            }
        }
    }

    function networkRow(item, id) {
        if (item.objectName === "wifiNetworkRow" && item.modelData.id === id)
            return item;
        for (const child of item.children) {
            const row = networkRow(child, id);
            if (row)
                return row;
        }
        return null;
    }

    function test_chooserConnectCancelDisconnect() {
        const w = createTemporaryObject(chooserFixture, null);
        tryCompare(w.wifi, "scans", 1);
        tryVerify(() => networkRow(w.panel, "one") !== null);
        verify(networkRow(w.panel, "three").enabled);
        const personal = networkRow(w.panel, "one");
        compare(personal.Accessible.name, "<i>Garden</i> · Password protected");
        mouseClick(personal);
        const password = findChild(w.panel, "wifiPassword");
        tryCompare(password, "visible", true);
        password.text = "fixture-only";
        mouseClick(findChild(w.panel, "wifiCancelPassword"));
        compare(password.text, "");
        compare(w.wifi.joined.length, 0);
        tryCompare(w.wifi, "scans", 1);
        tryVerify(() => networkRow(w.panel, "one")?.width > 0);
        waitForRendering(w.contentItem);
        mouseClick(networkRow(w.panel, "one"));
        tryCompare(password, "visible", true);
        password.text = "12345678";
        mouseClick(findChild(w.panel, "wifiConfirmJoin"));
        compare(w.wifi.joined, ["wlan0", "one", 8]);
        compare(password.text, "");
        mouseClick(findChild(w.panel, "wifiCancelOperation"));
        compare(w.wifi.cancels, 1);
        tryVerify(() => networkRow(w.panel, "two") !== null);
        mouseClick(networkRow(w.panel, "two"));
        compare(w.wifi.joined, ["wlan0", "two", 0]);
        w.wifi.busy = false;
        const connected = Object.assign({}, w.wifi.networks[1], {connected: true, saved: true});
        w.wifi.networks = [connected];
        tryVerify(() => networkRow(w.panel, "two")?.modelData.connected === true);
        mouseClick(networkRow(w.panel, "two"));
        compare(w.wifi.left, "wlan0");
    }

    function test_enterpriseSetup() {
        const w = createTemporaryObject(chooserFixture, null, {height: 900});
        tryVerify(() => networkRow(w.panel, "three")?.width > 0);
        const row = networkRow(w.panel, "three");
        row.forceActiveFocus();
        keyClick(Qt.Key_Space);
        tryVerify(() => findChild(w.panel, "enterpriseServer")?.visible === true);
        const submit = findChild(w.panel, "enterpriseConnect");
        verify(!submit.enabled);
        findChild(w.panel, "enterpriseServer").text = "auth.example.test";
        findChild(w.panel, "enterpriseCa").text = "/tmp/org.pem";
        findChild(w.panel, "enterpriseUser").text = "test";
        const secret = findChild(w.panel, "enterprisePassword");
        secret.text = "fixture-only";
        compare(secret.echoMode, TextInput.Password);
        verify(submit.enabled);
        submit.clicked();
        compare(w.wifi.action, ["wlan0", "three", "peap", "auth.example.test", 12]);
    }

    function test_passwordKeyboardAndClose() {
        const w = createTemporaryObject(chooserFixture, null);
        tryCompare(w.wifi, "scans", 1);
        tryVerify(() => networkRow(w.panel, "one")?.width > 0);
        waitForRendering(w.contentItem);
        networkRow(w.panel, "one").forceActiveFocus();
        keyClick(Qt.Key_Space);
        const password = findChild(w.panel, "wifiPassword");
        tryCompare(password, "activeFocus", true);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_Escape);
        tryCompare(password, "visible", false);
        compare(password.text, "");
        tryVerify(() => networkRow(w.panel, "one")?.width > 0);
        mouseClick(networkRow(w.panel, "one"));
        tryCompare(password, "activeFocus", true);
        for (let i = 0; i < 8; ++i)
            keyClick(Qt.Key_A);
        keyClick(Qt.Key_Return);
        compare(w.wifi.joined, ["wlan0", "one", 8]);
        w.panel.enabled = false;
        compare(w.wifi.cancels, 1);
    }

    function test_credentialDismissalAndHandoff() {
        const w = createTemporaryObject(chooserFixture, null);
        tryCompare(w.wifi, "scans", 1);
        tryVerify(() => networkRow(w.panel, "one")?.width > 0);
        waitForRendering(w.contentItem);
        mouseClick(networkRow(w.panel, "one"));
        const password = findChild(w.panel, "wifiPassword");
        tryCompare(password, "visible", true);
        password.text = "fixture-only";
        w.wifi.networks = [];
        tryCompare(password, "visible", false);
        compare(password.text, "");
        compare(w.wifi.joined.length, 0);
        let opens = 0;
        w.panel.settingsRequested.connect(() => ++opens);
        mouseClick(findChild(w.panel, "openNetworkSettings"));
        compare(opens, 1);
        const firewall = findChild(w.panel, "openFirewallSettings");
        verify(!firewall.visible);
        w.panel.settingsPage = true;
        verify(!findChild(w.panel, "openNetworkSettings").visible);
        let firewallOpens = 0;
        w.panel.firewallRequested.connect(() => ++firewallOpens);
        tryVerify(() => firewall.visible && firewall.width > 0);
        mouseClick(firewall);
        compare(firewallOpens, 1);
    }

    function test_credentialManagementIsSettingsOnly() {
        const w = createTemporaryObject(fixture, null, {width: 400, height: 480});
        verify(waitForRendering(w.contentItem));
        const button = findChild(w.panel, "openNetworkCredentials");
        verify(!button.visible);
        w.panel.settingsPage = true;
        tryVerify(() => button.visible && button.width > 0);
        let opens = 0;
        w.panel.credentialsRequested.connect(() => ++opens);
        verify(waitForRendering(button));
        mouseClick(button);
        compare(opens, 1);
    }

    function test_radiosWiredAndExternalChanges() {
        const w = createTemporaryObject(chooserFixture, null, {height: 800});
        w.wifi.adapters = [];
        w.wifi.radios = [{id: "radio1", name: "Wi-Fi", enabled: false, canToggle: true}];
        w.wifi.wired = [{id: "cable", name: "enp2s0", state: "Carrier", connected: false, canConnect: true}];
        const toggle = findChild(w.panel, "wifiRadio-radio1");
        tryVerify(() => toggle.width > 0);
        verify(visibleText(w.panel, "Wi-Fi is off."));
        waitForRendering(w.contentItem);
        mouseClick(toggle);
        compare(w.wifi.action, ["radio", "radio1", true]);
        verify(!toggle.checked);
        w.wifi.radios = [{id: "radio1", name: "Wi-Fi", enabled: true, canToggle: false}];
        tryVerify(() => findChild(w.panel, "wifiRadio-radio1").checked);
        verify(!findChild(w.panel, "wifiRadio-radio1").enabled);
        const cable = findChild(w.panel, "wiredConnection-cable");
        mouseClick(cable);
        compare(w.wifi.action, ["wired", "cable", true]);
        w.wifi.wired = [{id: "cable", name: "enp2s0", connected: true, canConnect: false}];
        const connected = findChild(w.panel, "wiredConnection-cable");
        compare(connected.Accessible.name, "Disconnect enp2s0");
        mouseClick(connected);
        compare(w.wifi.action, ["wired", "cable", false]);
    }

    function test_hiddenNetworkSubmissionAndSecrets() {
        const w = createTemporaryObject(chooserFixture, null, {height: 800});
        w.wifi.networks = [];
        w.wifi.adapters = [{id:"a", name:"wlan0"}, {id:"b", name:"wlan1", hiddenSecurityMode:"auto"}];
        tryVerify(() => findChild(w.panel, "openHiddenNetwork").width > 0);
        waitForRendering(w.contentItem);
        mouseClick(findChild(w.panel, "openHiddenNetwork"));
        const name = findChild(w.panel, "hiddenNetworkName");
        const secret = findChild(w.panel, "hiddenNetworkPassword");
        const join = findChild(w.panel, "joinHiddenNetwork");
        tryCompare(name, "activeFocus", true);
        verify(!join.enabled);
        name.text = "界".repeat(11);
        verify(!join.enabled);
        name.text = "  Hidden  ";
        secret.text = "fixture-only";
        findChild(w.panel, "hiddenNetworkSecurity").activated(1);
        compare(secret.text, "");
        name.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(w.wifi.action, ["hidden", "a", "  Hidden  ", "open", 0]);

        findChild(w.panel, "wifiAdapter").activated(1);
        waitForRendering(w.contentItem);
        mouseClick(findChild(w.panel, "openHiddenNetwork"));
        tryVerify(() => !findChild(w.panel, "hiddenNetworkSecurity").visible);
        findChild(w.panel, "hiddenNetworkName").text = "Native";
        findChild(w.panel, "hiddenNetworkPassword").text = "fixture-only";
        mouseClick(findChild(w.panel, "joinHiddenNetwork"));
        compare(w.wifi.action, ["hidden", "b", "Native", "auto", 12]);

        waitForRendering(w.contentItem);
        mouseClick(findChild(w.panel, "openHiddenNetwork"));
        findChild(w.panel, "hiddenNetworkPassword").text = "unsent";
        w.wifi.adapters = [{id: "a", name: "wlan0"}];
        tryVerify(() => !findChild(w.panel, "hiddenNetworkPassword"));
        waitForRendering(w.contentItem);
        mouseClick(findChild(w.panel, "openHiddenNetwork"));
        compare(findChild(w.panel, "hiddenNetworkPassword").text, "");
        tryCompare(findChild(w.panel, "hiddenNetworkName"), "activeFocus", true);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !findChild(w.panel, "hiddenNetworkName"));
    }

    function test_savedProfilesAndForgetConfirmation() {
        const w = createTemporaryObject(chooserFixture, null, {width: 348, height: 670});
        verify(!findChild(w.panel, "openSavedNetworks").visible);
        w.panel.settingsPage = true;
        w.wifi.savedNetworks = [
            {id: "office", name: "Office", autoConnect: true, connected: true},
            {id: "away", name: "<i>Cabin</i>", autoConnect: false}
        ];
        mouseClick(findChild(w.panel, "openSavedNetworks"));
        tryVerify(() => findChild(w.panel, "autoConnect-away")?.width > 0);
        const toggle = findChild(w.panel, "autoConnect-away");
        mouseClick(toggle);
        compare(w.wifi.action, ["auto", "away", true]);
        verify(!toggle.checked);
        mouseClick(findChild(w.panel, "forget-office"));
        verify(visibleText(w.panel, "Forget Office? This removes its saved settings and can disconnect this computer."));
        mouseClick(findChild(w.panel, "cancelForget-office"));
        compare(w.wifi.action, ["auto", "away", true]);
        mouseClick(findChild(w.panel, "forget-away"));
        w.wifi.savedNetworks = w.wifi.savedNetworks.slice(0, 1);
        verify(!findChild(w.panel, "confirmForget-away"));
        w.wifi.savedNetworks = w.wifi.savedNetworks.concat([{id:"other", name:"Office", autoConnect:false}]);
        tryVerify(() => findChild(w.panel, "forget-office").Accessible.name.includes("(office)"));
        verify(visibleText(w.panel, "Profile ID other"));
        mouseClick(findChild(w.panel, "forget-office"));
        mouseClick(findChild(w.panel, "confirmForget-office"));
        compare(w.wifi.action, ["forget", "office"]);
        mouseClick(findChild(w.panel, "backFromSavedNetworks"));
        tryVerify(() => findChild(w.panel, "openFirewallSettings").visible);
    }

    function visibleText(item, text) {
        if (!item.visible) return false;
        if (item.text === text) return true;
        return item.children.some(child => visibleText(child, text));
    }
    function test_connectionChanges() {
        const w = createTemporaryObject(fixture, null);
        const name = findChild(w.panel, "networkConnectionName");
        verify(w.button.summary.includes("Wi-Fi"));
        compare(name.textFormat, Text.PlainText);
        compare(name.text, "<i>Guest Wi-Fi</i>");
        verify(visibleText(w.panel, "wlan0"));
        verify(visibleText(w.panel, "73%"));
        const iconPath = findChild(w.button, "networkGlyphPath");
        verify(iconPath);
        w.source.strength = 0;
        verify(visibleText(w.panel, "0%"));
        const weakPath = iconPath.path;
        w.source.strength = -1;
        verify(iconPath.path !== weakPath);
        verify(!visibleText(w.panel, "Signal strength"));
        w.source.kind = "ethernet";
        w.source.connectionName = "Office";
        w.source.interfaceName = "enp3s0";
        verify(w.button.summary.includes("Ethernet"));
        compare(name.text, "Office");
        verify(visibleText(w.panel, "enp3s0"));
        w.source.kind = "other";
        verify(visibleText(w.panel, "Connected"));
        for (const [kind, label] of [["disconnected", "Disconnected"], ["unavailable", "Network status unavailable"]]) {
            w.source.kind = kind;
            compare(w.button.summary, label);
            verify(visibleText(w.panel, label));
            verify(!visibleText(w.panel, "Office"));
            verify(!visibleText(w.panel, "enp3s0"));
            verify(!visibleText(w.panel, "Interface"));
        }
    }
    function test_buttonOnEveryEdge() {
        const w = createTemporaryObject(fixture, null);
        const b = w.button;
        let clicks = 0;
        b.clicked.connect(() => clicks++);
        for (const edge of ["top", "left", "right", "bottom"]) {
            b.edge = edge;
            compare(b.implicitWidth, b.implicitHeight);
            compare(b.Accessible.name, "Network");
        }
        b.forceActiveFocus();
        tryCompare(b, "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(clicks, 1);
        keyClick(Qt.Key_Space);
        compare(clicks, 2);
        b.enabled = false;
        compare(b.Accessible.description, "");
    }
}
