pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "BluetoothWidget"
    when: windowShown
    readonly property var internal: ({address: "08:F0:00:00:00:01", name: "ACME", powerKnown: true, powered: true})
    readonly property var usb: ({address: "08:F0:00:00:00:02", name: "ACME", powerKnown: true, powered: false})

    Component {
        id: fixture
        Window {
            id: window
            width: 312
            height: 440
            visible: true
            property alias panel: panel
            property alias face: face
            property alias provider: provider
            property alias prefs: prefs
            property int settingsRequests: 0
            QtObject {
                id: provider
                property var adapters: [testCase.internal, testCase.usb]
                property bool available: true
                property bool loading: false
                property bool busy: false
                property string error: ""
                property var writes: []
                function setPowered(address, powered) { writes = writes.concat([{address: address, powered: powered}]); }
            }
            QtObject {
                id: prefs
                property bool preferredBluetoothAdapterSupported: true
                property string preferredBluetoothAdapter: ""
                property bool busy: false
                property string lastErrorOperation: ""
                property string lastErrorMessage: ""
                property var writes: []
                function setPreferredBluetoothAdapter(address) { writes = writes.concat(address); }
            }
            BluetoothPanel {
                id: panel
                anchors.fill: parent
                bluetooth: provider
                preferences: prefs
                onSettingsRequested: window.settingsRequests++
            }
            BluetoothButton {
                id: face
                visible: false
                bluetooth: provider
                preferredAddress: prefs.preferredBluetoothAdapter
            }
        }
    }

    function test_explicitSelectionAndConfirmedPower() {
        const w = createTemporaryObject(fixture, testCase);
        const select = findChild(w.panel, "bluetoothAdapterSelector");
        const power = findChild(w.panel, "bluetoothPowerSwitch");
        compare(w.face.Accessible.name, "Bluetooth");
        compare(power.checked, true);
        compare(select.Accessible.name, "Bluetooth adapter");
        verify(select.text.includes("Automatic"));
        select.click();
        const choice = findChild(w.panel, "bluetoothChoose-" + usb.address);
        verify(choice.text.includes(usb.address));
        choice.click();
        compare(w.prefs.writes, [usb.address]);
        verify(select.text.includes("Automatic"));
        compare(w.provider.writes, []);
        w.prefs.preferredBluetoothAdapter = usb.address;
        compare(power.checked, false);
        verify(w.face.summary.includes(usb.address));
        compare(power.Accessible.role, Accessible.CheckBox);
        verify(power.Accessible.checkable && !power.Accessible.checked);
        power.Accessible.toggleAction();
        compare(w.provider.writes, [{address: usb.address, powered: true}]);
        compare(power.checked, false);
        w.provider.busy = true;
        verify(!power.enabled && !select.enabled);
        power.Accessible.pressAction();
        compare(w.provider.writes.length, 1);
        w.provider.busy = false;
        w.provider.error = "Access denied";
        compare(findChild(w.panel, "bluetoothError").text, "Access denied");
        compare(power.checked, false);
        w.provider.adapters = [internal, Object.assign({}, usb, {powered: true})];
        compare(power.checked, true);
        select.click();
        findChild(w.panel, "bluetoothChoose-").click();
        compare(w.prefs.writes, [usb.address, ""]);
        findChild(w.panel, "bluetoothOpenSettings").click();
        compare(w.settingsRequests, 1);
    }

    function test_hotplugFallbackAndUnavailable() {
        const w = createTemporaryObject(fixture, testCase);
        const select = findChild(w.panel, "bluetoothAdapterSelector");
        const power = findChild(w.panel, "bluetoothPowerSwitch");
        const status = findChild(w.panel, "bluetoothStatus");
        w.prefs.preferredBluetoothAdapter = usb.address;
        w.provider.adapters = [Object.assign({}, internal, {blocked: true})];
        verify(select.text.includes("unavailable"));
        verify(status.text.includes("Using ACME") && status.text.includes("blocked"));
        verify(power.visible && !power.enabled);
        w.provider.adapters = [Object.assign({}, internal, {powerKnown: false})];
        verify(!power.enabled && status.text.includes("unknown"));
        w.provider.adapters = [usb, internal];
        verify(power.enabled && !power.checked);
        w.prefs.preferredBluetoothAdapterSupported = false;
        verify(!power.enabled && !select.enabled && status.text.includes("selection is unavailable"));
        w.provider.adapters = [];
        verify(!power.visible && status.text.includes("No Bluetooth adapters"));
        w.provider.error = "Could not read the Bluetooth adapters.";
        verify(!status.visible);
        w.provider.available = false;
        verify(status.text.includes("service unavailable"));
        compare(w.prefs.writes, []);
        compare(w.provider.writes, []);
    }

    function test_hotplugDuringClickDoesNotRetarget() {
        const w = createTemporaryObject(fixture, testCase);
        const power = findChild(w.panel, "bluetoothPowerSwitch");
        w.requestActivate();
        tryCompare(w, "active", true);
        mousePress(power, power.width / 2, power.height / 2, Qt.LeftButton);
        w.provider.adapters = [usb];
        mouseRelease(power, power.width / 2, power.height / 2, Qt.LeftButton);
        compare(w.provider.writes, []);
        power.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(w.provider.writes, [{address: usb.address, powered: true}]);
    }
}
