pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ScrollView {
    id: root
    objectName: "bluetoothSettingsPage"
    required property var bluetooth
    required property var preferences
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    Binding {
        target: root.bluetooth
        property: "deviceAdapter"
        value: controls.adapter?.address ?? ""
    }

    ColumnLayout {
        width: Math.max(0, Math.min(root.availableWidth, 820) - 48)
        x: (root.availableWidth - width) / 2
        spacing: 16
        Label {
            Layout.topMargin: 24
            text: qsTr("Bluetooth")
            color: ShellTheme.onBackground
            font.pixelSize: 28
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Pane {
            Layout.fillWidth: true
            padding: 18
            background: Rectangle {
                color: ShellTheme.card
                border.color: ShellTheme.outline
                radius: 16
            }
            contentItem: BluetoothControls {
                id: controls
                allowRename: true
                viewport: root.contentItem as Flickable
                bluetooth: root.bluetooth
                preferences: root.preferences
            }
        }
    }
}
