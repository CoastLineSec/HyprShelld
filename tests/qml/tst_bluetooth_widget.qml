pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "BluetoothWidget"
    when: windowShown
    readonly property var internal: ({address: "08:F0:00:00:00:01", name: "ACME", powerKnown: true, powered: true})
    readonly property var usb: ({address: "08:F0:00:00:00:02", name: "ACME", powerKnown: true, powered: false})

    readonly property string headphones: "AA:00:00:00:00:01"
    readonly property string mouse: "AA:00:00:00:00:02"

    function device(address, name, connected) {
        return {address: address, name: name, connected: connected, connectionKnown: true, blocked: false};
    }

    Component {
        id: settings
        Settings.BluetoothSettingsPage { width: 380; height: 220 }
    }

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
                property string adapterAction: ""
                property int discoverableSeconds: -1
                function setDiscoverable(address, value) {
                    writes = writes.concat([{address: address, discoverable: value}]);
                    return true;
                }
                function renameAdapter(address, name) {
                    writes = writes.concat([{address: address, name: name}]);
                    return true;
                }
                property string deviceAdapter: face.adapter?.address ?? ""
                property string readoutAdapter: ""
                property var connectedDevices: []
                property var storedDevices: ({})
                readonly property var pairedDevices: storedDevices[deviceAdapter] ?? []
                property string deviceBusyAddress: ""
                property string deviceAction: ""
                property bool deviceConnecting: false
                property string deviceError: ""
                property var deviceRequests: []
                property var managementRequests: []
                function validDeviceName(name) {
                    return !!name.trim() && name.trim().length <= 248 && !/[\x00-\x1f]/.test(name);
                }
                function validAdapterName(name) {
                    return validDeviceName(name) && name.trim().length <= 247;
                }
                function renameDevice(adapter, address, name) {
                    managementRequests = managementRequests.concat([{adapter: adapter, address: address, name: name}]);
                    return true;
                }
                function forgetDevice(adapter, address) {
                    managementRequests = managementRequests.concat([{adapter: adapter, address: address}]);
                    return true;
                }
                function setDeviceTrusted(adapter, address, trusted) {
                    managementRequests = managementRequests.concat([{adapter: adapter, address: address, trusted: trusted}]);
                    deviceError = "";
                    deviceAction = trusted ? "trust" : "untrust";
                    deviceBusyAddress = address;
                    return true;
                }
                function setDeviceBlocked(adapter, address, blocked) {
                    managementRequests = managementRequests.concat([{adapter: adapter, address: address, blocked: blocked}]);
                    deviceError = "";
                    deviceAction = blocked ? "block" : "unblock";
                    deviceBusyAddress = address;
                    return true;
                }
                property bool scanning: false
                property bool discoveryOpen: false
                property var nearbyDevices: []
                property string pairingAddress: ""
                property string pairingName: ""
                property string pairingPrompt: ""
                property string pairingCode: ""
                property string discoveryError: ""
                property var scans: []
                property var pairRequests: []
                property var answers: []
                function startDiscovery(adapter) {
                    scans = scans.concat(adapter);
                    discoveryOpen = true;
                    scanning = true;
                    nearbyDevices = [];
                    discoveryError = "";
                    return true;
                }
                function stopDiscovery() { scanning = false; }
                function closeDiscovery() {
                    stopDiscovery();
                    discoveryOpen = false;
                    pairingAddress = "";
                    pairingPrompt = "";
                    pairingCode = "";
                    nearbyDevices = [];
                    discoveryError = "";
                }
                function pairDevice(adapter, address) {
                    pairRequests = pairRequests.concat([{adapter: adapter, address: address}]);
                    stopDiscovery();
                    pairingName = nearbyDevices.find(device => device.address === address).name;
                    pairingAddress = address;
                    return true;
                }
                function answerPairing(accepted, code) {
                    answers = answers.concat([{accepted: accepted, code: code}]);
                    pairingPrompt = "";
                    pairingCode = "";
                    if (!accepted) {
                        pairingAddress = "";
                        discoveryError = "Pairing declined.";
                    }
                    return true;
                }
                function setDeviceConnected(adapter, address, connected) {
                    deviceRequests = deviceRequests.concat([{adapter: adapter, address: address, connected: connected}]);
                    return true;
                }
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

    function test_displayFollowsSelectedAdapter() {
        const w = createTemporaryObject(fixture, testCase);
        const b = w.face;
        const p = w.provider;
        const label = findChild(b, "bluetoothFaceValue");
        b.visible = true;
        p.readoutAdapter = internal.address;
        p.connectedDevices = [
            {name: "Mouse", batteryPercentage: 88}, {name: "Keyboard", batteryPercentage: 0},
            {name: "Headphones", batteryPercentage: 42}, {name: "Pen", batteryPercentage: 99},
            {name: "Gamepad"}, {name: "Invalid", batteryPercentage: 101}, {name: "Unknown", batteryPercentage: "0"}
        ];
        compare(b.implicitWidth, 40);
        verify(!label.visible && !b.summary.includes("Mouse"));
        b.displaySettings = {display: "count"};
        verify(label.visible);
        compare(label.text, "7");
        verify(b.Accessible.description.includes("7 connected devices"));
        b.displaySettings = {display: "battery"};
        compare(label.text, "0% · 42% · 88%");
        verify(b.summary.includes("Keyboard · 0%") && b.summary.includes("+1 more"));
        compare(p.connectedDevices[0].name, "Mouse");
        w.prefs.preferredBluetoothAdapter = usb.address;
        verify(!label.visible && !b.summary.includes("Keyboard"));
        p.adapters = [internal, Object.assign({}, usb, {powered: true})];
        verify(!label.visible);
        p.connectedDevices = [{name: "Gamepad"}];
        p.readoutAdapter = usb.address;
        verify(!label.visible && b.summary.includes("No battery"));
        p.connectedDevices = [{name: "Gamepad", batteryPercentage: 100}];
        compare(label.text, "100%");
        b.displaySettings = {display: "count"};
        compare(label.text, "1");
        p.connectedDevices = [];
        compare(label.text, "0");
        p.available = false;
        verify(!label.visible && b.summary.includes("unavailable"));
        compare(p.writes, []);
    }

    function test_readoutGeometry_data() {
        return [
            {tag: "top-inline", edge: "top", thickness: 32, layout: "inline", column: false},
            {tag: "bottom-short", edge: "bottom", thickness: 24, layout: "stacked", column: true},
            {tag: "left-narrow", edge: "left", thickness: 24, layout: "inline", column: true},
            {tag: "right-stack", edge: "right", thickness: 40, layout: "stacked", column: true}
        ];
    }

    function test_readoutGeometry(data) {
        const w = createTemporaryObject(fixture, testCase);
        const b = w.face;
        b.visible = true;
        b.edge = data.edge;
        if (b.vertical) b.width = data.thickness;
        else b.height = data.thickness;
        w.provider.readoutAdapter = internal.address;
        w.provider.connectedDevices = [100, 8, 63].map(level => ({name: "Device " + level, batteryPercentage: level}));
        const label = findChild(b, "bluetoothFaceValue");
        const icon = findChild(b, "bluetoothFaceIcon");
        const inset = b.vertical ? 1 : 6;
        for (const order of ["icon-first", "value-first"]) {
            for (const alignment of ["left", "center", "right"]) {
                const sizes = [];
                for (const emphasis of ["icon", "equal", "value"]) {
                    b.displaySettings = {display: "battery", layout: data.layout, order, emphasis, stackAlignment: alignment};
                    wait(0);
                    compare(b.stackedReadout, data.column);
                    compare(label.text, b.vertical ? "8%\n63%\n100%" : "8% · 63% · 100%");
                    verify(!label.truncated && label.contentWidth <= label.width + 1 && label.contentHeight <= label.height + 1);
                    const first = order === "icon-first" ? icon : label;
                    const last = first === icon ? label : icon;
                    verify(data.column ? first.y + first.height <= last.y + 0.01 : first.x + first.width <= last.x + 0.01);
                    for (const item of [icon, label]) {
                        const start = item.mapToItem(b, 0, 0);
                        const end = item.mapToItem(b, item.width, item.height);
                        verify(start.x >= -1 && start.y >= -1 && end.x <= b.width + 1 && end.y <= b.height + 1);
                        if (data.column) {
                            const f = alignment === "left" ? 0 : alignment === "right" ? 1 : 0.5;
                            fuzzyCompare(item.mapToItem(b, item.width * f, 0).x, inset + f * (b.width - 2 * inset), 0.51);
                        }
                    }
                    sizes.push(icon.width / label.font.pixelSize);
                }
                verify(sizes[0] > sizes[1] && sizes[1] > sizes[2]);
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

    function test_temporaryVisibilityInBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        const provider = w.provider;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs, visible: false});
        const radio = Object.assign({}, internal, {discoverable: false, discoverableTimeout: 15});
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            provider.adapters = [radio, usb];
            const start = findChild(view, "bluetoothVisibilityStart");
            const status = findChild(view, "bluetoothVisibilityStatus");
            const stop = findChild(view, "bluetoothVisibilityStop");
            verify(start.visible && start.enabled && start.text.includes("0:15") && !stop.visible);
            findChild(view, "bluetoothStartDiscovery").click();
            verify(provider.scanning);
            provider.closeDiscovery();
            compare(provider.writes, []);
            start.click();
            compare(provider.writes, [{address: internal.address, discoverable: true}]);
            provider.adapterAction = "show";
            provider.busy = true;
            verify(!start.enabled && !stop.visible);
            provider.adapters = [Object.assign({}, radio, {discoverable: true}), usb];
            provider.busy = false;
            provider.adapterAction = "";
            provider.discoverableSeconds = 14;
            verify(!start.visible && stop.visible && stop.enabled && status.visible);
            verify(status.text.includes("0:14"));
            provider.discoverableSeconds = 3;
            verify(status.text.includes("0:03"));
            compare(provider.writes.length, 1);
            stop.click();
            compare(provider.writes[1], {address: internal.address, discoverable: false});
            provider.discoverableSeconds = 0;
            verify(stop.visible && !start.visible);
            provider.adapters = [radio, usb];
            verify(start.visible && !stop.visible);
            compare(provider.writes.length, 2);
            provider.writes = [];
        }
    }

    function test_visibilityLimitsAndExternalState() {
        const w = createTemporaryObject(fixture, testCase);
        const start = findChild(w.panel, "bluetoothVisibilityStart");
        const stop = findChild(w.panel, "bluetoothVisibilityStop");
        for (const timeout of [0, 181]) {
            w.provider.adapters = [Object.assign({}, internal, {discoverable: false, discoverableTimeout: timeout})];
            verify(start.enabled && start.text.includes("3:00"));
        }
        w.provider.adapters = [Object.assign({}, usb, {discoverable: false, discoverableTimeout: 60})];
        verify(!start.visible || !start.enabled);
        w.provider.adapters = [Object.assign({}, internal, {discoverable: false})];
        verify(!start.visible || !start.enabled);
        w.provider.adapters = [Object.assign({}, internal, {discoverable: true})];
        verify(stop.visible && stop.enabled && !start.visible);
        compare(w.provider.writes, []);
        stop.click();
        compare(w.provider.writes, [{address: internal.address, discoverable: false}]);
    }

    function test_heldVisibilityActionCannotFollowSelection() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        for (const visible of [false, true]) {
            const state = {powered: true, discoverable: visible, discoverableTimeout: 15};
            w.provider.adapters = [Object.assign({}, internal, state), Object.assign({}, usb, state)];
            w.prefs.preferredBluetoothAdapter = internal.address;
            const action = findChild(w.panel, visible ? "bluetoothVisibilityStop" : "bluetoothVisibilityStart");
            action.forceActiveFocus(Qt.TabFocusReason);
            keyPress(Qt.Key_Space);
            verify(action.pressed);
            w.prefs.preferredBluetoothAdapter = usb.address;
            keyRelease(Qt.Key_Space);
            compare(w.provider.writes, []);
        }
    }

    function test_advertisedNameIsEditedOnlyInSettings() {
        const w = createTemporaryObject(fixture, testCase);
        const provider = w.provider;
        const state = {powered: true, discoverable: false, discoverableTimeout: 15};
        provider.adapters = [Object.assign({}, internal, state), Object.assign({}, usb, state)];
        const widgetEdit = findChild(w.panel, "bluetoothChangeName");
        verify(!widgetEdit || !widgetEdit.visible);
        w.panel.visible = false;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs});
        const edit = findChild(page, "bluetoothChangeName");
        edit.click();
        const field = findChild(page, "bluetoothAdapterNameField");
        const save = findChild(page, "bluetoothSaveName");
        compare(field.text, internal.name);
        verify(!save.enabled);
        for (const invalid of ["  ", "bad\x01", "a".repeat(248)]) {
            field.text = invalid;
            verify(!save.enabled);
        }
        field.text = "Draft";
        findChild(page, "bluetoothCancelName").click();
        verify(!field.visible);
        edit.click();
        compare(field.text, internal.name);
        field.text = "Draft";
        w.prefs.preferredBluetoothAdapter = usb.address;
        verify(!field.visible);
        compare(provider.writes, []);
        edit.click();
        field.text = "Travel computer";
        verify(save.enabled);
        save.click();
        compare(provider.writes, [{address: usb.address, name: "Travel computer"}]);
        provider.adapters = [internal, Object.assign({}, usb, state, {name: "Travel computer"})];
        verify(!field.visible);
        verify(findChild(page, "bluetoothAdapterSelector").text.includes("Travel computer"));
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

    function test_pairedDevicesOnSelectedAdapter() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        w.provider.storedDevices = {
            [internal.address]: [device(headphones, "Headphones", false), device(mouse, "Mouse", true)],
            [usb.address]: [device(headphones, "USB headphones", false)]
        };
        const action = findChild(w.panel, "bluetoothDeviceAction-" + headphones);
        const state = findChild(w.panel, "bluetoothDeviceState-" + headphones);
        compare(action.Accessible.name, "Connect Headphones");
        compare(state.text, "Disconnected");
        action.click();
        compare(w.provider.deviceRequests, [{adapter: internal.address, address: headphones, connected: true}]);
        compare(state.text, "Disconnected");
        w.provider.deviceConnecting = true;
        w.provider.deviceBusyAddress = headphones;
        compare(state.text, "Connecting…");
        verify(!action.enabled && !findChild(w.panel, "bluetoothPowerSwitch").enabled);
        compare(findChild(w.panel, "bluetoothDeviceState-" + mouse).text, "Connected");

        w.provider.storedDevices = {[internal.address]: [device(headphones, "Headphones", true), device(mouse, "Mouse", true)],
                                    [usb.address]: [device(headphones, "USB headphones", false)]};
        w.provider.deviceBusyAddress = "";
        compare(findChild(w.panel, action.objectName), action);
        compare(action.Accessible.name, "Disconnect Headphones");
        action.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(w.provider.deviceRequests[1], {adapter: internal.address, address: headphones, connected: false});
        w.provider.deviceError = "Headphones could not be disconnected.";
        const feedback = findChild(w.panel, "bluetoothDeviceError");
        compare(feedback.text, w.provider.deviceError);
        compare(feedback.parent, state.parent);
        compare(state.text, "Connected");
        w.provider.storedDevices = {[internal.address]: [device(mouse, "Mouse", true)],
                                    [usb.address]: [device(headphones, "USB headphones", false)]};
        tryVerify(() => {
            const missing = findChild(w.panel, "bluetoothDeviceError");
            return missing && missing.visible && missing.text === w.provider.deviceError;
        });
        w.provider.deviceError = "";

        w.prefs.preferredBluetoothAdapter = usb.address;
        tryVerify(() => !findChild(w.panel, "bluetoothDeviceAction-" + mouse));
        const usbAction = findChild(w.panel, "bluetoothDeviceAction-" + headphones);
        compare(usbAction.Accessible.name, "Connect USB headphones");
        verify(!usbAction.enabled);
        verify(findChild(w.panel, "bluetoothPairedStatus").text.includes("Turn on"));
        compare(w.provider.deviceRequests.length, 2);
    }

    function test_devicePressDoesNotFollowSelectionOrConnectionChanges() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        w.provider.adapters = [internal, Object.assign({}, usb, {powered: true})];
        const disconnected = device(headphones, "Earbuds", false);
        w.provider.storedDevices = {[internal.address]: [disconnected], [usb.address]: [disconnected]};
        const id = "bluetoothDeviceAction-" + headphones;
        function pressButton() {
            const button = findChild(w.panel, id);
            tryVerify(() => button.width > 0 && button.height > 0);
            waitForPolish(w.panel);
            button.forceActiveFocus(Qt.TabFocusReason);
            waitForRendering(w.contentItem);
            const point = button.mapToItem(w.contentItem, button.width / 2, button.height / 2);
            mousePress(w.contentItem, point.x, point.y, Qt.LeftButton);
            verify(button.pressed, "Expected an active press at (" + point.x + ", " + point.y + ") on " + button.Accessible.name);
            return point;
        }
        const first = pressButton();
        w.prefs.preferredBluetoothAdapter = usb.address;
        mouseRelease(w.contentItem, first.x, first.y, Qt.LeftButton);
        compare(w.provider.deviceRequests, []);

        const second = pressButton();
        w.provider.storedDevices = {[usb.address]: [device(headphones, "Earbuds", true)]};
        mouseRelease(w.contentItem, second.x, second.y, Qt.LeftButton);
        compare(w.provider.deviceRequests, []);
        findChild(w.panel, id).click();
        compare(w.provider.deviceRequests, [{adapter: usb.address, address: headphones, connected: false}]);
    }

    function test_pairedDeviceEmptyAndUnknownStates() {
        const w = createTemporaryObject(fixture, testCase);
        const status = findChild(w.panel, "bluetoothPairedStatus");
        compare(status.text, "No paired devices on this adapter.");
        w.provider.loading = true;
        compare(status.text, "Loading paired devices…");
        w.provider.loading = false;
        w.provider.storedDevices = {[internal.address]: [Object.assign(device(headphones, "Same name", false), {blocked: true}),
                                                 Object.assign(device(mouse, "Same name", false), {connectionKnown: false})]};
        const blocked = findChild(w.panel, "bluetoothDeviceAction-" + headphones);
        const unknown = findChild(w.panel, "bluetoothDeviceAction-" + mouse);
        verify(blocked.Accessible.name.includes(headphones) && unknown.Accessible.name.includes(mouse));
        verify(!blocked.enabled && !unknown.enabled);
        compare(findChild(w.panel, "bluetoothDeviceState-" + headphones).text, "Blocked");
        compare(findChild(w.panel, "bluetoothDeviceState-" + mouse).text, "Connection status unknown");
        compare(w.provider.deviceRequests, []);
    }

    function test_manyDevicesRemainKeyboardReachableInBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        const devices = Array.from({length: 16}, (_, i) => device("AA:BB:CC:DD:EE:" + i.toString(16).toUpperCase().padStart(2, "0"),
            "Headphones with a longer name " + i, false));
        w.provider.storedDevices = {[internal.address]: devices};
        w.requestActivate();
        tryCompare(w, "active", true);
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: w.provider, preferences: w.prefs, visible: false});
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            tryVerify(() => findChild(view, "bluetoothDeviceAction-" + devices[15].address) !== null);
            const button = findChild(view, "bluetoothDeviceAction-" + devices[15].address);
            const viewport = view === page ? page.contentItem : findChild(w.panel, "bluetoothPanelScroll").contentItem;
            tryVerify(() => viewport.contentHeight > viewport.height);
            button.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => viewport.contentY > 0);
            const y = button.mapToItem(viewport, 0, 0).y;
            verify(y >= 0 && y + button.height <= viewport.height + 1);
            keyClick(Qt.Key_Space);
        }
        compare(w.provider.deviceRequests.length, 2);
    }

    function test_batteryAndManagementStatus() {
        const w = createTemporaryObject(fixture, testCase);
        const provider = w.provider;
        const headset = device(headphones, "Headphones", true);
        const mouseDevice = device(mouse, "Mouse", false);
        provider.storedDevices = {[internal.address]: [headset, mouseDevice]};
        const state = findChild(w.panel, "bluetoothDeviceState-" + headphones);
        const manage = findChild(w.panel, "bluetoothManage-" + headphones);
        const action = findChild(w.panel, "bluetoothDeviceAction-" + headphones);
        compare(state.text, "Connected");
        for (const level of [71, 0, 100, -1, 101, null, "0", undefined]) {
            provider.storedDevices = {[internal.address]: [Object.assign({}, headset, {batteryPercentage: level}), mouseDevice]};
            const supported = [71, 0, 100].includes(level);
            compare(state.text, supported ? "Connected · " + level + "%" : "Connected");
            compare(action.Accessible.description, supported ? "Connected, battery " + level + "%" : "Connected");
            compare(findChild(w.panel, "bluetoothDeviceState-" + mouse).text, "Disconnected");
        }
        provider.deviceBusyAddress = headphones;
        provider.deviceAction = "rename";
        compare(state.text, "Renaming…");
        verify(!manage.enabled && !action.enabled);
        provider.deviceAction = "forget";
        compare(state.text, "Forgetting…");
        compare(provider.managementRequests, []);
    }

    function test_managePairedDevicesInBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        w.height = 390;
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs, visible: false});
        const devices = Array.from({length: 16}, (_, i) => device("AA:BB:CC:DD:EE:" + i.toString(16).padStart(2, "0"),
            "Same name", true));
        const last = devices[15];
        provider.storedDevices = {[usb.address]: devices};
        w.prefs.preferredBluetoothAdapter = usb.address;
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            const viewport = view === page ? page.contentItem : findChild(view, "bluetoothPanelScroll").contentItem;
            const manage = findChild(view, "bluetoothManage-" + last.address);
            verify(manage.enabled && manage.Accessible.name.includes(last.address));
            verify(!findChild(view, "bluetoothDeviceAction-" + last.address).enabled);
            tryVerify(() => viewport.contentHeight > viewport.height && manage.height > 0);
            manage.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => viewport.contentY > 0);
            keyClick(Qt.Key_Space);
            const entry = findChild(view, "bluetoothRenameField");
            const cancel = findChild(view, "bluetoothCancelManagement");
            const rename = findChild(view, "bluetoothRenameDevice");
            const ask = findChild(view, "bluetoothAskForget");
            const forget = findChild(view, "bluetoothConfirmForget");
            tryCompare(entry, "activeFocus", true);
            compare(entry.selectedText, last.name);
            verify(!rename.enabled);
            tryVerify(() => entry.mapToItem(viewport, 0, 0).y >= 0
                && ask.mapToItem(viewport, 0, ask.height).y <= viewport.height + 1);
            for (const invalid of ["  ", "test\x01", "a".repeat(249)]) {
                entry.text = invalid;
                verify(!rename.enabled);
            }
            entry.text = " My headset ";
            verify(rename.enabled);
            provider.loading = true;
            verify(!rename.enabled && !ask.enabled);
            provider.loading = false;
            keyClick(Qt.Key_Return);
            compare(provider.managementRequests, [{adapter: usb.address, address: last.address, name: "My headset"}]);
            compare(entry.text, "");
            provider.deviceError = "Rename denied.";
            const error = findChild(view, "bluetoothDeviceError");
            compare(error.parent, findChild(view, "bluetoothDeviceState-" + last.address).parent);
            provider.deviceError = "";
            manage.click();
            ask.click();
            tryCompare(cancel, "activeFocus", true);
            verify(!entry.visible && forget.visible);
            verify(findChild(view, "bluetoothForgetMessage").text.includes(usb.address));
            verify(findChild(view, "bluetoothManagedDevice").text.includes(last.name));
            tryVerify(() => forget.mapToItem(viewport, 0, forget.height).y <= viewport.height + 1);
            keyClick(Qt.Key_Space);
            tryCompare(manage, "activeFocus", true);
            verify(!forget.visible && manage.visible);
            compare(provider.managementRequests.length, 1);
            manage.click();
            ask.click();
            forget.click();
            compare(provider.managementRequests[1], {adapter: usb.address, address: last.address});
            verify(!forget.visible && manage.visible);
            provider.managementRequests = [];
        }
        compare(provider.deviceRequests, []);
    }

    function test_manageTrustInBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs, visible: false});
        const headset = device(headphones, "Headphones", true);
        function report(trusted) {
            provider.storedDevices = {[internal.address]: [Object.assign({}, headset, {trusted: trusted})]};
        }
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            report(false);
            findChild(view, "bluetoothManage-" + headphones).click();
            const entry = findChild(view, "bluetoothRenameField");
            const status = findChild(view, "bluetoothTrustStatus");
            const action = findChild(view, "bluetoothTrustAction");
            const viewport = view === page ? page.contentItem : findChild(view, "bluetoothPanelScroll").contentItem;
            tryCompare(entry, "activeFocus", true);
            entry.text = "Unsaved name";
            for (const unknown of [undefined, "false", 1]) {
                report(unknown);
                verify(status.visible);
                compare(status.text, "Trust unavailable");
                verify(!action.visible || !action.enabled);
            }
            report(false);
            compare(status.text, "Not trusted");
            compare(action.text, "Trust device");
            compare(provider.managementRequests, []);
            tryVerify(() => action.visible && action.enabled && action.height > 0);
            action.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => action.mapToItem(viewport, 0, 0).y >= 0
                && action.mapToItem(viewport, 0, action.height).y <= viewport.height + 1);
            keyClick(Qt.Key_Space);
            compare(provider.managementRequests, [{adapter: internal.address, address: headphones, trusted: true}]);
            verify(!action.enabled && !findChild(view, "bluetoothRenameDevice").enabled);
            verify(status.text !== "Trusted");
            report(true);
            provider.deviceBusyAddress = "";
            provider.deviceAction = "";
            compare(status.text, "Trusted");
            compare(action.text, "Revoke trust");
            action.click();
            compare(provider.managementRequests[1], {adapter: internal.address, address: headphones, trusted: false});
            provider.deviceError = "Permission denied.";
            provider.deviceBusyAddress = "";
            provider.deviceAction = "";
            const error = findChild(view, "bluetoothTrustError");
            verify(error.visible && error.text === provider.deviceError);
            compare(status.text, "Trusted");
            provider.deviceError = "";
            report(false);
            compare(status.text, "Not trusted");
            compare(entry.text, "Unsaved name");
            findChild(view, "bluetoothAskForget").click();
            verify(!status.visible && !action.visible);
            findChild(view, "bluetoothCancelManagement").click();
            compare(provider.managementRequests.length, 2);
            provider.managementRequests = [];
        }
        compare(provider.deviceRequests, []);
    }

    function test_heldTrustActionCannotReverseAnExternalChangeOrFollowAnAdapter() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const headset = Object.assign(device(headphones, "Headset", true), {trusted: false});
        const trusted = Object.assign({}, headset, {trusted: true});
        w.provider.storedDevices = {[internal.address]: [headset], [usb.address]: [trusted]};
        findChild(w.panel, "bluetoothManage-" + headphones).click();
        tryCompare(findChild(w.panel, "bluetoothRenameField"), "activeFocus", true);
        const action = findChild(w.panel, "bluetoothTrustAction");
        action.forceActiveFocus(Qt.TabFocusReason);
        keyPress(Qt.Key_Space);
        verify(action.pressed);
        w.provider.storedDevices = {[internal.address]: [trusted], [usb.address]: [trusted]};
        keyRelease(Qt.Key_Space);
        compare(action.text, "Revoke trust");
        compare(w.provider.managementRequests, []);
        keyPress(Qt.Key_Space);
        verify(action.pressed);
        w.prefs.preferredBluetoothAdapter = usb.address;
        keyRelease(Qt.Key_Space);
        verify(!action.visible);
        compare(w.provider.managementRequests, []);
    }

    function test_blockAndUnblockInBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs, visible: false});
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            const kind = view === page ? "keyboard" : "mouse";
            const input = Object.assign(device(mouse, "Desk One", true), {inputKind: kind, trusted: true});
            provider.storedDevices = {[internal.address]: [input]};
            const manage = findChild(view, "bluetoothManage-" + mouse);
            const state = findChild(view, "bluetoothDeviceState-" + mouse);
            const connect = findChild(view, "bluetoothDeviceAction-" + mouse);
            const ask = findChild(view, "bluetoothAskBlock");
            const confirm = findChild(view, "bluetoothConfirmBlock");
            const cancel = findChild(view, "bluetoothCancelManagement");
            const warning = findChild(view, "bluetoothInputWarning");
            for (const block of [true, false]) {
                manage.click();
                verify(ask.visible && ask.enabled);
                compare(ask.text, block ? "Block device…" : "Unblock device…");
                ask.click();
                tryCompare(cancel, "activeFocus", true);
                verify(confirm.visible && !findChild(view, "bluetoothConfirmForget").visible);
                compare(confirm.text, block ? "Block" : "Unblock");
                verify(findChild(view, "bluetoothManagedDevice").text.includes(input.name));
                verify(findChild(view, "bluetoothBlockMessage").text.includes(internal.address));
                compare(warning.visible, block);
                if (block) verify(warning.text.toLowerCase().includes(kind));
                keyClick(Qt.Key_Space);
                tryCompare(manage, "activeFocus", true);
                compare(provider.managementRequests, []);
                manage.click();
                ask.click();
                confirm.click();
                compare(provider.managementRequests, [{adapter: internal.address, address: mouse, blocked: block}]);
                verify(manage.visible && !manage.enabled && !connect.enabled);
                compare(state.text, block ? "Blocking…" : "Unblocking…");
                provider.storedDevices = {[internal.address]: [Object.assign({}, input, {blocked: block, connected: false})]};
                provider.deviceBusyAddress = "";
                provider.deviceAction = "";
                compare(state.text, block ? "Blocked" : "Disconnected");
                compare(connect.enabled, !block);
                provider.managementRequests = [];
            }
        }
        compare(provider.deviceRequests, []);
    }

    function test_blockWarningDependsOnLiveInputAndKnownBlockState() {
        const w = createTemporaryObject(fixture, testCase);
        const ask = findChild(w.panel, "bluetoothAskBlock");
        const cancel = findChild(w.panel, "bluetoothCancelManagement");
        const warning = findChild(w.panel, "bluetoothInputWarning");
        for (const blocked of [undefined, "false", 1]) {
            w.provider.storedDevices = {[internal.address]: [Object.assign(device(mouse, "Desk", true), {blocked: blocked})]};
            findChild(w.panel, "bluetoothManage-" + mouse).click();
            verify(!ask.visible || !ask.enabled);
            cancel.click();
        }
        for (const kind of ["keyboard", "", "input", "unknown"]) {
            const row = Object.assign(device(mouse, "Desk", kind !== "keyboard"), {inputKind: kind});
            w.provider.storedDevices = {[internal.address]: [row]};
            findChild(w.panel, "bluetoothManage-" + mouse).click();
            ask.click();
            verify(findChild(w.panel, "bluetoothConfirmBlock").visible);
            compare(warning.visible, kind === "input" || kind === "unknown");
            cancel.click();
        }
        compare(w.provider.managementRequests, []);
    }

    function test_heldBlockConfirmationCannotFollowChangedState_data() {
        return [{tag: "adapter"}, {tag: "blocked"}, {tag: "connected"}, {tag: "inputKind"}];
    }

    function test_heldBlockConfirmationCannotFollowChangedState(data) {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const row = Object.assign(device(mouse, "Desk", data.tag === "inputKind"), {inputKind: "keyboard"});
        w.provider.storedDevices = {[internal.address]: [row], [usb.address]: [row]};
        findChild(w.panel, "bluetoothManage-" + mouse).click();
        findChild(w.panel, "bluetoothAskBlock").click();
        tryCompare(findChild(w.panel, "bluetoothCancelManagement"), "activeFocus", true);
        const confirm = findChild(w.panel, "bluetoothConfirmBlock");
        confirm.forceActiveFocus(Qt.TabFocusReason);
        keyPress(Qt.Key_Space);
        verify(confirm.pressed);
        if (data.tag === "adapter")
            w.prefs.preferredBluetoothAdapter = usb.address;
        else
            w.provider.storedDevices = {[internal.address]: [Object.assign({}, row, {[data.tag]: data.tag === "inputKind" ? "mouse" : true})]};
        keyRelease(Qt.Key_Space);
        verify(!confirm.visible);
        compare(w.provider.managementRequests, []);
    }

    function test_forgetConfirmationCannotFollowAnotherDevice() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        const headset = device(headphones, "Headset", true);
        const request = findChild(w.panel, "bluetoothAskForget");
        const confirm = findChild(w.panel, "bluetoothConfirmForget");
        for (const change of ["adapter", "name", "unpaired", "closed", "discovery"]) {
            provider.storedDevices = {[internal.address]: [headset], [usb.address]: [headset]};
            w.prefs.preferredBluetoothAdapter = internal.address;
            findChild(w.panel, "bluetoothManage-" + headphones).click();
            request.click();
            tryVerify(() => confirm.visible && confirm.width > 0 && confirm.height > 0);
            waitForRendering(w.contentItem);
            mousePress(confirm, confirm.width / 2, confirm.height / 2, Qt.LeftButton);
            verify(confirm.pressed);
            if (change === "adapter") w.prefs.preferredBluetoothAdapter = usb.address;
            if (change === "name") provider.storedDevices = {[internal.address]: [device(headphones, "Other", true)]};
            if (change === "unpaired") provider.storedDevices = {};
            if (change === "closed") w.panel.enabled = false;
            if (change === "discovery") provider.discoveryOpen = true;
            mouseRelease(confirm, confirm.width / 2, confirm.height / 2, Qt.LeftButton);
            w.panel.enabled = true;
            provider.discoveryOpen = false;
            verify(!confirm.visible, change);
            compare(provider.managementRequests, []);
        }
    }

    function test_discoveryIsExplicitAndResultsSurviveTimeout() {
        const w = createTemporaryObject(fixture, testCase);
        const provider = w.provider;
        const start = findChild(w.panel, "bluetoothStartDiscovery");
        const status = findChild(w.panel, "bluetoothDiscoveryStatus");
        const scan = findChild(w.panel, "bluetoothScan");
        compare(provider.scans, []);
        w.prefs.preferredBluetoothAdapter = usb.address;
        verify(!start.enabled);
        provider.adapters = [internal, Object.assign({}, usb, {powered: true})];
        start.click();
        compare(provider.scans, [usb.address]);
        verify(!start.visible && !findChild(w.panel, "bluetoothPowerSwitch").enabled);
        compare(scan.text, "Stop scan");
        verify(status.text.includes("Scanning"));
        provider.nearbyDevices = [{name: "Speaker", address: headphones}, {name: "Speaker", address: mouse}];
        const row = findChild(w.panel, "bluetoothPair-" + headphones);
        verify(row.Accessible.name.includes(headphones));
        provider.loading = true;
        verify(scan.enabled && !row.enabled);
        verify(!findChild(w.panel, "bluetoothStatus").visible);
        provider.scanning = false;
        verify(!scan.enabled);
        provider.loading = false;
        compare(scan.text, "Scan again");
        verify(row.enabled && row.visible);
        scan.click();
        compare(provider.scans, [usb.address, usb.address]);
        scan.click();
        verify(!provider.scanning && status.text.includes("No devices found"));
        provider.discoveryError = "Could not scan.";
        compare(status.text, provider.discoveryError);
        findChild(w.panel, "bluetoothCancelDiscovery").click();
        verify(start.visible && !provider.discoveryOpen);
        compare(provider.pairRequests, []);
    }

    function test_pairingFromBothSurfaces() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        const page = createTemporaryObject(settings, w.contentItem, {bluetooth: provider, preferences: w.prefs, visible: false});
        const nearby = Array.from({length: 16}, (_, i) => ({
            name: "Accessory " + i, address: "AA:BB:CC:DD:EE:" + i.toString(16).padStart(2, "0")
        }));
        const last = nearby[15];
        last.name = "Long name ".repeat(24);
        nearby[0].name = last.name;
        for (const view of [w.panel, page]) {
            w.panel.visible = view === w.panel;
            page.visible = view === page;
            const viewport = view === page ? page.contentItem : findChild(view, "bluetoothPanelScroll").contentItem;
            const start = findChild(view, "bluetoothStartDiscovery");
            start.click();
            provider.nearbyDevices = nearby;
            const pair = findChild(view, "bluetoothPair-" + last.address);
            verify(findChild(view, "bluetoothNearbyAddress-" + last.address).visible);
            tryVerify(() => viewport.contentHeight > viewport.height && pair.height > 0);
            tryCompare(findChild(view, "bluetoothScan"), "activeFocus", true);
            pair.forceActiveFocus(Qt.TabFocusReason);
            tryVerify(() => viewport.contentY > 0);
            keyClick(Qt.Key_Space);
            compare(provider.pairRequests[provider.pairRequests.length - 1], {adapter: internal.address, address: last.address});
            provider.pairingCode = "000042";
            provider.pairingPrompt = "confirm";
            const code = findChild(view, "bluetoothPairingCode");
            const confirm = findChild(view, "bluetoothApprovePairing");
            const decline = findChild(view, "bluetoothDeclinePairing");
            tryCompare(decline, "activeFocus", true);
            tryVerify(() => code.mapToItem(viewport, 0, 0).y >= 0
                && confirm.mapToItem(viewport, 0, confirm.height).y <= viewport.height + 1);
            compare(code.text, "000042");
            const address = findChild(view, "bluetoothPairingAddress");
            verify(address.visible && address.text === last.address);
            verify(confirm.mapToItem(viewport, confirm.width, 0).x <= viewport.width + 1);
            compare(confirm.text, "Confirm");
            compare(provider.answers, []);
            decline.click();
            compare(provider.answers, [{accepted: false, code: ""}]);
            verify(!code.visible && findChild(view, "bluetoothDiscoveryStatus").text.includes("declined"));
            findChild(view, "bluetoothPair-" + last.address).click();
            provider.pairingCode = "123456";
            provider.pairingPrompt = "confirm";
            confirm.click();
            compare(provider.answers[1], {accepted: true, code: ""});
            verify(!confirm.visible && !code.visible);
            provider.closeDiscovery();
            provider.storedDevices = {[internal.address]: [device(last.address, last.name, true)]};
            verify(findChild(view, "bluetoothDeviceAction-" + last.address).visible);
            provider.storedDevices = {};
            provider.answers = [];
        }
    }

    function test_heldConfirmationCannotApproveAReplacedPasskey() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        findChild(w.panel, "bluetoothStartDiscovery").click();
        provider.nearbyDevices = [{address: headphones, name: "Headphones"}];
        findChild(w.panel, "bluetoothPair-" + headphones).click();
        provider.pairingCode = "000001";
        provider.pairingPrompt = "confirm";
        const button = findChild(w.panel, "bluetoothApprovePairing");
        tryVerify(() => button.width > 0 && button.height > 0);
        waitForRendering(w.contentItem);
        mousePress(button, button.width / 2, button.height / 2, Qt.LeftButton);
        verify(button.pressed);
        provider.pairingCode = "000002";
        mouseRelease(button, button.width / 2, button.height / 2, Qt.LeftButton);
        compare(provider.answers, []);
        button.click();
        compare(provider.answers, [{accepted: true, code: ""}]);
    }

    function test_pairingEntryAndCancellation() {
        const w = createTemporaryObject(fixture, testCase);
        w.requestActivate();
        tryCompare(w, "active", true);
        const provider = w.provider;
        findChild(w.panel, "bluetoothStartDiscovery").click();
        provider.nearbyDevices = [{address: headphones, name: "Headphones"}];
        findChild(w.panel, "bluetoothPair-" + headphones).click();
        const entry = findChild(w.panel, "bluetoothPairingEntry");
        const approve = findChild(w.panel, "bluetoothApprovePairing");
        const decline = findChild(w.panel, "bluetoothDeclinePairing");
        for (const prompt of ["displayPin", "displayPasskey"]) {
            provider.pairingPrompt = prompt;
            provider.pairingCode = "123456";
            verify(!entry.visible && !approve.visible && decline.text === "Cancel pairing");
            verify(findChild(w.panel, "bluetoothPairingCode").visible);
        }
        provider.pairingCode = "";
        provider.pairingPrompt = "pin";
        tryCompare(entry, "activeFocus", true);
        verify(!approve.enabled);
        entry.text = "0123abcd";
        verify(approve.enabled);
        provider.pairingPrompt = "passkey";
        compare(entry.text, "");
        entry.text = "12345A";
        verify(!approve.enabled);
        entry.text = "012345";
        verify(approve.enabled);
        keyClick(Qt.Key_Return);
        compare(provider.answers, [{accepted: true, code: "012345"}]);
        compare(entry.text, "");
        provider.pairingPrompt = "authorize";
        verify(!entry.visible && approve.visible && approve.enabled);
        approve.click();
        compare(provider.answers[1], {accepted: true, code: ""});
        provider.pairingPrompt = "pin";
        entry.text = "abcd";
        w.panel.enabled = false;
        compare(entry.text, "");
        verify(!provider.discoveryOpen && !entry.visible);
        compare(provider.answers.length, 2);
    }
}
