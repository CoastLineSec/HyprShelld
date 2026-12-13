pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var bluetooth
    signal keyboardFocusRequested(Item control)

    readonly property string address: bluetooth.pairingAddress
    readonly property string prompt: bluetooth.pairingPrompt
    readonly property string code: bluetooth.pairingCode
    readonly property bool needsInput: prompt === "pin" || prompt === "passkey"
    readonly property bool needsReply: needsInput || prompt === "confirm" || prompt === "authorize"
    // A press that began on one challenge must never accept a replacement.
    property int challenge: 0
    spacing: 6

    function resetPrompt() {
        challenge++;
        entry.text = "";
        if (visible) Qt.callLater(focusPrompt);
    }
    function focusPrompt() {
        if (!visible || !enabled) return;
        const control = needsInput ? entry : decline;
        control.forceActiveFocus(Qt.TabFocusReason);
        keyboardFocusRequested(root);
    }
    onVisibleChanged: resetPrompt()
    onAddressChanged: resetPrompt()
    onPromptChanged: resetPrompt()
    onCodeChanged: resetPrompt()

    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: qsTr("Pairing with %1").arg(root.bluetooth.pairingName || root.address)
        textFormat: Text.PlainText
        maximumLineCount: 1
        elide: Text.ElideRight
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Label {
        objectName: "bluetoothPairingAddress"
        Layout.fillWidth: true
        visible: !!root.bluetooth.pairingName && root.bluetooth.pairingName !== root.address
        text: root.address
        font.family: ShellTheme.fontFamily
        color: ShellTheme.onSurfaceMuted
    }
    Label {
        objectName: "bluetoothPairingInstruction"
        Layout.fillWidth: true
        text: {
            switch (root.prompt) {
            case "confirm": return qsTr("Does this passkey match the one on your device?");
            case "authorize": return qsTr("Allow this device to pair?");
            case "pin": return qsTr("Enter the device’s PIN (1–16 letters or digits).");
            case "passkey": return qsTr("Enter the passkey shown on your device.");
            case "displayPin": return qsTr("Type this PIN on your device and press Enter.");
            case "displayPasskey": return qsTr("Type this passkey on your device and press Enter.");
            default: return qsTr("Waiting for the device…");
            }
        }
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        color: ShellTheme.onSurfaceMuted
    }
    Label {
        objectName: "bluetoothPairingCode"
        Layout.fillWidth: true
        visible: !!text
        text: root.code
        textFormat: Text.PlainText
        wrapMode: Text.WrapAnywhere
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 24
        font.letterSpacing: 2
        font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignHCenter
    }
    ShellTextField {
        id: entry
        objectName: "bluetoothPairingEntry"
        Layout.fillWidth: true
        visible: root.needsInput
        placeholderText: root.prompt === "pin" ? qsTr("PIN") : qsTr("Passkey")
        Accessible.name: placeholderText
        echoMode: TextInput.Password
        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            | Qt.ImhNoAutoUppercase | (root.prompt === "passkey" ? Qt.ImhDigitsOnly : Qt.ImhNone)
        validator: RegularExpressionValidator {
            regularExpression: root.prompt === "pin" ? /^[A-Za-z0-9]{1,16}$/ : /^[0-9]{1,6}$/
        }
        onAccepted: if (visible && approve.enabled) approve.click()
        onActiveFocusChanged: if (activeFocus) root.keyboardFocusRequested(entry)
    }
    RowLayout {
        Layout.fillWidth: true
        ShellButton {
            id: decline
            objectName: "bluetoothDeclinePairing"
            Layout.fillWidth: true
            text: root.needsReply ? qsTr("Decline") : qsTr("Cancel pairing")
            onClicked: {
                if (root.needsReply) root.bluetooth.answerPairing(false, "");
                else root.bluetooth.closeDiscovery();
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(decline)
        }
        ShellButton {
            id: approve
            objectName: "bluetoothApprovePairing"
            Layout.fillWidth: true
            visible: root.needsReply
            enabled: root.needsInput ? entry.acceptableInput : root.prompt !== "confirm" || !!root.code
            text: root.prompt === "confirm" ? qsTr("Confirm") : qsTr("Pair")
            highlighted: true
            property int pressedChallenge: -1
            onPressed: pressedChallenge = root.challenge
            onClicked: {
                if (enabled && visible && pressedChallenge === root.challenge
                        && root.bluetooth.answerPairing(true, root.needsInput ? entry.text : ""))
                    entry.text = "";
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(approve)
        }
    }
}
