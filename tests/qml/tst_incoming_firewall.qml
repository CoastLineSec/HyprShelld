pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings
import "../../src/bard" as Bard

TestCase {
    id: testCase
    name: "IncomingFirewall"
    when: windowShown

    readonly property var one: ({key: "first", name: "Receiver", zone: "home", ports: [1911]})
    readonly property var two: ({key: "second", name: "Printer", zone: "home", ports: [5120]})
    QtObject {
        id: fakeFirewall
        property var snapshot: ({})
        property bool inhibited: false
        property bool available: true
        property bool busy: false
        property string error: ""
        property var otherListeners: []
        property var last: []
        function decide(key, choice) { last = [key, choice]; }
        function setPreference(setting, value) { last = [setting, value]; }
        function inspectListeners() {}
    }
    Component {
        id: queue
        Bard.IncomingFirewallRequests {
            desktopVisible: true
            provider: fakeFirewall
            batchDelay: 1
            cooldownDelay: 10
            displayDuration: 10000
        }
    }
    Component {
        id: settings
        Window {
            visible: true
            width: 750; height: 650
            Settings.IncomingFirewallCard { anchors.fill: parent; provider: fakeFirewall }
        }
    }
    function setPending(rows, quiet = false) {
        fakeFirewall.snapshot = {enabled: true, quiet: quiet, pending: rows, decisions: []};
    }
    function init() { fakeFirewall.error = ""; fakeFirewall.last = []; fakeFirewall.inhibited = false; setPending([]); }
    function test_lockedQuietAndInhibited() {
        const q = createTemporaryObject(queue, this);
        verify(q);
        q.desktopVisible = false;
        setPending([one]);
        wait(25); compare(q.presented.length, 0);
        q.desktopVisible = true;
        setPending([one], true);
        wait(25); compare(q.presented.length, 0);
        fakeFirewall.inhibited = true; setPending([one]);
        wait(25); compare(q.presented.length, 0);
        fakeFirewall.inhibited = false;
        tryCompare(q, "presented", [one]);
        q.desktopVisible = false;
        compare(q.presented.length, 0);
        q.resolve("allow");
        compare(fakeFirewall.last.length, 0);
    }
    function test_groupBurstAndRememberDismissal() {
        const q = createTemporaryObject(queue, this);
        setPending([one, two]);
        tryCompare(q, "presented", [one, two]);
        q.resolve("allow");
        compare(fakeFirewall.last.length, 0);
        q.dismiss();
        setPending([one, two]); wait(50);
        compare(q.presented.length, 0);
    }
    function test_allowAndDeny() {
        const q = createTemporaryObject(queue, this);
        setPending([one]); tryCompare(q, "presented", [one]);
        q.resolve("allow"); compare(fakeFirewall.last, ["first", "allow"]);
        setPending([two]); tryCompare(q, "presented", [two]);
        q.resolve("deny"); compare(fakeFirewall.last, ["second", "deny"]);
    }
    function test_failedDecisionShowsFeedback() {
        const q = createTemporaryObject(queue, this);
        setPending([one]); tryCompare(q, "presented", [one]);
        fakeFirewall.error = "Authorization declined";
        q.resolve("allow");
        compare(q.actionError, "Authorization declined");
        compare(q.presented.length, 1);
        q.dismiss(); compare(q.presented.length, 0);
    }
    function test_settingsReview() {
        setPending([one], true);
        const win = createTemporaryObject(settings, null);
        verify(win);
        const allow = findChild(win.contentItem, "incomingAllow-first");
        const deny = findChild(win.contentItem, "incomingDeny-first");
        verify(allow && deny);
        mouseClick(allow); compare(fakeFirewall.last, ["first", "allow"]);
        mouseClick(deny); compare(fakeFirewall.last, ["first", "deny"]);
        mouseClick(findChild(win.contentItem, "incomingPermissionQuiet"));
        compare(fakeFirewall.last, ["quiet", false]);
    }
}
