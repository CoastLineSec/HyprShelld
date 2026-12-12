pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ListView {
    id: root

    required property var wifi
    signal backRequested()
    readonly property var profiles: wifi?.savedNetworks ?? []
    property string confirmId: ""
    onProfilesChanged: { if (confirmId && !profiles.some(row => row.id === confirmId)) confirmId = ""; }

    clip: true
    spacing: 12
    model: profiles
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
    }
    header: ColumnLayout {
        width: root.width
        spacing: 8
        ShellButton {
            objectName: "backFromSavedNetworks"
            text: qsTr("Back to Network")
            onClicked: root.backRequested()
        }
        Caption {
            font.pixelSize: 22
            font.weight: Font.DemiBold
            text: qsTr("Saved Wi-Fi networks")
            Accessible.role: Accessible.Heading
        }
        Caption {
            visible: text.length > 0
            text: root.wifi?.status ?? ""
        }
        Caption {
            visible: text.length > 0
            text: root.wifi?.error ?? ""
            color: ShellTheme.error
        }
        Caption {
            objectName: "noSavedNetworks"
            visible: !root.profiles.length && !root.wifi?.busy
            text: qsTr("No saved Wi-Fi networks available.")
            color: ShellTheme.onSurfaceMuted
        }
    }
    delegate: ColumnLayout {
        id: entry
        required property var modelData
        readonly property bool duplicateName: root.profiles.some(row =>
            row.id !== modelData.id && row.name === modelData.name)
        readonly property string actionName: duplicateName
            ? qsTr("%1 (%2)").arg(modelData.name).arg(modelData.id) : modelData.name
        width: root.width
        spacing: 4
        Caption {
            font.weight: Font.DemiBold
            text: entry.modelData.name
        }
        Caption {
            text: [entry.modelData.interfaceName, entry.modelData.connected ? qsTr("Connected") : "",
                entry.duplicateName ? qsTr("Profile ID %1").arg(entry.modelData.id) : ""]
                .filter(value => !!value).join(" · ")
            visible: text.length > 0
            color: ShellTheme.onSurfaceMuted
        }
        RowLayout {
            Layout.fillWidth: true
            ShellSwitch {
                objectName: "autoConnect-" + entry.modelData.id
                text: qsTr("Auto-connect")
                Accessible.name: qsTr("Auto-connect to %1").arg(entry.actionName)
                checked: entry.modelData.autoConnect
                enabled: !root.wifi.busy && entry.modelData.canAutoConnect !== false
                onClicked: {
                    const next = checked;
                    checked = Qt.binding(() => entry.modelData.autoConnect);
                    root.wifi.setAutoConnect(entry.modelData.id, next);
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "forget-" + entry.modelData.id
                text: qsTr("Forget…")
                Accessible.name: qsTr("Forget %1").arg(entry.actionName)
                visible: root.confirmId !== entry.modelData.id
                enabled: !root.wifi.busy && entry.modelData.canForget !== false
                onClicked: root.confirmId = entry.modelData.id
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.confirmId === entry.modelData.id
            Caption {
                text: entry.modelData.connected
                    ? qsTr("Forget %1? This removes its saved settings and can disconnect this computer.").arg(entry.actionName)
                    : qsTr("Forget %1 and remove its saved settings?").arg(entry.actionName)
            }
            RowLayout {
                ShellButton {
                    objectName: "confirmForget-" + entry.modelData.id
                    text: qsTr("Forget network")
                    enabled: !root.wifi.busy
                    onClicked: {
                        root.confirmId = "";
                        root.wifi.forgetNetwork(entry.modelData.id);
                    }
                }
                ShellButton {
                    objectName: "cancelForget-" + entry.modelData.id
                    text: qsTr("Cancel")
                    onClicked: root.confirmId = ""
                }
            }
        }
    }
}
