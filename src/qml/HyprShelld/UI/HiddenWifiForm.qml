pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    required property string adapterName
    required property bool detectSecurity
    property bool personal: true
    readonly property int nameBytes: {
        try { return encodeURIComponent(ssid.text).replace(/%[a-fA-F0-9]{2}/g, "x").length; }
        catch (error) { return -1; }
    }
    readonly property bool complete: nameBytes > 0 && nameBytes <= 32
    signal submitted(string ssid, string security, string password)
    signal cancelled()

    function submit() {
        if (enabled && complete)
            submitted(ssid.text, detectSecurity ? "auto" : personal ? "personal" : "open", personal ? password.text : "");
    }

    Component.onCompleted: Qt.callLater(() => { if (visible) ssid.forceActiveFocus(); })
    Keys.onEscapePressed: event => {
        root.cancelled();
        event.accepted = true;
    }

    Label {
        Layout.fillWidth: true
        font.weight: Font.DemiBold
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        text: qsTr("Join a hidden network")
        Accessible.role: Accessible.Heading
    }
    Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        text: qsTr("Wi-Fi adapter: %1").arg(root.adapterName)
    }
    ShellTextField {
        id: ssid
        objectName: "hiddenNetworkName"
        Layout.fillWidth: true
        placeholderText: qsTr("Network name")
        Accessible.name: qsTr("Hidden network name")
        onAccepted: {
            if (root.personal) password.forceActiveFocus();
            else root.submit();
        }
    }
    Label {
        Layout.fillWidth: true
        visible: root.nameBytes > 32 || root.nameBytes < 0
        text: qsTr("Enter a network name of up to 32 UTF-8 bytes.")
        color: ShellTheme.error
        wrapMode: Text.Wrap
    }
    ShellComboBox {
        objectName: "hiddenNetworkSecurity"
        visible: !root.detectSecurity
        Layout.fillWidth: true
        model: [qsTr("Personal · Password protected"), qsTr("Open · No password")]
        textRole: "modelData"
        Accessible.name: qsTr("Network security")
        currentIndex: root.personal ? 0 : 1
        onActivated: index => root.personal = index === 0
    }
    Label {
        Layout.fillWidth: true
        visible: root.detectSecurity
        text: qsTr("iwd detects security and can connect to an open network with this name. A password is used only for a protected network.")
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }
    ShellTextField {
        id: password
        objectName: "hiddenNetworkPassword"
        Layout.fillWidth: true
        visible: root.personal
        placeholderText: root.detectSecurity ? qsTr("Password, if protected") : qsTr("Password, if not already saved")
        Accessible.name: qsTr("Hidden network password")
        echoMode: TextInput.Password
        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        onVisibleChanged: { if (!visible) clear(); }
        onAccepted: root.submit()
    }
    RowLayout {
        ShellButton {
            objectName: "joinHiddenNetwork"
            text: qsTr("Connect")
            highlighted: true
            enabled: root.complete
            onClicked: root.submit()
        }
        ShellButton {
            objectName: "cancelHiddenNetwork"
            text: qsTr("Cancel")
            onClicked: root.cancelled()
        }
    }
}
