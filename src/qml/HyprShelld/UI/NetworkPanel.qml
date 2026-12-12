pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property var network

    component PanelLabel: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        color: ShellTheme.onSurface
        elide: Text.ElideRight
    }
    component DetailRow: RowLayout {
        id: row
        required property string caption
        required property string value
        Layout.fillWidth: true
        visible: value.length > 0
        PanelLabel {
            Layout.fillWidth: false
            text: row.caption
            color: ShellTheme.onSurfaceMuted
        }
        PanelLabel {
            text: row.value
            horizontalAlignment: Text.AlignRight
        }
    }

    ColumnLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 16
        spacing: 8

        PanelLabel {
            text: qsTr("Network")
            font.pixelSize: 18
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            NetworkIcon {
                id: glyph
                kind: root.network?.kind ?? "unavailable"
                strength: root.network?.strength ?? -1
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                PanelLabel {
                    objectName: "networkConnectionName"
                    text: glyph.connected ? root.network?.connectionName ?? "" : ""
                    visible: text.length > 0
                    font.weight: Font.DemiBold
                }
                PanelLabel {
                    text: glyph.statusText
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }
        DetailRow {
            caption: qsTr("Interface")
            value: glyph.connected ? root.network?.interfaceName ?? "" : ""
        }
        DetailRow {
            caption: qsTr("Signal strength")
            value: glyph.kind === "wifi" && glyph.strength >= 0
                ? qsTr("%1%").arg(Number(glyph.strength).toLocaleString(Qt.locale(), "f", 0)) : ""
        }
    }
}
