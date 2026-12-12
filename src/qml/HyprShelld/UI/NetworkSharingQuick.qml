pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client

ColumnLayout {
    id: root
    signal settingsRequested(string section)
    property var sharingClient: nativeClient
    NetworkSharingClient { id: nativeClient; active: root.visible && root.sharingClient === nativeClient }
    Repeater {
        model: root.sharingClient.snapshot.hotspots ?? []
        delegate: ShellButton {
            required property var modelData
            Layout.fillWidth: true
            objectName: "quickStop_" + modelData.id
            text: qsTr("Stop hotspot · %1").arg(modelData.name)
            enabled: modelData.owned && !root.sharingClient.busy
            onClicked: root.sharingClient.stopHotspot(modelData.id)
        }
    }
    Repeater {
        model: root.sharingClient.snapshot.tunnels ?? []
        delegate: ShellButton {
            required property var modelData
            Layout.fillWidth: true
            objectName: "quickTunnel_" + modelData.id
            text: (modelData.active ? qsTr("Disconnect %1") : qsTr("Connect %1")).arg(modelData.name)
            enabled: !root.sharingClient.busy
            onClicked: root.sharingClient.tunnelAction(modelData.id, modelData.active ? "down" : "up")
        }
    }
    Label {
        visible: text.length > 0; text: root.sharingClient.error
        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: ShellTheme.error
    }
    RowLayout {
        ShellButton { text: qsTr("Hotspot settings"); onClicked: root.settingsRequested("hotspot") }
        ShellButton { objectName: "quickVpnSettings"; text: qsTr("VPN settings"); onClicked: root.settingsRequested("vpn") }
    }
}
