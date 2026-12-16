pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property var settings
    required property var outputClient
    required property var inputClient
    property real contentTopMargin: SettingsMetrics.pageTop
    readonly property bool writable: settings.available && !settings.pending
    objectName: "audioSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    function editName(input: bool, token: string) {
        rename.input = input;
        rename.token = token;
        if (rename.device) {
            rename.originalAlias = rename.device.alias;
            aliasField.text = rename.originalAlias;
            rename.open();
        }
    }

    component Card: Pane {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: SettingsMetrics.sectionPadding
        background: SettingsSectionBackground {}
    }
    SettingsScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: Math.max(0, Math.min(scroll.availableWidth, 1028) - 2 * SettingsMetrics.pageInset)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap
            Label {
                Layout.topMargin: root.contentTopMargin
                text: qsTr("Audio")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            Label {
                Layout.fillWidth: true
                visible: !root.settings.available || text.length > 0
                text: root.settings.error || (!root.settings.available ? qsTr("Audio settings are unavailable.") : "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.warning
            }
            Label {
                objectName: "audioServerStatus"
                Layout.fillWidth: true
                visible: root.settings.available
                text: root.settings.serverName ? qsTr("Audio server · %1").arg(root.settings.serverName)
                    : qsTr("No audio server connected. Start PulseAudio or PipeWire’s PulseAudio service. Standalone JACK needs a PulseAudio bridge.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
            ShellButton {
                objectName: "retryAudioSettings"
                visible: !root.settings.available || root.settings.error.length > 0
                enabled: !root.settings.pending
                text: qsTr("Retry")
                onClicked: root.settings.refresh()
            }
            Card {
                padding: ControlMetrics.structured ? 0 : SettingsMetrics.sectionPadding
                background: SettingsSectionBackground { visible: !ControlMetrics.structured }
                contentItem: ColumnLayout {
                    spacing: ControlMetrics.fluid ? 10 : 6
                    SettingsToggleRow {
                        Layout.fillWidth: true
                        controlObjectName: "monoAudioControl"
                        title: qsTr("Mono audio")
                        description: root.settings.monoAvailable
                            ? qsTr("Mix both stereo channels on supported ALSA and Bluetooth outputs. Software outputs, passthrough and direct JACK audio can bypass this setting.")
                            : qsTr("Mono playback is unavailable on this audio server or output.")
                        enabled: root.writable && root.settings.monoAvailable
                        checked: root.settings.monoEnabled
                        onValueModified: value => root.settings.setMonoEnabled(value)
                    }
                    Rectangle {
                        visible: !ControlMetrics.structured
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: SettingsMetrics.highContrast ? ShellTheme.onSurface : Qt.alpha(ShellTheme.onSurface, 0.14)
                    }
                    SettingsToggleRow {
                        Layout.fillWidth: true
                        controlObjectName: "showVirtualAudioControl"
                        title: qsTr("Show virtual devices")
                        description: qsTr("Include software audio devices in device menus.")
                        enabled: root.writable
                        checked: root.settings.showVirtualDevices
                        onValueModified: value => root.settings.setShowVirtualDevices(value)
                    }
                }
            }
            Card {
                contentItem: AudioSettingsDevices {
                    settings: root.settings
                    client: root.outputClient
                    input: false
                    onRenameRequested: (input, token) => root.editName(input, token)
                }
            }
            Card {
                contentItem: AudioSettingsDevices {
                    settings: root.settings
                    client: root.inputClient
                    input: true
                    onRenameRequested: (input, token) => root.editName(input, token)
                }
            }
            Card {
                visible: root.settings.cards.length > 0
                contentItem: ColumnLayout {
                    spacing: 8
                    Label {
                        text: qsTr("Sound cards")
                        color: ShellTheme.onSurface
                        font.pixelSize: SettingsMetrics.headingSize
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Repeater {
                        model: root.settings.cards
                        delegate: RowLayout {
                            id: cardRow
                            required property var modelData
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: cardRow.modelData.disabled
                                    ? qsTr("%1 (disabled)").arg(cardRow.modelData.label) : cardRow.modelData.label
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            ShellButton {
                                objectName: "profile-" + cardRow.modelData.token
                                text: cardRow.modelData.disabled ? qsTr("Enable") : qsTr("Disable…")
                                Accessible.name: cardRow.modelData.disabled ? qsTr("Enable %1").arg(cardRow.modelData.label)
                                    : qsTr("Disable %1").arg(cardRow.modelData.label)
                                enabled: root.writable
                                onClicked: {
                                    if (cardRow.modelData.disabled) {
                                        root.settings.setCardEnabled(cardRow.modelData.token, true);
                                    } else {
                                        disable.token = cardRow.modelData.token;
                                        disable.open();
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Item { implicitHeight: 6 }
        }
    }

    SettingsDialog {
        id: rename
        objectName: "audioRenameDialog"
        property bool input: false
        property string token: ""
        property string originalAlias: ""
        readonly property var device: (input ? root.settings.inputs : root.settings.outputs)
            .find(device => device.token === token)
        readonly property bool changedElsewhere: !!device && device.alias !== originalAlias
        title: input ? qsTr("Rename input device") : qsTr("Rename output device")
        modal: true
        anchors.centerIn: parent
        width: Math.min(400, parent.width - 20)
        standardButtons: Dialog.NoButton
        onOpened: {
            aliasField.forceActiveFocus();
            aliasField.selectAll();
        }
        function save() {
            if (saveAlias.enabled && root.settings.setDeviceAlias(input, token, aliasField.text.trim()))
                close();
        }
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                text: rename.device ? qsTr("Original name · %1").arg(rename.device.originalName) : qsTr("Device disconnected.")
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
            }
            ShellTextField {
                id: aliasField
                objectName: "audioAliasField"
                Layout.fillWidth: true
                enabled: !!rename.device && !rename.changedElsewhere
                Accessible.name: qsTr("Custom device name")
                placeholderText: qsTr("Use original name")
                maximumLength: 96
                validator: RegularExpressionValidator { regularExpression: /[^\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>]*/u }
                onAccepted: rename.save()
            }
            Label {
                visible: rename.changedElsewhere
                Layout.fillWidth: true
                text: qsTr("This name changed elsewhere. Reopen the editor to use the current name.")
                color: ShellTheme.warning
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    text: qsTr("Cancel")
                    onClicked: rename.close()
                }
                ShellButton {
                    id: saveAlias
                    objectName: "audioAliasSave"
                    text: aliasField.text.trim() ? qsTr("Save name") : qsTr("Use original")
                    highlighted: true
                    enabled: root.writable && !!rename.device && !rename.changedElsewhere && aliasField.acceptableInput
                        && aliasField.text.trim() !== rename.originalAlias
                    onClicked: rename.save()
                }
            }
        }
    }
    SettingsDialog {
        id: disable
        objectName: "disableAudioCardDialog"
        property string token: ""
        readonly property var card: root.settings.cards.find(card => card.token === token)
        title: qsTr("Disable sound card?")
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 20)
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                text: disable.card ? qsTr("All inputs and outputs on %1 will turn off until you enable the card again.").arg(disable.card.label)
                    : qsTr("Sound card disconnected.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    text: qsTr("Cancel")
                    onClicked: disable.close()
                }
                ShellButton {
                    objectName: "confirmDisableAudioCard"
                    text: qsTr("Disable card")
                    enabled: root.writable && !!disable.card && !disable.card.disabled
                    onClicked: {
                        if (root.settings.setCardEnabled(disable.token, false))
                            disable.close();
                    }
                }
            }
        }
    }
}
