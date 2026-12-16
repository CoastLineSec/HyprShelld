pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsScrollView {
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
        width: Math.max(0, Math.min(root.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
        x: (root.availableWidth - width) / 2
        spacing: SettingsMetrics.sectionGap
        Label {
            Layout.topMargin: SettingsMetrics.pageTop
            text: qsTr("Bluetooth")
            color: ShellTheme.onBackground
            font.pixelSize: SettingsMetrics.titleSize
            font.weight: SettingsMetrics.titleWeight
            Accessible.role: Accessible.Heading
        }
        Pane {
            Layout.fillWidth: true
            padding: SettingsMetrics.sectionPadding
            background: SettingsSectionBackground {}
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
