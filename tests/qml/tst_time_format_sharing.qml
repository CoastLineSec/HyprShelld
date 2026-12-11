pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "TimeFormatSharing"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 700
            height: 520
            visible: true
            property bool mirrored: false
            readonly property alias row: row
            readonly property alias service: service
            QtObject {
                id: service
                property bool enabled: false
                property bool busy: false
                property string status: "off"
                property string errorText: ""
                property var calls: []
                function setEnabled(value) { calls.push(value); busy = true; }
                function retry() { calls.push("retry"); busy = true; }
                function refresh() { calls.push("refresh"); busy = true; }
            }
            Settings.TimeFormatSharingRow {
                id: row
                x: 12
                y: 12
                width: window.width - 24
                service: service
                preferencesBusy: false
                LayoutMirroring.enabled: window.mirrored
                LayoutMirroring.childrenInherit: true
            }
        }
    }

    function field(window, name) {
        const item = findChild(window.row, "timeFormatSharing" + name);
        verify(item !== null, name);
        return item;
    }

    function openWindow(width = 700, mirrored = false) {
        const window = createTemporaryObject(fixture, testCase, {width, mirrored});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        tryVerify(() => field(window, "Switch").width > 0);
        waitForPolish(window.row);
        return window;
    }

    function cleanup() { ShellTheme.previewMode = ""; }

    function test_switchWaitsForSavedConsent() {
        const window = openWindow();
        const service = window.service;
        const toggle = field(window, "Switch");
        verify(toggle.enabled && !toggle.checked);
        verify(!field(window, "Retry").visible && !field(window, "Refresh").visible);
        compare(service.calls, []);
        window.row.preferencesBusy = true;
        verify(!toggle.enabled);
        window.row.preferencesBusy = false;
        toggle.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(service.calls, [true]);
        verify(!toggle.checked && !toggle.enabled);
        service.status = "sharing";
        service.enabled = true;
        service.busy = false;
        verify(toggle.checked && !toggle.enabled && field(window, "Status").visible);
        service.status = "shared";
        verify(toggle.enabled && toggle.checked);
        verify(field(window, "Description").text.includes("Turning this off"));
        waitForPolish(window.row);
        mouseClick(toggle);
        compare(service.calls, [true, false]);
        verify(toggle.checked && !toggle.enabled);
        service.enabled = false;
        service.status = "off";
        service.busy = false;
        verify(!toggle.checked && toggle.enabled);
    }

    function test_unavailableAndReadOnlyAllowOptOut_data() {
        return [{tag: "missing", status: "unavailable"}, {tag: "locked", status: "read-only"}];
    }
    function test_unavailableAndReadOnlyAllowOptOut(data) {
        const window = openWindow();
        const service = window.service;
        const toggle = field(window, "Switch");
        service.status = data.status;
        waitForPolish(window.row);
        verify(!toggle.enabled && !toggle.checked);
        verify(field(window, "Status").visible && field(window, "Refresh").visible);
        verify(!field(window, "Retry").visible);
        mouseClick(field(window, "Refresh"));
        compare(service.calls, ["refresh"]);
        service.enabled = true;
        service.busy = false;
        verify(toggle.checked && toggle.enabled);
        mouseClick(toggle);
        compare(service.calls, ["refresh", false]);
    }

    function test_lostConnectionLeavesStateUntouched() {
        const window = openWindow();
        const service = window.service;
        const toggle = field(window, "Switch");
        service.enabled = true;
        for (const status of ["loading", "disconnected"]) {
            service.status = status;
            verify(!toggle.enabled && toggle.checked);
        }
        service.errorText = "Couldn’t confirm the change. <b>Check</b> before retrying.";
        waitForPolish(window.row);
        const error = field(window, "Error");
        verify(error.visible && !field(window, "Status").visible);
        compare(error.textFormat, Text.PlainText);
        compare(service.calls, []);
        mouseClick(field(window, "Refresh"));
        compare(service.calls, ["refresh"]);
        verify(!field(window, "Refresh").enabled);
    }

    function test_retryIsExplicit_data() {
        return [{tag: "external-change", status: "different"}, {tag: "write-failed", status: "failed"}];
    }
    function test_retryIsExplicit(data) {
        const window = openWindow();
        const service = window.service;
        service.enabled = true;
        service.status = data.status;
        const retry = field(window, "Retry");
        const refresh = field(window, "Refresh");
        waitForPolish(window.row);
        verify(retry.visible && refresh.visible && field(window, "Status").visible);
        window.row.preferencesBusy = true;
        verify(!retry.enabled);
        window.row.preferencesBusy = false;
        compare(service.calls, []);
        mouseClick(retry);
        compare(service.calls, ["retry"]);
        verify(!retry.enabled && !refresh.enabled && !field(window, "Switch").enabled);
        service.status = "shared";
        service.busy = false;
        verify(!retry.visible && !field(window, "Status").visible);
        compare(service.calls, ["retry"]);
    }

    function test_compactLayout_data() {
        return [{tag: "dark-rtl", mode: "dark", mirrored: true}, {tag: "light-ltr", mode: "light", mirrored: false}];
    }
    function test_compactLayout(data) {
        ShellTheme.previewMode = data.mode;
        const window = openWindow(290, data.mirrored);
        window.service.enabled = true;
        window.service.status = "different";
        const row = window.row;
        waitForPolish(row);
        wait(0);
        for (const name of ["Title", "Description", "Switch", "Status", "Retry", "Refresh"]) {
            const item = field(window, name);
            const p = item.mapToItem(row, 0, 0);
            verify(item.visible && item.width > 0 && p.x >= 0 && p.x + item.width <= row.width + 1, name);
            verify(p.y >= 0 && p.y + item.height <= row.height + 1, name);
            if (["Title", "Description", "Status"].includes(name)) {
                verify(item.paintedHeight <= item.height + 1, name);
                verify(item.paintedWidth <= item.width + 1, name);
            }
        }
        const toggle = field(window, "Switch");
        const title = field(window, "Title");
        compare(toggle.mapToItem(row, 0, 0).x < title.mapToItem(row, 0, 0).x, data.mirrored);
        compare(window.service.calls, []);
    }
}
