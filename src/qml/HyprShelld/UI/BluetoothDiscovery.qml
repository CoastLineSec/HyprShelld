pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BluetoothSelection.js" as Selection

ColumnLayout {
    id: root
    required property var bluetooth
    required property string adapterAddress
    signal keyboardFocusRequested(Item control)

    readonly property bool pairing: !!bluetooth.pairingAddress
    readonly property var devices: visible && !pairing ? bluetooth.nearbyDevices : []
    readonly property string addresses: devices.map(device => device.address).join("\n")
    visible: !!adapterAddress && bluetooth.deviceAdapter === adapterAddress && bluetooth.discoveryOpen
    spacing: 6

    function focusScan() {
        if (visible && enabled && !pairing) {
            scan.forceActiveFocus(Qt.TabFocusReason);
            keyboardFocusRequested(scan);
        }
    }
    onVisibleChanged: if (visible) Qt.callLater(focusScan)
    onPairingChanged: if (!pairing) Qt.callLater(focusScan)

    RowLayout {
        visible: !root.pairing
        Layout.fillWidth: true
        ShellButton {
            id: scan
            objectName: "bluetoothScan"
            Layout.fillWidth: true
            enabled: root.bluetooth.scanning || !root.bluetooth.loading
            text: root.bluetooth.scanning ? qsTr("Stop scan") : qsTr("Scan again")
            property bool wasScanning: false
            property string pressedAdapter: ""
            onPressed: {
                wasScanning = root.bluetooth.scanning;
                pressedAdapter = root.adapterAddress;
            }
            onClicked: {
                if (pressedAdapter !== root.adapterAddress || wasScanning !== root.bluetooth.scanning) return;
                if (wasScanning) root.bluetooth.stopDiscovery();
                else root.bluetooth.startDiscovery(pressedAdapter);
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(scan)
        }
        ShellButton {
            id: cancel
            objectName: "bluetoothCancelDiscovery"
            Layout.fillWidth: true
            text: qsTr("Cancel")
            onClicked: root.bluetooth.closeDiscovery()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(cancel)
        }
    }
    Label {
        objectName: "bluetoothDiscoveryStatus"
        Layout.fillWidth: true
        visible: !root.pairing
        text: {
            if (root.bluetooth.discoveryError) return root.bluetooth.discoveryError;
            if (root.bluetooth.scanning) return qsTr("Scanning for nearby devices…");
            return root.devices.length ? qsTr("Scan finished.") : qsTr("No devices found. Put your device in pairing mode and scan again.");
        }
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        color: root.bluetooth.discoveryError ? ShellTheme.error : ShellTheme.onSurfaceMuted
        Accessible.role: root.bluetooth.discoveryError ? Accessible.AlertMessage : Accessible.StaticText
    }
    Repeater {
        model: root.addresses ? root.addresses.split("\n") : []
        delegate: RowLayout {
            id: row
            required property string modelData
            readonly property var device: root.devices.find(item => item.address === modelData)
            readonly property string name: Selection.label(device, root.devices)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    id: deviceName
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: row.device?.name || row.modelData
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    font.family: ShellTheme.fontFamily
                    color: ShellTheme.onSurface
                }
                Label {
                    objectName: "bluetoothNearbyAddress-" + row.modelData
                    Layout.fillWidth: true
                    visible: row.name !== deviceName.text
                    text: row.modelData
                    wrapMode: Text.WrapAnywhere
                    font.family: ShellTheme.fontFamily
                    color: ShellTheme.onSurfaceMuted
                }
            }
            ShellButton {
                id: pair
                objectName: "bluetoothPair-" + row.modelData
                enabled: !!row.device && !root.bluetooth.loading
                text: qsTr("Pair")
                Accessible.name: qsTr("Pair %1").arg(row.name)
                property string pressedAdapter: ""
                onPressed: pressedAdapter = root.adapterAddress
                onClicked: {
                    if (row.device && pressedAdapter === root.adapterAddress)
                        root.bluetooth.pairDevice(pressedAdapter, row.modelData);
                }
                onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(pair)
            }
        }
    }
    BluetoothPairingPrompt {
        Layout.fillWidth: true
        visible: root.pairing
        bluetooth: root.bluetooth
        onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
    }
}
