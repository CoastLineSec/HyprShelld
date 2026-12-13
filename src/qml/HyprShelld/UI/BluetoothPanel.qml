pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    objectName: "bluetoothPanel"
    required property var bluetooth
    required property var preferences
    signal settingsRequested()
    focus: true
    implicitHeight: Math.ceil(body.implicitHeight + 2 * scroll.anchors.margins)

    ScrollView {
        id: scroll
        objectName: "bluetoothPanelScroll"
        anchors.fill: parent
        anchors.margins: 14
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Bluetooth")
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 19
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            BluetoothControls {
                id: controls
                viewport: scroll.contentItem as Flickable
                Layout.fillWidth: true
                bluetooth: root.bluetooth
                preferences: root.preferences
            }
            ShellButton {
                id: settingsButton
                objectName: "bluetoothOpenSettings"
                onVisualFocusChanged: if (visualFocus) controls.revealFocus(settingsButton)
                Layout.fillWidth: true
                text: qsTr("Bluetooth settings")
                onClicked: root.settingsRequested()
            }
        }
    }
}
