pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BluetoothSelection.js" as Selection

ColumnLayout {
    id: root
    required property var bluetooth
    required property var preferences
    required property Flickable viewport
    property bool allowRename: false

    readonly property var adapters: bluetooth?.adapters ?? []
    readonly property string preferredAddress: preferences?.preferredBluetoothAdapter ?? ""
    readonly property var adapter: Selection.findAdapter(adapters, preferredAddress)
    readonly property string adapterName: Selection.label(adapter, adapters)
    readonly property bool canSelect: preferences?.preferredBluetoothAdapterSupported === true
        && !preferences.busy && !bluetooth?.busy
    readonly property bool canSwitch: !!adapter && !adapter.blocked && adapter.powerKnown === true && bluetooth.available
        && !bluetooth.discoveryOpen && !bluetooth.loading && !bluetooth.busy && !bluetooth.deviceBusyAddress && !preferences?.busy
        && (preferences?.preferredBluetoothAdapterSupported === true || adapters.length === 1)
    property bool expanded: false
    spacing: 6
    function revealFocus(item: Item) {
        if (!viewport) return;
        const y = item.mapToItem(viewport.contentItem, 0, 0).y;
        if (y < viewport.contentY)
            viewport.contentY = y;
        else if (y + item.height > viewport.contentY + viewport.height)
            viewport.contentY = y + item.height - viewport.height;
    }

    onEnabledChanged: {
        if (!enabled) {
            expanded = false;
            if (bluetooth?.discoveryOpen) bluetooth.closeDiscovery();
        }
    }

    Label {
        Layout.fillWidth: true
        text: qsTr("Adapter")
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }
    ShellButton {
        id: selector
        objectName: "bluetoothAdapterSelector"
        Layout.fillWidth: true
        visible: root.adapters.length > 0 || !!root.preferredAddress
        enabled: root.canSelect
        readonly property string selectionLabel: root.preferredAddress
            ? (root.adapter?.address === root.preferredAddress ? root.adapterName : qsTr("%1 (unavailable)").arg(root.preferredAddress))
            : root.adapter ? qsTr("Automatic · %1").arg(root.adapterName) : qsTr("Automatic")
        text: root.expanded ? qsTr("%1  ▴").arg(selectionLabel) : qsTr("%1  ▾").arg(selectionLabel)
        Accessible.name: qsTr("Bluetooth adapter")
        Accessible.description: selectionLabel
        onVisualFocusChanged: if (visualFocus) root.revealFocus(selector)
        onClicked: root.expanded = !root.expanded
    }
    ColumnLayout {
        id: options
        Layout.fillWidth: true
        visible: root.expanded && selector.visible
        spacing: 2
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Available adapters")
        Repeater {
            model: options.visible ? [{address: "", name: qsTr("Automatic")}].concat(root.adapters) : []
            delegate: ShellRadioButton {
                id: choice
                required property var modelData
                onVisualFocusChanged: if (visualFocus) root.revealFocus(choice)
                objectName: "bluetoothChoose-" + modelData.address
                Layout.fillWidth: true
                text: modelData.address ? Selection.label(modelData, root.adapters) : modelData.name
                enabled: root.canSelect
                autoExclusive: false
                checked: root.preferredAddress === modelData.address
                onClicked: {
                    checked = Qt.binding(() => root.preferredAddress === modelData.address);
                    const address = modelData.address;
                    if (address && !root.adapters.some(row => row.address === address)) return;
                    root.expanded = false;
                    selector.forceActiveFocus(Qt.TabFocusReason);
                    if (address !== root.preferredAddress)
                        root.preferences.setPreferredBluetoothAdapter(address);
                }
            }
        }
    }
    Label {
        objectName: "bluetoothStatus"
        Layout.fillWidth: true
        visible: text !== ""
        text: {
            if (root.bluetooth?.loading && !root.adapters.length) return qsTr("Checking Bluetooth…");
            if (!root.bluetooth?.available) return qsTr("Bluetooth service unavailable.");
            if (!root.adapter) return root.bluetooth.error ? "" : qsTr("No Bluetooth adapters found.");
            const lines = [];
            if (root.preferredAddress && root.adapter.address !== root.preferredAddress)
                lines.push(qsTr("Preferred adapter disconnected. Using %1.").arg(root.adapterName));
            if (root.bluetooth.busy) {
                switch (root.bluetooth.adapterAction) {
                case "name": lines.push(qsTr("Changing Bluetooth name…")); break;
                case "show": lines.push(qsTr("Starting discoverability…")); break;
                case "hide": lines.push(qsTr("Stopping discoverability…")); break;
                default: lines.push(qsTr("Changing adapter power…"));
                }
            } else if (root.adapter.blocked)
                lines.push(qsTr("Bluetooth is blocked. Check the hardware switch or airplane mode."));
            else if (!root.adapter.powerKnown)
                lines.push(qsTr("Adapter power is unknown."));
            if (!root.preferences?.preferredBluetoothAdapterSupported)
                lines.push(qsTr("Adapter selection is unavailable until shell settings are connected and up to date."));
            return lines.join("\n");
        }
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        color: ShellTheme.onSurfaceMuted
    }
    ShellSwitchDelegate {
        id: power
        objectName: "bluetoothPowerSwitch"
        Layout.fillWidth: true
        visible: !!root.adapter
        enabled: root.canSwitch
        checked: root.adapter?.powerKnown === true && root.adapter.powered
        text: qsTr("Adapter power")
        palette.text: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        Accessible.description: root.adapterName
        onVisualFocusChanged: if (visualFocus) root.revealFocus(power)
        Accessible.checkable: true
        Accessible.checked: checked
        Accessible.onToggleAction: if (enabled) click()
        Accessible.onPressAction: if (enabled) click()
        property string pressedAddress: ""
        property bool pressedPower: false
        onPressed: {
            pressedAddress = root.adapter?.address ?? "";
            pressedPower = checked;
        }
        onClicked: {
            checked = Qt.binding(() => root.adapter?.powerKnown === true && root.adapter.powered);
            if (root.canSwitch && pressedAddress === root.adapter.address && pressedPower === root.adapter.powered)
                root.bluetooth.setPowered(pressedAddress, !pressedPower);
        }
    }
    BluetoothPrivacy {
        Layout.fillWidth: true
        bluetooth: root.bluetooth
        adapter: root.adapter
        canSwitch: root.canSwitch
        allowRename: root.allowRename
        onKeyboardFocusRequested: control => root.revealFocus(control)
    }
    Label {
        objectName: "bluetoothError"
        Layout.fillWidth: true
        visible: text !== ""
        text: [root.bluetooth?.error || "", root.preferences?.lastErrorOperation === "preferred-bluetooth-adapter"
            ? root.preferences.lastErrorMessage : ""].filter(Boolean).join("\n")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
    ShellButton {
        id: discover
        objectName: "bluetoothStartDiscovery"
        Layout.fillWidth: true
        visible: !!root.adapter && !root.bluetooth.discoveryOpen
        enabled: root.canSwitch && root.adapter.powered && root.bluetooth.deviceAdapter === root.adapter.address
        text: qsTr("Pair a new device")
        property string pressedAdapter: ""
        onPressed: pressedAdapter = root.adapter.address
        onClicked: {
            if (enabled && pressedAdapter === root.adapter.address && root.bluetooth.startDiscovery(pressedAdapter))
                root.expanded = false;
        }
        onVisualFocusChanged: if (visualFocus) root.revealFocus(discover)
    }
    BluetoothDiscovery {
        Layout.fillWidth: true
        bluetooth: root.bluetooth
        adapterAddress: root.adapter?.address ?? ""
        onKeyboardFocusRequested: control => root.revealFocus(control)
    }
    BluetoothPairedDevices {
        visible: !!root.adapter && !root.bluetooth.discoveryOpen
        Layout.fillWidth: true
        bluetooth: root.bluetooth
        adapter: root.adapter
        canUseAdapter: root.canSwitch
        canManage: root.bluetooth.available && !root.bluetooth.loading && !root.bluetooth.busy
            && !root.bluetooth.deviceBusyAddress && !root.preferences?.busy && !root.bluetooth.discoveryOpen
        onKeyboardFocusRequested: control => root.revealFocus(control)
    }
}
