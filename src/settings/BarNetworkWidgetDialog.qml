pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property string barEdge
    required property int barHeight
    readonly property bool vertical: FrameGeometry.vertical(barEdge)

    objectName: "barNetworkWidgetDialog"
    title: qsTr("Network widget")
    saveButtonName: "saveBarNetworkWidget"
    current: {
        if (!savedSettings)
            return null;
        const values = Object.assign({}, NetworkWidgetSettings.defaults, savedSettings);
        return NetworkWidgetSettings.valid(values) ? values : null;
    }
    validDraft: NetworkWidgetSettings.valid(draft)

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Preview with sample network activity")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        BarNetworkSample {
            id: preview
            objectName: "barNetworkDraftPreview"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            displaySettings: root.draft
            edge: root.barEdge
        }

        SettingsScrollView {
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
                        definition: modelData
                        settingValue: root.draft[settingKey]
                        controlsEnabled: root.editable
                        visible: settingKey === "stackAlignment" ? preview.hasReadout && preview.stacked
                            : settingKey === "layout" ? preview.hasReadout && !preview.side : true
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
