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
        verify(!networkRow(w.panel, "three").enabled);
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
