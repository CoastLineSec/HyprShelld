pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property string factory
    required property string barEdge
    required property int barHeight
    readonly property bool vertical: FrameGeometry.vertical(barEdge)
    readonly property bool bluetooth: factory === "bluetooth"
    readonly property bool media: factory === "media"
    readonly property var defaults: media ? MediaWidgetSettings.defaults
        : bluetooth ? BluetoothWidgetSettings.defaults : AudioWidgetSettings.defaults
    readonly property bool stackedReadout: bluetooth
        ? (preview.item as BluetoothButton)?.stackedReadout ?? false
        : (preview.item as AudioButton)?.stackedReadout ?? false

    objectName: media ? "barMediaWidgetDialog" : bluetooth ? "barBluetoothWidgetDialog" : "barAudioWidgetDialog"
    title: media ? qsTr("Media Player widget") : bluetooth ? qsTr("Bluetooth widget")
        : factory === "microphone" ? qsTr("Microphone") : qsTr("Audio")
    saveButtonName: media ? "saveBarMediaWidget" : bluetooth ? "saveBarBluetoothWidget" : "saveBarAudioWidget"
    current: {
        if (!savedSettings)
            return null;
        const values = Object.assign({}, defaults, savedSettings);
        return valid(values) ? values : null;
    }
    validDraft: valid(draft)

    function valid(values) {
        return media ? MediaWidgetSettings.valid(values)
            : bluetooth ? BluetoothWidgetSettings.valid(values) : AudioWidgetSettings.valid(values);
    }

    function showSetting(definition) {
        if (definition.key === "stackAlignment")
            return stackedReadout;
        if (bluetooth)
            return definition.key === "display" || draft.display !== "icon";
        const condition = definition.visibleWhen;
        return !condition || draft[condition.key] === condition.equals;
    }

    function displayDefinition(definition) {
        if (media && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars show only the icon or artwork. This choice applies to horizontal bars.") });
        if (definition.key === "unit" && draft.unit === "decibels")
            return Object.assign({}, definition, { description: qsTr("0 dB corresponds to 100% device gain. Devices without a decibel scale show a percentage.") });
        if (definition.key !== "order")
            return definition;
        const labels = stackedReadout
            ? { "icon-first": qsTr("Icon above value"), "value-first": qsTr("Value above icon") }
            : { "icon-first": qsTr("Icon first"), "value-first": qsTr("Value first") };
        return Object.assign({}, definition, { options: Array.from(definition.options,
            option => ({value: option.value, label: labels[option.value]})) });
    }

    contentItem: ColumnLayout {
        spacing: 12

        Loader {
            id: preview
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            sourceComponent: root.media ? mediaSample : root.bluetooth ? bluetoothSample : audioSample
        }
        Component {
            id: mediaSample
            BarMediaSample {
                objectName: "barMediaDraftPreview"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: bluetoothSample
            BarBluetoothSample {
                objectName: "barBluetoothDraftPreview"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: audioSample
            BarAudioSample {
                objectName: "barAudioDraftPreview"
                microphone: root.factory === "microphone"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: rows.implicitHeight
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            contentHeight: rows.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: rows
                width: Math.max(0, scroll.availableWidth - scroll.effectiveScrollBarWidth)

                Repeater {
                    model: !root.visible ? [] : root.media
                        ? Array.from(root.definitions).filter(field => field.key !== "maxWidth") : root.definitions
                    delegate: SchemaSettingRow {
                        required property var modelData
                        Layout.fillWidth: true
                        definition: root.displayDefinition(modelData)
                        settingValue: root.draft[settingKey]
                        controlsEnabled: root.editable
                        visible: root.showSetting(definition)
                        onValueEdited: value => root.draft = Object.assign({}, root.draft, { [settingKey]: value })
                    }
                }
                Repeater {
                    model: root.visible && root.media
                        ? Array.from(root.definitions).filter(field => field.key === "maxWidth") : []
                    delegate: SettingsSpinBoxRow {
                        required property var modelData
                        Layout.fillWidth: true
                        visible: !root.vertical && root.draft.display !== "icon"
                        enabled: root.editable
                        controlObjectName: "barMediaMaxWidth"
                        title: modelData.label
                        description: modelData.description
                        from: modelData.minimum
                        to: modelData.maximum
                        stepSize: modelData.step ?? 1
                        editable: true
                        value: root.draft.maxWidth
                        onValueModified: value => root.draft = Object.assign({}, root.draft, {maxWidth: value})
                    }
                }
                ShellButton {
                    objectName: "barMediaReset"
                    visible: root.media
                    enabled: root.editable && !root.same(root.draft, root.defaults)
                    text: qsTr("Restore defaults")
                    onClicked: root.draft = Object.assign({}, root.defaults)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.feedback
            visible: text.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
