pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ClockSynchronization"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            visible: true
            width: 720
            height: 650
            property bool mirrored: false
            readonly property alias page: page
            readonly property alias sync: sync

            QtObject {
                id: sync
                property bool automatic: false
                property bool busy: false
                property bool canChange: true
                readonly property bool manualAllowed: status === "off" && !busy
                property string status: "off"
                property string restrictionText: ""
                property string errorText: ""
                property var calls: []
                function setAutomatic(value) { calls.push(value); busy = true; }
                function refresh() { calls.push("refresh"); }
            }
            Settings.TimePage {
                id: page
                anchors.fill: parent
                clockSyncService: sync
                serviceAvailable: true
                preferencesSupported: true
                secondsSupported: true
                LayoutMirroring.enabled: window.mirrored
                LayoutMirroring.childrenInherit: true
            }
        }
    }

    function openPage(width = 720, mirrored = false) {
        const window = createTemporaryObject(fixture, testCase, {width, mirrored});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        waitForRendering(window.page);
        return window;
    }

    function cleanup() { ShellTheme.previewMode = ""; }

    function test_manualEntryNeedsConfirmedOff() {
        const window = openPage();
        const open = findChild(window.page, "manualClockOpen");
        verify(open.visible && open.enabled);
        for (const status of ["loading", "waiting", "synchronized", "unavailable", "error"]) {
            window.sync.status = status;
            verify(!open.enabled, status);
        }
        window.sync.busy = true;
        window.sync.status = "off";
        verify(!open.enabled);
        window.sync.busy = false;
        verify(open.enabled);
        compare(window.sync.calls, []);
    }

    function test_switchWaitsForSystemAndRefreshOnlyReads() {
        const window = openPage();
        const toggle = findChild(window.page, "clockSyncSwitch");
        const status = findChild(window.page, "clockSyncStatus");
        const refresh = findChild(window.page, "clockSyncRefresh");
        const sync = window.sync;
        compare(status.text, "Off");
        verify(!toggle.checked && toggle.enabled);
        compare(sync.calls, []);
        mouseClick(toggle);
        compare(sync.calls, [true]);
        verify(!toggle.checked && !toggle.enabled && !refresh.enabled);
        sync.errorText = "Authorization canceled";
        sync.busy = false;
        verify(findChild(window.page, "clockSyncError").visible);
        verify(!toggle.checked && toggle.enabled);
        sync.errorText = "";
        sync.automatic = true;
        sync.status = "waiting";
        compare(status.text, "Waiting for synchronization");
        verify(toggle.checked);
        mouseClick(refresh);
        compare(sync.calls, [true, "refresh"]);
        sync.status = "synchronized";
        compare(status.text, "Synchronized");
        toggle.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(sync.calls, [true, "refresh", false]);
        verify(toggle.checked && !toggle.enabled);
    }

    function test_readOnlyClockLeavesLocalPreferencesUsable() {
        const window = openPage();
        const sync = window.sync;
        const toggle = findChild(window.page, "clockSyncSwitch");
        const refresh = findChild(window.page, "clockSyncRefresh");
        const status = findChild(window.page, "clockSyncStatus");
        sync.canChange = false;
        sync.restrictionText = "More than one provider";
        sync.automatic = true;
        sync.status = "synchronized";
        verify(!toggle.enabled && toggle.checked);
        verify(findChild(window.page, "clockSyncRestriction").visible);
        compare(status.text, "Synchronized");
        sync.automatic = false;
        sync.status = "unavailable";
        compare(status.text, "Unavailable");
        verify(refresh.enabled && !toggle.enabled);
        sync.status = "error";
        compare(status.text, "Couldn’t read status");
        verify(findChild(window.page, "timeHourCycleSelector").enabled);
        sync.status = "loading";
        verify(!refresh.enabled);
        compare(sync.calls, []);
    }

    function test_narrowLayout_data() {
        return [{tag: "light-rtl", mode: "light", mirrored: true},
                {tag: "dark-ltr", mode: "dark", mirrored: false}];
    }

    function test_narrowLayout(data) {
        ShellTheme.previewMode = data.mode;
        const window = openPage(390, data.mirrored);
        const card = findChild(window.page, "clockSyncCard");
        const status = findChild(card, "clockSyncStatus");
        const refresh = findChild(card, "clockSyncRefresh");
        window.sync.status = "waiting";
        window.sync.automatic = true;
        window.sync.restrictionText = "A single time provider couldn’t be identified. Manage synchronization in your system configuration.";
        waitForPolish(card.contentItem);
        waitForRendering(card);
        for (const item of [status, refresh, findChild(card, "clockSyncSwitch"), findChild(card, "clockSyncRestriction")]) {
            const p = item.mapToItem(card, 0, 0);
            verify(p.x >= 0 && p.x + item.width <= card.width + 1, item.objectName);
            verify(p.y >= 0 && p.y + item.height <= card.height + 1, item.objectName);
        }
        verify(status.paintedWidth <= status.width + 1);
        verify(status.x + status.width <= refresh.x || refresh.x + refresh.width <= status.x);
        verify(!findChild(window.page, "timeZoneCard").previewing);
        compare(window.sync.calls, []);
    }
}
