pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BluetoothSelection.js" as Selection

ColumnLayout {
    id: root
    required property var bluetooth
    required property var adapter
    required property bool canUseAdapter
    required property bool canManage
    signal keyboardFocusRequested(Item control)

    readonly property bool current: !!adapter && bluetooth.deviceAdapter === adapter.address
    readonly property var devices: current ? bluetooth.pairedDevices : []
    // Key the delegates by address so a connection update preserves keyboard focus and a held press.
    readonly property string addresses: devices.map(device => device.address).join("\n")
    readonly property var devicesByAddress: {
        const rows = {};
        for (const device of devices) rows[device.address] = device;
        return rows;
    }
    property string requestedAdapter: ""
    property string requestedDevice: ""
    readonly property string errorText: current ? bluetooth.deviceError : ""
    readonly property bool inlineError: !!errorText && requestedAdapter === adapter?.address && !!devicesByAddress[requestedDevice]
    readonly property bool powered: !!adapter && adapter.powerKnown && adapter.powered && !adapter.blocked
    visible: !!adapter
    spacing: 6

    component ErrorLabel: Label {
        objectName: visible ? "bluetoothDeviceError" : ""
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }

    Label {
        Layout.topMargin: 8
        Layout.fillWidth: true
        visible: !manager.visible
        text: qsTr("Paired devices")
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }
    Label {
        objectName: "bluetoothPairedStatus"
        Layout.fillWidth: true
        visible: !manager.visible && text !== ""
        text: {
            if (!root.current) return "";
            if (root.bluetooth.loading && !root.devices.length) return qsTr("Loading paired devices…");
            if (root.adapter.powerKnown && !root.adapter.blocked && !root.adapter.powered)
                return qsTr("Turn on this adapter to connect a paired device.");
            if (!root.devices.length && !root.bluetooth.deviceError && !root.bluetooth.error)
                return qsTr("No paired devices on this adapter.");
            return "";
        }
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
    }
    ErrorLabel { text: root.inlineError || manager.visible ? "" : root.errorText }
    BluetoothDeviceManager {
        id: manager
        Layout.fillWidth: true
        bluetooth: root.bluetooth
        adapter: root.adapter
        devicesByAddress: root.devicesByAddress
        canManage: root.current && root.canManage
        onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
        onSubmitted: (adapterAddress, address) => {
            root.requestedAdapter = adapterAddress;
            root.requestedDevice = address;
        }
        onDismissed: address => Qt.callLater(() => {
            const index = root.devices.findIndex(device => device.address === address);
            if (index >= 0 && root.visible && !manager.visible)
                rows.itemAt(index)?.manageButton.forceActiveFocus(Qt.TabFocusReason);
        })
    }
    Repeater {
        id: rows
        model: root.addresses ? root.addresses.split("\n") : []
        delegate: RowLayout {
            id: row
            required property string modelData
            readonly property var device: root.devicesByAddress[modelData]
            readonly property string name: Selection.label(device, root.devices)
            readonly property bool pending: root.bluetooth.deviceBusyAddress === modelData
            readonly property alias manageButton: manage
            readonly property string status: {
                if (pending) {
                    if (root.bluetooth.deviceAction === "block") return qsTr("Blocking…");
                    if (root.bluetooth.deviceAction === "unblock") return qsTr("Unblocking…");
                    if (root.bluetooth.deviceAction === "trust" || root.bluetooth.deviceAction === "untrust")
                        return qsTr("Updating trust…");
                    if (root.bluetooth.deviceAction === "rename") return qsTr("Renaming…");
                    if (root.bluetooth.deviceAction === "forget") return qsTr("Forgetting…");
                    return root.bluetooth.deviceConnecting ? qsTr("Connecting…") : qsTr("Disconnecting…");
                }
                if (device?.blocked === true) return qsTr("Blocked");
                if (!device?.connectionKnown) return qsTr("Connection status unknown");
                return device.connected ? qsTr("Connected") : qsTr("Disconnected");
            }
            readonly property var battery: device?.batteryPercentage
            readonly property bool hasBattery: Number.isInteger(battery) && battery >= 0 && battery <= 100
            visible: !manager.visible
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: row.device?.name ?? ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: ShellTheme.onSurface
                    font.family: ShellTheme.fontFamily
                }
                Label {
                    Layout.fillWidth: true
                    visible: row.name !== row.device?.name
                    text: row.modelData
                    wrapMode: Text.WrapAnywhere
                    color: ShellTheme.onSurfaceMuted
                    font.family: ShellTheme.fontFamily
                }
                Label {
                    id: stateLabel
                    objectName: "bluetoothDeviceState-" + row.modelData
                    Layout.fillWidth: true
                    text: row.hasBattery ? qsTr("%1 · %2%").arg(row.status).arg(row.battery) : row.status
                    Accessible.name: row.hasBattery ? qsTr("%1, battery %2%").arg(row.status).arg(row.battery) : row.status
                    wrapMode: Text.Wrap
                    color: row.device?.blocked === true ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    font.weight: row.device?.blocked === true ? Font.DemiBold : Font.Normal
                    font.family: ShellTheme.fontFamily
                }
                ErrorLabel {
                    text: root.inlineError && root.requestedDevice === row.modelData ? root.errorText : ""
                }
            }
            ShellButton {
                id: connectionButton
                objectName: "bluetoothDeviceAction-" + row.modelData
                text: row.device?.connected ? qsTr("Disconnect") : qsTr("Connect")
                enabled: root.current && root.canUseAdapter && root.powered && row.device?.connectionKnown === true
                    && (row.device.connected || !row.device.blocked)
                Accessible.name: row.device?.connected ? qsTr("Disconnect %1").arg(row.name) : qsTr("Connect %1").arg(row.name)
                Accessible.description: stateLabel.Accessible.name
                onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(connectionButton)

                property string pressedAdapter: ""
                property bool pressedConnected: false
                onPressed: {
                    pressedAdapter = root.adapter?.address ?? "";
                    pressedConnected = row.device?.connected === true;
                }
                onClicked: {
                    if (enabled && root.adapter.address === pressedAdapter && row.device.connected === pressedConnected
                            && root.bluetooth.setDeviceConnected(pressedAdapter, row.modelData, !pressedConnected)) {
                        root.requestedAdapter = pressedAdapter;
                        root.requestedDevice = row.modelData;
                    }
                }
            }
            ShellToolButton {
                id: manage
                objectName: "bluetoothManage-" + row.modelData
                text: "⋯"
                font.pixelSize: 18
                enabled: root.current && root.canManage && !!row.device
                Accessible.name: qsTr("Manage %1").arg(row.name)
                ToolTip.text: qsTr("Manage device")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                property string pressedAdapter: ""
                property string pressedName: ""
                onPressed: {
                    pressedAdapter = root.adapter?.address ?? "";
                    pressedName = row.device?.name ?? "";
                }
                onClicked: {
                    if (enabled && root.adapter.address === pressedAdapter && row.device.name === pressedName)
                        manager.open(row.device);
                }
                onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(manage)
            }
        }
    }
}
