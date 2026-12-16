pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var settings
    required property var client
    required property bool input
    property bool hiddenExpanded: false
    readonly property string prefix: input ? "input" : "output"
    readonly property var devices: input ? settings.inputs : settings.outputs
    readonly property var shown: devices.filter(device => !device.hidden && (settings.showVirtualDevices || !device.virtualDevice))
        .sort((a, b) => Number(b.selected) - Number(a.selected)
            || (a.alias || a.originalName).localeCompare(b.alias || b.originalName))
    readonly property var hiddenDevices: devices.filter(device => device.hidden)
    readonly property bool available: settings.available && !settings.pending
    signal renameRequested(bool input, string token)

    spacing: 10

    Label {
        Layout.fillWidth: true
        text: root.input ? qsTr("Input devices") : qsTr("Output devices")
        font.pixelSize: SettingsMetrics.headingSize
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.client.available
        enabled: root.available && !root.client.devicePending
        ShellButton {
            objectName: root.prefix + "Mute"
            text: root.client.muted ? qsTr("Unmute") : qsTr("Mute")
            Accessible.name: root.input
                ? (root.client.muted ? qsTr("Unmute microphone") : qsTr("Mute microphone"))
                : (root.client.muted ? qsTr("Unmute output") : qsTr("Mute output"))
            onClicked: root.client.toggleMute()
        }
        ShellSlider {
            id: level
            objectName: root.prefix + "Level"
            Layout.fillWidth: true
            Layout.minimumWidth: 50
            Layout.preferredWidth: 140
            from: 0
            to: root.input ? 100 : root.client.maximumVolume
            stepSize: 1
            snapMode: Slider.SnapAlways
            Accessible.name: root.input ? qsTr("Microphone gain") : qsTr("Output volume")
            property string dragToken: ""
            property int draft: -1
            onPressedChanged: {
                if (pressed)
                    dragToken = root.client.selectedDevice;
                else if (draft >= 0) {
                    if (enabled && dragToken === root.client.selectedDevice)
                        root.client.setVolume(draft);
                    draft = -1;
                }
            }
            onMoved: {
                if (pressed)
                    draft = Math.round(value);
                else {
                    root.client.setVolume(Math.round(value));
                    value = root.client.volume;
                }
            }
            Binding {
                target: level
                property: "value"
                value: root.client.volume
                when: !level.pressed
                restoreMode: Binding.RestoreNone
            }
        }
        Label {
            text: qsTr("%1%").arg(level.pressed ? Math.round(level.value) : root.client.volume)
            color: ShellTheme.onSurface
        }
    }

    Label {
        Layout.fillWidth: true
        visible: root.settings.available && root.shown.length === 0
        text: root.input ? qsTr("No visible input devices.") : qsTr("No visible output devices.")
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }

    Repeater {
        model: root.shown
        delegate: ColumnLayout {
            id: row
            required property var modelData
            readonly property string name: modelData.alias || modelData.originalName
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 4

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: ShellTheme.outline
            }
            Label {
                Layout.topMargin: 5
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: 15
                font.weight: Font.DemiBold
                wrapMode: Text.WrapAnywhere
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: [row.modelData.selected ? qsTr("Default") : "",
                    row.modelData.virtualDevice ? qsTr("Virtual device") : "",
                    row.modelData.alias ? row.modelData.originalName : ""].filter(Boolean).join(" · ")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            Flow {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 6
                enabled: root.available
                ShellButton {
                    objectName: "select-" + row.modelData.token
                    visible: !row.modelData.selected
                    enabled: !root.client.devicePending
                    text: qsTr("Set as default")
                    Accessible.name: qsTr("Use %1 as the default").arg(row.name)
                    onClicked: root.client.selectDevice(row.modelData.token)
                }
                ShellButton {
                    objectName: "rename-" + row.modelData.token
                    text: qsTr("Rename…")
                    Accessible.name: qsTr("Rename %1").arg(row.name)
                    onClicked: root.renameRequested(root.input, row.modelData.token)
                }
                ShellButton {
                    objectName: "hide-" + row.modelData.token
                    text: qsTr("Hide")
                    Accessible.name: qsTr("Hide %1 from device menus").arg(row.name)
                    onClicked: root.settings.setDeviceHidden(root.input, row.modelData.token, true)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !root.input
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Maximum volume")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                ShellSpinBox {
                    id: maximum
                    objectName: "maximum-" + row.modelData.token
                    enabled: root.available
                    from: 100
                    to: 200
                    stepSize: 5
                    value: row.modelData.maximum ?? 100
                    textFromValue: (value, locale) => qsTr("%1%").arg(value.toLocaleString(locale, "f", 0))
                    Accessible.name: qsTr("Maximum volume for %1").arg(row.name)
                    onValueModified: {
                        root.settings.setOutputMaximum(row.modelData.token, value);
                        value = Qt.binding(() => row.modelData.maximum ?? 100);
                    }
                }
            }
        }
    }

    ShellButton {
        objectName: root.prefix + "HiddenDevices"
        visible: root.hiddenDevices.length > 0
        text: root.hiddenExpanded ? qsTr("Collapse hidden devices (%1)").arg(root.hiddenDevices.length)
            : qsTr("Hidden devices (%1)").arg(root.hiddenDevices.length)
        flat: true
        onClicked: root.hiddenExpanded = !root.hiddenExpanded
    }
    Repeater {
        model: root.hiddenExpanded ? root.hiddenDevices : []
        delegate: RowLayout {
            id: hiddenRow
            required property var modelData
            readonly property string name: modelData.alias || modelData.originalName
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: hiddenRow.name
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.WrapAnywhere
            }
            ShellButton {
                objectName: "restore-" + hiddenRow.modelData.token
                enabled: root.available
                text: qsTr("Show")
                Accessible.name: qsTr("Show %1 in device menus").arg(hiddenRow.name)
                onClicked: root.settings.setDeviceHidden(root.input, hiddenRow.modelData.token, false)
            }
        }
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.client.deviceError
        textFormat: Text.PlainText
        color: ShellTheme.warning
        wrapMode: Text.Wrap
    }
}
