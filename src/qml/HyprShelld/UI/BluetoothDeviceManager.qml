pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BluetoothSelection.js" as Selection

ColumnLayout {
    id: root
    required property var bluetooth
    required property var adapter
    required property var devicesByAddress
    required property bool canManage
    signal keyboardFocusRequested(Item control)
    signal submitted(string adapterAddress, string address)
    signal dismissed(string address)

    property var target: null
    property bool confirming: false
    property bool trustSubmitted: false
    readonly property bool current: !!target && adapter?.address === target.adapterAddress
        && bluetooth.deviceAdapter === target.adapterAddress && devicesByAddress[target.address]?.name === target.name
    readonly property var trusted: current ? devicesByAddress[target.address]?.trusted : undefined
    readonly property bool trustKnown: typeof trusted === "boolean"
    readonly property bool changingTrust: current && bluetooth.deviceBusyAddress === target.address
        && (bluetooth.deviceAction === "trust" || bluetooth.deviceAction === "untrust")
    readonly property bool validName: current && bluetooth.validDeviceName(entry.text)
    visible: !!target
    spacing: 6

    function open(device) {
        target = { adapterAddress: adapter.address, address: device.address, name: device.name };
        entry.text = device.name;
        Qt.callLater(focusEditor);
    }
    function focusEditor() {
        if (!visible || !enabled) return;
        if (confirming) {
            cancel.forceActiveFocus(Qt.TabFocusReason);
        } else {
            entry.forceActiveFocus(Qt.TabFocusReason);
            entry.selectAll();
        }
        keyboardFocusRequested(root);
    }
    function close() {
        target = null;
        confirming = false;
        trustSubmitted = false;
        entry.text = "";
    }
    function dismiss() {
        const address = target.address;
        close();
        dismissed(address);
    }
    function submit() {
        if (!current || !canManage) return;
        const selection = target;
        const sent = confirming
            ? bluetooth.forgetDevice(selection.adapterAddress, selection.address)
            : bluetooth.renameDevice(selection.adapterAddress, selection.address, entry.text.trim());
        if (sent) {
            submitted(selection.adapterAddress, selection.address);
            close();
        }
    }

    onAdapterChanged: if (target && adapter?.address !== target.adapterAddress) close()
    onDevicesByAddressChanged: if (target && devicesByAddress[target.address]?.name !== target.name) close()
    onVisibleChanged: if (!visible && target) close()
    onEnabledChanged: if (!enabled && target) close()
    Keys.onEscapePressed: dismiss()

    Label {
        objectName: "bluetoothManagedDevice"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: root.confirming ? qsTr("Forget %1?").arg(root.target?.name ?? "") : root.target?.name ?? ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Label {
        Layout.fillWidth: true
        text: root.target?.address ?? ""
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
    }
    Label {
        objectName: "bluetoothForgetMessage"
        Layout.fillWidth: true
        visible: root.confirming
        text: qsTr("Remove this pairing from %1? You’ll need to pair the device again.")
            .arg(Selection.label(root.adapter, root.bluetooth.adapters))
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !root.confirming
        Label {
            id: trustStatus
            objectName: "bluetoothTrustStatus"
            Layout.fillWidth: true
            text: root.changingTrust ? qsTr("Updating trust…") : !root.trustKnown ? qsTr("Trust unavailable")
                : root.trusted ? qsTr("Trusted") : qsTr("Not trusted")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
        }
        ShellButton {
            id: trust
            objectName: "bluetoothTrustAction"
            visible: root.trustKnown
            enabled: root.canManage && root.trustKnown
            text: root.trusted ? qsTr("Revoke trust") : qsTr("Trust device")
            Accessible.description: root.target
                ? qsTr("%1 on %2. %3. %4").arg(root.target.name).arg(Selection.label(root.adapter, root.bluetooth.adapters))
                    .arg(trustStatus.text).arg(trustHelp.text) : ""
            property var pressedTarget: null
            property bool pressedTrust: false
            onPressed: {
                pressedTarget = root.target;
                pressedTrust = root.trusted;
            }
            onClicked: {
                if (!visible || !enabled || pressedTarget !== root.target || pressedTrust !== root.trusted) return;
                const device = root.target;
                if (root.bluetooth.setDeviceTrusted(device.adapterAddress, device.address, !pressedTrust)) {
                    root.trustSubmitted = true;
                    root.submitted(device.adapterAddress, device.address);
                }
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(trust)
        }
    }
    Label {
        id: trustHelp
        Layout.fillWidth: true
        visible: !root.confirming && root.trustKnown
        text: qsTr("Trusted devices can use allowed Bluetooth services without asking each time.")
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
    }
    Label {
        objectName: "bluetoothTrustError"
        Layout.fillWidth: true
        text: root.trustSubmitted ? root.bluetooth.deviceError : ""
        visible: !root.confirming && text !== ""
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
    ShellTextField {
        id: entry
        objectName: "bluetoothRenameField"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: !root.confirming
        placeholderText: qsTr("Device name")
        Accessible.name: placeholderText
        onAccepted: if (visible && rename.enabled) rename.click()
        onActiveFocusChanged: if (activeFocus) root.keyboardFocusRequested(entry)
    }
    Label {
        Layout.fillWidth: true
        visible: !root.confirming && !root.validName
        text: !entry.text.trim() ? qsTr("Enter a device name.") : qsTr("Use a shorter name without control characters.")
        wrapMode: Text.Wrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
    RowLayout {
        Layout.fillWidth: true
        ShellButton {
            id: cancel
            objectName: "bluetoothCancelManagement"
            Layout.fillWidth: true
            text: qsTr("Cancel")
            onClicked: root.dismiss()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(cancel)
        }
        ShellButton {
            id: rename
            objectName: "bluetoothRenameDevice"
            Layout.fillWidth: true
            visible: !root.confirming
            enabled: root.canManage && root.validName && entry.text.trim() !== root.target?.name
            text: qsTr("Rename")
            highlighted: true
            onClicked: if (visible && enabled && !root.confirming) root.submit()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(rename)
        }
        ShellButton {
            id: forget
            objectName: "bluetoothConfirmForget"
            Layout.fillWidth: true
            visible: root.confirming
            enabled: root.current && root.canManage
            text: qsTr("Forget")
            palette.buttonText: enabled ? ShellTheme.error : ShellTheme.onSurfaceDisabled
            Accessible.description: root.target ? qsTr("Forget %1 from %2").arg(root.target.name).arg(root.adapter?.name ?? "") : ""
            property var pressedTarget: null
            onPressed: pressedTarget = root.target
            onClicked: if (visible && enabled && root.confirming && pressedTarget === root.target) root.submit()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(forget)
        }
    }
    ShellButton {
        id: askForget
        objectName: "bluetoothAskForget"
        Layout.fillWidth: true
        visible: !root.confirming
        enabled: root.current && root.canManage
        text: qsTr("Forget device…")
        flat: true
        palette.buttonText: enabled ? ShellTheme.error : ShellTheme.onSurfaceDisabled
        onClicked: {
            root.confirming = true;
            Qt.callLater(root.focusEditor);
        }
        onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(askForget)
    }
}
