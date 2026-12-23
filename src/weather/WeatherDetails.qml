pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: card
    required property string title
    property string description: ""
    property var facts: []
    default property alias content: body.data

    implicitHeight: body.implicitHeight + 28
    Layout.fillWidth: true
    Layout.minimumWidth: 0

    ColumnLayout {
        id: body
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10
        Label {
            text: card.title
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
            font.pixelSize: 17
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Label {
            visible: text.length > 0
            text: card.description
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
        }
        GridLayout {
            visible: card.facts.length > 0
            columns: Math.max(1, Math.min(4, Math.floor(width / 145)))
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            rowSpacing: 12
            columnSpacing: 10
            Repeater {
                model: card.facts
                delegate: ColumnLayout {
                    id: fact
                    required property var modelData
                    spacing: 3
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 1
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: fact.modelData.label
                        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: fact.modelData.value
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.pixelSize: 17
                        font.weight: Font.Medium
                    }
                }
            }
        }
    }
}
