pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property string networkName
    required property bool nativeProvider
    required property bool saved
    property bool filePicker: false
    signal cancelled()
    signal submitted(var form)
    spacing: 6

    function submit() {
        if (!connectButton.enabled) return;
        submitted({saved, method: method.currentIndex === 0 ? "peap" : "ttls", server: server.text.trim(),
                   ca: ca.text.trim(), identity: identity.text, password: password.text});
        password.clear();
    }

    component Caption: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
    }
    Caption {
        font.bold: true
        text: qsTr("Sign in to %1").arg(root.networkName)
        Accessible.role: Accessible.Heading
    }
    Caption {
        visible: !root.saved
        text: qsTr("Use the authentication server name and CA certificate supplied by your network administrator.")
    }
    ShellComboBox {
        id: method
        Layout.fillWidth: true
        visible: !root.saved
        Accessible.name: qsTr("Enterprise authentication method")
        model: ["PEAP · MSCHAPv2", "TTLS · PAP"]
        textRole: "modelData"
    }
    ShellTextField {
        id: server
        objectName: "enterpriseServer"
        Layout.fillWidth: true
        visible: !root.saved
        placeholderText: qsTr("Authentication server name")
        Accessible.name: placeholderText
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !root.saved
        ShellTextField {
            id: ca
            objectName: "enterpriseCa"
            Layout.fillWidth: true
            placeholderText: qsTr("CA certificate file")
            Accessible.name: placeholderText
        }
        ShellButton {
            text: qsTr("Browse…")
            visible: root.filePicker
            onClicked: picker.open()
        }
    }
    FileDialog {
        id: picker
        title: qsTr("Choose the network CA certificate")
        nameFilters: [qsTr("Certificates (*.pem *.crt *.cer *.der)"), qsTr("All files (*)")]
        onAccepted: ca.text = selectedFile.toString()
    }
    ShellTextField {
        id: identity
        objectName: "enterpriseUser"
        Layout.fillWidth: true
        placeholderText: qsTr("Account name")
        Accessible.name: placeholderText
        onAccepted: password.forceActiveFocus()
    }
    ShellTextField {
        id: password
        objectName: "enterprisePassword"
        Layout.fillWidth: true
        placeholderText: qsTr("Account password")
        Accessible.name: placeholderText
        echoMode: TextInput.Password
        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        onAccepted: root.submit()
    }
    Caption {
        text: root.nativeProvider
            ? (root.saved ? qsTr("Your password is supplied for this sign-in.") : qsTr("iwd saves server trust for this computer. Your account and password are supplied for this sign-in."))
            : qsTr("NetworkManager saves the profile for your account after a successful connection.")
        color: ShellTheme.onSurfaceMuted
    }
    RowLayout {
        ShellButton {
            id: connectButton
            objectName: "enterpriseConnect"
            highlighted: true
            text: qsTr("Connect")
            enabled: identity.text.trim().length > 0 && password.text.length > 0
                && (root.saved || (server.text.trim().length > 0 && ca.text.trim().length > 0))
            onClicked: root.submit()
        }
        ShellButton { text: qsTr("Cancel"); onClicked: root.cancelled() }
    }
    Keys.onEscapePressed: event => { root.cancelled(); event.accepted = true; }
}
