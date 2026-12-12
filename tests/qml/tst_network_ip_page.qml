pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "NetworkIpPage"
    when: windowShown

    Component {
        id: fixture
        Window {
            visible: true
            width: 760
            height: 960
            readonly property alias page: page
            readonly property alias client: client
            readonly property alias wifi: wifi
            QtObject {
                id: wifi
                property var wired: [{id: "iwd:2", name: "eth0", connected: false}]
                property var adapters: [{id: "nm:/dev/1", name: "wifi0", connected: true}]
            }
            QtObject {
                id: client
                property string phase: "idle"
                property string interfaceName: ""
                property string description: "Home Wi-Fi"
                property string scope: "Changes apply to the active profile."
                property var details: ({mtu: 1500, mac: "02:00:00:00:00:01"})
                property var effectiveDns: ["2001:db8::53"]
                property string error: ""
                property int secondsRemaining: 42
                property var calls: []
                property var config: ({
                    ipv4: {method: "auto", addresses: [], gateway: "", autoDns: true, dns: [], routes: []},
                    ipv6: {method: "manual", addresses: ["2001:db8::2/64"], gateway: "2001:db8::1",
                            autoDns: false, dns: ["2001:db8::53"], routes: ["2001:db8:2::/64 metric 10"]}
                })
                function load(id, name) {
                    calls = [...calls, ["load", id, name]];
                    phase = "loading";
                    interfaceName = name;
                    Qt.callLater(() => { phase = "ready"; });
                }
                function validate(proposal) {
                    return proposal.ipv4.dns.includes("bad") ? "Invalid IPv4 DNS server" : "";
                }
                function apply(proposal) {
                    calls = [...calls, ["apply", proposal]];
                    phase = "pending";
                }
                function keep() { calls = [...calls, ["keep"]]; phase = "kept"; }
                function revert() { calls = [...calls, ["revert"]]; phase = "reverted"; }
            }
            Settings.NetworkIpPage { id: page; anchors.fill: parent; ipClient: client; wifi: wifi }
        }
    }

    function open() {
        const w = createTemporaryObject(fixture, null);
        verify(w);
        tryCompare(w.page, "editable", true);
        compare(w.client.calls, [["load", "nm:/dev/1", "wifi0"]]);
        return w;
    }

    function test_inspectionAndDraftValidation() {
        const w = open();
        verify(!findChild(w.page, "ipReview").enabled);
        verify(findChild(w.page, "ipEffectiveDns").text.includes("2001:db8::53"));
        const dns = findChild(w.page, "ipv4Dns");
        dns.text = "bad";
        tryCompare(findChild(w.page, "ipValidation"), "text", "Invalid IPv4 DNS server");
        verify(!findChild(w.page, "ipReview").enabled);
        verify(!findChild(w.page, "ipConnection").enabled);
        dns.text = "192.0.2.53, 192.0.2.54";
        compare(w.page.proposed.ipv4.dns, ["192.0.2.53", "192.0.2.54"]);
        compare(w.page.proposed.ipv6, w.client.config.ipv6);
        const family = findChild(w.page, "ipFamily");
        family.activated(1);
        compare(findChild(w.page, "ipv6Addresses").text, "2001:db8::2/64");
        verify(findChild(w.page, "ipv6Routes").visible);
        compare(findChild(w.page, "ipv6Routes").text, "2001:db8:2::/64 metric 10");
        family.activated(0);
        mouseClick(findChild(w.page, "ipDiscard"));
        compare(w.page.changes, []);
        verify(findChild(w.page, "ipConnection").enabled);
        compare(w.client.calls.length, 1);
    }

    function activateButton(w, name) {
        const button = findChild(w.page, name);
        verify(button.visible && button.enabled);
        button.forceActiveFocus();
        tryCompare(button, "activeFocus", true);
        keyClick(Qt.Key_Space);
        waitForRendering(w.page);
    }

    function test_profileEditsAndProviderDomains() {
        const w = createTemporaryObject(fixture, null);
        tryCompare(w.client, "phase", "ready");
        w.client.config = Object.assign({}, w.client.config, {profile: {name: "Home Wi-Fi", metered: 0, priority: 0},
            ipv4: Object.assign({}, w.client.config.ipv4, {domains: []})});
        w.page.readProfile();
        findChild(w.page, "profileName").text = "Office";
        findChild(w.page, "profilePriority").value = 50;
        findChild(w.page, "profileMetered").currentIndex = 1;
        findChild(w.page, "ipv4Domains").text = "corp.test, ~internal.test";
        compare(w.page.proposed.profile.priority, 50);
        compare(w.page.proposed.profile.metered, 1);
        compare(w.page.proposed.ipv4.domains, ["corp.test", "~internal.test"]);
        compare(w.page.changes.length, 4);
        verify(!w.page.linkDomainsSupported);
        w.client.config = {ipv4: w.client.config.ipv4, ipv6: w.client.config.ipv6, linkDomains: ["~."]};
        w.page.readProfile();
        compare(w.page.proposed.linkDomains, ["~."]);
        verify(!w.page.profileSupported);
    }

    function test_reviewThenKeep() {
        const w = open();
        verify(Array.isArray(w.page.proposed.ipv4.dns));
        compare(JSON.parse(JSON.stringify(w.page.proposed)), w.client.config);
        const method = findChild(w.page, "ipv4Method");
        method.activated(1);
        findChild(w.page, "ipv4Addresses").text = "192.0.2.10/24";
        findChild(w.page, "ipv4Gateway").text = "192.0.2.1";
        activateButton(w, "ipv4ShowRoutes");
        findChild(w.page, "ipv4Routes").text = "198.51.100.0/24 via 192.0.2.1 metric 30";
        activateButton(w, "ipReview");
        tryCompare(w.page, "reviewing", true);
        compare(w.client.calls.length, 1);
        verify(w.page.changes.some(row => row.name === "IPv4 address assignment" && row.before === "Automatic" && row.after === "Manual"));
        activateButton(w, "ipEditAgain");
        verify(findChild(w.page, "ipv4Gateway").visible);
        activateButton(w, "ipReview");
        activateButton(w, "ipApply");
        tryCompare(w.page, "trial", true);
        verify(findChild(w.page, "ipStatus").text.includes("42"));
        compare(w.client.calls[1][1].ipv4.routes, ["198.51.100.0/24 via 192.0.2.1 metric 30"]);
        compare(w.client.calls[1][1].ipv6, w.client.config.ipv6);
        verify(!findChild(w.page, "ipConnection").enabled);
        activateButton(w, "ipKeep");
        tryCompare(w.page, "phase", "kept");
        compare(w.client.calls[2], ["keep"]);
    }

    function test_untouchedDisabledFamilyKeepsDnsPreference() {
        const w = open();
        const disabled = {method: "disabled", addresses: [], gateway: "", dns: [], routes: [], autoDns: true};
        w.client.config = {ipv4: w.client.config.ipv4, ipv6: disabled};
        w.page.readProfile();
        findChild(w.page, "ipv4Dns").text = "192.0.2.53";
        compare(w.page.proposed.ipv6, disabled);
        compare(w.page.changes.length, 1);
    }

    function test_revertExpiryAndAdapterLoss() {
        const w = open();
        const combo = findChild(w.page, "ipConnection");
        combo.activated(0);
        tryCompare(w.page, "editable", true);
        compare(w.client.calls[1], ["load", "iwd:2", "eth0"]);
        w.client.phase = "pending";
        w.wifi.wired = [];
        verify(findChild(w.page, "ipRevert").visible);
        mouseClick(findChild(w.page, "ipRevert"));
        compare(w.client.calls[2], ["revert"]);
        w.client.phase = "expired";
        verify(findChild(w.page, "ipStatus").text.includes("expired"));
        verify(!findChild(w.page, "ipKeep").visible);
        w.client.phase = "error";
        w.client.error = "Connection settings changed.";
        compare(findChild(w.page, "ipError").text, "Connection settings changed.");
        verify(!findChild(w.page, "ipApply").visible);
    }
}
