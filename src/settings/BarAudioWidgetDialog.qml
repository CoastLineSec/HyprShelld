pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property bool microphone
    required property string barEdge
    required property int barHeight
    readonly property bool vertical: FrameGeometry.vertical(barEdge)

    objectName: "barAudioWidgetDialog"
    title: microphone ? qsTr("Microphone") : qsTr("Audio")
    saveButtonName: "saveBarAudioWidget"
    current: {
        if (!savedSettings)
            return null;
        const values = Object.assign({}, AudioWidgetSettings.defaults, savedSettings);
        return AudioWidgetSettings.valid(values) ? values : null;
    }
    validDraft: AudioWidgetSettings.valid(draft)

    function displayDefinition(definition) {
        if (definition.key === "unit" && draft.unit === "decibels")
            return Object.assign({}, definition, { description: qsTr("0 dB corresponds to 100% device gain. Devices without a decibel scale show a percentage.") });
        if (definition.key !== "order")
            return definition;
        const stacked = preview.stackedReadout;
        const labels = stacked
            ? { "icon-first": qsTr("Icon above value"), "value-first": qsTr("Value above icon") }
            : { "icon-first": qsTr("Icon first"), "value-first": qsTr("Value first") };
        return Object.assign({}, definition, { options: Array.from(definition.options,
            option => ({value: option.value, label: labels[option.value]})) });
    }

    contentItem: ColumnLayout {
        spacing: 12

        BarAudioSample {
            id: preview
            objectName: "barAudioDraftPreview"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            microphone: root.microphone
            displaySettings: root.draft
            edge: root.barEdge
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
                    model: root.visible ? root.definitions : []
                    delegate: SchemaSettingRow {
                        required property var modelData
                        Layout.fillWidth: true
                        definition: root.displayDefinition(modelData)
                        settingValue: root.draft[settingKey]
                        controlsEnabled: root.editable
                        visible: settingKey === "stackAlignment" ? preview.stackedReadout
                            : !definition.visibleWhen || root.draft[definition.visibleWhen.key] === definition.visibleWhen.equals
                        onValueEdited: value => root.draft = Object.assign({}, root.draft, { [settingKey]: value })
                    }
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
