pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "FirewallSettings"
    when: windowShown

    Component {
        id: fixture
        Window {
            visible: true
            width: 560
            height: 850
            readonly property alias service: service
            readonly property alias page: page

            QtObject {
                id: service
                property string state: "ready"
                property bool busy: false
                property bool runtimeKnown: true
                property string errorMessage: ""
                property string defaultZone: "public"
                property string selectedZone: "public"
                property var zones: [
                    {name: "public", interfaces: ["wlan0"], sources: [], active: true},
                    {name: "hyprshelld", interfaces: [], sources: [], active: false}
                ]
                property var availableServices: ["ssh", "https", "http", "kdeconnect"]
                property var runtimeServices: ["http", "ssh"]
                property var permanentServices: ["ssh", "https"]
                property var calls: []
                function refresh() { calls.push("refresh"); }
                function unlock() { calls.push("unlock"); }
                function setDefaultZone(zone) { calls.push([zone]); }
                function setServiceAllowed(zone, serviceName, allowed) { calls.push([zone, serviceName, allowed]); }
            }
            Settings.FirewallPage {
                id: page
                anchors.fill: parent
                firewall: service
            }
        }
    }

    function open() {
        const w = createTemporaryObject(fixture, testCase);
        verify(w !== null);
        waitForRendering(w.page);
        return w;
    }

    function test_existingRulesAndScopedEdits() {
        const w = open();
        verify(findChild(w.page, "firewallBindings").text.includes("wlan0"));
        compare(findChild(w.page, "firewallStatus-ssh").text, "Allowed now · Saved");
        compare(findChild(w.page, "firewallStatus-http").text, "Allowed now · Temporary");
        compare(findChild(w.page, "firewallStatus-https").text, "Saved · Currently inactive");
        compare(w.service.calls, []);
        mouseClick(findChild(w.page, "firewallKeep-http"));
        mouseClick(findChild(w.page, "firewallRemove-ssh"));
        const services = findChild(w.page, "firewallServices");
        const allow = findChild(w.page, "firewallAllow");
        verify(!allow.enabled);
        services.activated(services.model.indexOf("kdeconnect"));
        verify(allow.enabled);
        mouseClick(allow);
        compare(w.service.calls, [["public", "http", true], ["public", "ssh", false], ["public", "kdeconnect", true]]);
        w.service.busy = true;
        verify(!allow.enabled && !findChild(w.page, "firewallRemove-ssh").enabled);
    }

    function test_selectingZoneIsReadOnly() {
        const w = open();
        const zones = findChild(w.page, "firewallZones");
        const makeDefault = findChild(w.page, "firewallUseDefault");
        const services = findChild(w.page, "firewallServices");
        services.activated(0);
        verify(!makeDefault.visible);
        zones.activated(1);
        compare(w.service.selectedZone, "hyprshelld");
        compare(w.service.defaultZone, "public");
        compare(w.service.calls, []);
        verify(!findChild(w.page, "firewallAllow").enabled);
        verify(makeDefault.visible);
        waitForRendering(w.page);
        mouseClick(makeDefault);
        compare(w.service.calls, []);
        tryCompare(w.page, "proposedDefault", "hyprshelld");
        waitForRendering(w.page);
        mouseClick(findChild(w.page, "firewallCancelDefault"));
        verify(makeDefault.visible);
        mouseClick(makeDefault);
        zones.activated(0);
        zones.activated(1);
        verify(makeDefault.visible);
        waitForRendering(w.page);
        mouseClick(makeDefault);
        tryCompare(w.page, "proposedDefault", "hyprshelld");
        waitForRendering(w.page);
        mouseClick(findChild(w.page, "firewallApplyDefault"));
        compare(w.service.calls, [["hyprshelld"]]);
        w.service.errorMessage = "Authentication canceled";
        compare(findChild(w.page, "firewallError").text, "Authentication canceled");
        verify(makeDefault.visible);
        w.service.defaultZone = "hyprshelld";
        verify(!makeDefault.visible);
    }

    function test_unavailableAndLocked() {
        const w = open();
        w.service.state = "unavailable";
        verify(!findChild(w.page, "firewallZones").visible);
        verify(findChild(w.page, "firewallProviderState").text.includes("install firewalld"));
        mouseClick(findChild(w.page, "firewallRefresh"));
        w.service.state = "locked";
        const unlock = findChild(w.page, "firewallUnlock");
        verify(unlock.visible);
        verify(findChild(w.page, "firewallZones").visible);
        compare(findChild(w.page, "firewallStatus-http").text, "Allowed now");
        verify(!findChild(w.page, "firewallRemove-http").visible);
        verify(!findChild(w.page, "firewallServices").visible);
        compare(w.service.calls, ["refresh"]);
        mouseClick(unlock);
        compare(w.service.calls, ["refresh", "unlock"]);
    }

    function test_keyboardServicePickerAtMinimumWidth() {
        const w = open();
        w.width = 350;
        w.service.availableServices = w.service.availableServices.concat(
            Array.from({length: 40}, (_, i) => "other-" + i));
        waitForRendering(w.page);
        const picker = findChild(w.page, "firewallServices");
        const allow = findChild(w.page, "firewallAllow");
        verify(picker.width > 0 && allow.mapToItem(w.page, allow.width, 0).x <= w.width);
        w.requestActivate();
        tryCompare(w, "active", true);
        const filter = findChild(w.page, "firewallServiceFilter");
        verify(filter.visible);
        filter.text = "KDE";
        compare(picker.count, 1);
        verify(!allow.enabled);
        picker.forceActiveFocus();
        keyClick(Qt.Key_Space);
        tryCompare(picker.popup, "visible", true);
        const list = picker.popup.contentItem;
        tryVerify(() => list.itemAtIndex(0) !== null);
        compare(list.itemAtIndex(0).text, "kdeconnect");
        mouseClick(list.itemAtIndex(0));
        tryCompare(picker.popup, "visible", false);
        verify(allow.enabled);
        compare(w.service.calls, []);
        allow.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(w.service.calls, [["public", "kdeconnect", true]]);
        filter.text = "absent";
        compare(picker.count, 0);
        verify(!allow.enabled);
    }
}
