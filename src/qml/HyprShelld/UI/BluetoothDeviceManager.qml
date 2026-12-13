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
    property string confirmation: ""
    property string reviewedInput: ""
    readonly property bool confirming: confirmation !== ""
    readonly property bool confirmingBlock: confirmation === "block" || confirmation === "unblock"
    property bool trustSubmitted: false
    readonly property bool current: !!target && adapter?.address === target.adapterAddress
        && bluetooth.deviceAdapter === target.adapterAddress && devicesByAddress[target.address]?.name === target.name
    readonly property var device: current ? devicesByAddress[target.address] : null
    readonly property var trusted: device?.trusted
    readonly property string blockAction: typeof device?.blocked !== "boolean" ? "" : device.blocked ? "unblock" : "block"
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
    function inputRisk(row) {
        if (!row || row.blocked !== false || (row.connectionKnown && !row.connected)) return "";
        return row.inputKind ?? "";
    }
    function ask(action) {
        reviewedInput = action === "block" ? inputRisk(device) : "";
        confirmation = action;
        Qt.callLater(focusEditor);
    }
    function close() {
        confirmation = "";
        reviewedInput = "";
        target = null;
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
        let sent;
        if (confirmingBlock) {
            if (confirmation !== blockAction) return;
            sent = bluetooth.setDeviceBlocked(selection.adapterAddress, selection.address, confirmation === "block");
        } else if (confirmation === "forget") {
            sent = bluetooth.forgetDevice(selection.adapterAddress, selection.address);
        } else {
            sent = bluetooth.renameDevice(selection.adapterAddress, selection.address, entry.text.trim());
        }
        if (sent) {
            submitted(selection.adapterAddress, selection.address);
            close();
        }
    }

    onAdapterChanged: if (target && adapter?.address !== target.adapterAddress) close()
    onDevicesByAddressChanged: {
        if (!target) return;
        const next = devicesByAddress[target.address];
        if (next?.name !== target.name || (confirmingBlock
            && (next.blocked !== (confirmation === "unblock") || inputRisk(next) !== reviewedInput)))
            close();
    }
    onVisibleChanged: if (!visible && target) close()
    onEnabledChanged: if (!enabled && target) close()
    Keys.onEscapePressed: dismiss()

    Label {
        objectName: "bluetoothManagedDevice"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: {
            const name = root.target?.name ?? "";
            if (root.confirmation === "block") return qsTr("Block %1?").arg(name);
            if (root.confirmation === "unblock") return qsTr("Unblock %1?").arg(name);
            if (root.confirmation === "forget") return qsTr("Forget %1?").arg(name);
            return name;
        }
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
        visible: root.confirmation === "forget"
        text: qsTr("Remove this pairing from %1? You’ll need to pair the device again.")
            .arg(Selection.label(root.adapter, root.bluetooth.adapters))
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
    }
    Label {
        id: blockMessage
        objectName: "bluetoothBlockMessage"
        Layout.fillWidth: true
        visible: root.confirmingBlock
        text: (root.confirmation === "unblock" ? qsTr("Allow this device to connect to %1 again?")
            : qsTr("This will end any current connection and block new connections on %1. The device stays paired."))
            .arg(Selection.label(root.adapter, root.bluetooth.adapters))
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
    }
    Label {
        id: inputWarning
        objectName: "bluetoothInputWarning"
        Layout.fillWidth: true
        visible: root.confirmation === "block" && text !== ""
        text: {
            switch (root.reviewedInput) {
            case "keyboard": return qsTr("Blocking this keyboard can interrupt typing. Make sure you have another way to control this computer.");
            case "mouse": return qsTr("Blocking this mouse can interrupt pointer control. Make sure you have another way to control this computer.");
            case "input": return qsTr("Blocking this input device can interrupt typing or pointer control. Have another keyboard or mouse ready.");
            case "unknown": return qsTr("If you use this device to type or move the pointer, have another keyboard or mouse ready.");
            default: return "";
            }
        }
        wrapMode: Text.Wrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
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
            visible: root.confirmation === "forget"
            enabled: root.current && root.canManage
            text: qsTr("Forget")
            palette.buttonText: enabled ? ShellTheme.error : ShellTheme.onSurfaceDisabled
            Accessible.description: root.target ? qsTr("Forget %1 from %2").arg(root.target.name).arg(root.adapter?.name ?? "") : ""
            property var pressedTarget: null
            onPressed: pressedTarget = root.target
            onClicked: if (visible && enabled && root.confirmation === "forget" && pressedTarget === root.target) root.submit()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(forget)
        }
        ShellButton {
            id: confirmBlock
            objectName: "bluetoothConfirmBlock"
            Layout.fillWidth: true
            visible: root.confirmingBlock
            enabled: root.current && root.canManage && root.confirmation === root.blockAction
            text: root.confirmation === "unblock" ? qsTr("Unblock") : qsTr("Block")
            Accessible.description: [root.target?.name, root.target?.address, blockMessage.text, inputWarning.text].join(" ")
            property var pressedTarget: null
            onPressed: pressedTarget = root.target
            onClicked: if (visible && enabled && root.confirmingBlock && pressedTarget === root.target) root.submit()
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(confirmBlock)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !root.confirming
        ShellButton {
            id: askBlock
            objectName: "bluetoothAskBlock"
            Layout.fillWidth: true
            enabled: root.canManage && root.blockAction !== ""
            text: !root.blockAction ? qsTr("Block unavailable") : root.blockAction === "unblock"
                ? qsTr("Unblock device…") : qsTr("Block device…")
            flat: true
            property string pressedAction: ""
            onPressed: pressedAction = root.blockAction
            onClicked: if (visible && enabled && pressedAction === root.blockAction) root.ask(pressedAction)
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(askBlock)
        }
        ShellButton {
            id: askForget
            objectName: "bluetoothAskForget"
            Layout.fillWidth: true
            enabled: root.current && root.canManage
            text: qsTr("Forget device…")
            flat: true
            palette.buttonText: enabled ? ShellTheme.error : ShellTheme.onSurfaceDisabled
            onClicked: root.ask("forget")
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(askForget)
        }
    }
}
