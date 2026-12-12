pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: tests
    name: "PluginPermissionControls"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            visible: true
            width: 360
            height: 460
            property alias panel: panel
            property alias permission: permission
            property alias row: row
            property alias manual: manualBackend
            QtObject {
                id: permission
                property string componentId: "org.example.area"
                property string componentName: "Weather"
                property string version: "1.2.0"
                property string area: ""
                property string status: "idle"
                property string decision: "ask"
                property bool failed: false
                property bool busy: false
                property var calls: []
                function begin(id, plan) { calls = ["begin", id, plan]; }
                function respond(choice) { calls = ["respond", choice]; }
                function close() { calls = ["close"]; }
                function reset() { calls = ["reset"]; }
                function refresh() { calls = ["refresh"]; }
            }
            QtObject {
                id: manualBackend
                property string city: ""
                property bool busy: false
                property bool failed: false
                property string opened: ""
                signal saved()
                function open(id, digest) { opened = id + "/" + digest; }
                function close() { opened = ""; city = ""; }
                function save(label) { city = label.trim(); saved(); }
            }
            PluginAreaPanel {
                id: panel
                width: parent.width
                height: 300
                foreground: true
                request: permission
                manual: manualBackend
                instanceId: "instance"
                planDigest: "plan"
            }
            Settings.PluginPermissionRow {
                id: row
                anchors { top: panel.bottom; left: parent.left; right: parent.right }
                preference: permission
                pluginName: permission.componentName
            }
        }
    }

    function test_firstUseRequiresAction() {
        const window = createTemporaryObject(fixture, null);
        const service = window.permission;
        verify(!service.calls.includes("begin"));
        const ask = findChild(window.panel, "locationRequest");
        verify(ask.visible && ask.enabled);
        ask.click();
        compare(service.calls, ["begin", "instance", "plan"]);
        service.status = "prompt";
        verify(!ask.visible);
        const options = [["locationAllowOnce", "once"], ["locationRemember", "allow-while-using"], ["locationDeny", "deny"]];
        for (const [name, choice] of options) {
            const button = findChild(window.panel, name);
            verify(button.visible && button.enabled);
            button.click();
            compare(service.calls, ["respond", choice]);
        }
        window.panel.foreground = false;
        compare(service.calls, ["close"]);
        verify(!findChild(window.panel, "locationAllowOnce").enabled);
        service.calls = [];
        window.panel.instanceId = "replacement";
        compare(service.calls, ["close"]);
    }

    function test_manualCityAfterDenialAndLaterClear() {
        const window = createTemporaryObject(fixture, null);
        const panel = window.panel;
        const control = n => findChild(panel, n);
        window.permission.status = "denied";
        const edit = control("editManualCity");
        verify(edit.visible && edit.enabled);
        compare(window.manual.opened, "instance/plan");
        edit.click();
        const field = control("manualCityField");
        verify(field.visible);
        verify(!control("saveManualCity").enabled);
        field.text = "  St. John's  ";
        field.accepted();
        compare(window.manual.city, "St. John's");
        verify(!panel.editingCity);
        compare(edit.text, "Change city");
        verify(!window.permission.calls.includes("begin"));
        edit.click();
        window.panel.foreground = false;
        verify(!panel.editingCity);
        compare(field.text, "");
        compare(window.manual.opened, "");
        window.panel.foreground = true;
        window.manual.city = "St. John's";
        control("clearManualCity").click();
        compare(window.manual.city, "");
    }

    function test_settingsActionsOnlyRemoveAuthority() {
        const window = createTemporaryObject(fixture, null);
        const action = findChild(window.row, "locationPermissionAction");
        verify(!action.visible);
        window.permission.decision = "allow-while-using";
        compare(action.text, "Revoke access");
        action.click();
        compare(window.permission.calls, ["reset"]);
        window.permission.decision = "deny";
        compare(action.text, "Ask next time");
        window.permission.busy = true;
        verify(!action.enabled);
        window.permission.busy = false;
        window.permission.decision = "";
        window.permission.failed = true;
        compare(action.text,"Retry");
        action.click();
        compare(window.permission.calls, ["refresh"]);
    }
}
