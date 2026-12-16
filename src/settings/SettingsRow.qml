import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Control {
    id: row

    default property alias editor: layout.data
    property string title: ""
    property string description: ""
    property string controlObjectName: ""
    property string accessibleName: title
    property real minimumTargetSize: 44

    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    horizontalPadding: ControlMetrics.structured ? 12 : 0
    verticalPadding: ControlMetrics.structured ? 8 : 0
    background: Rectangle {
        visible: ControlMetrics.structured
        radius: SettingsMetrics.sectionRadius
        color: ShellTheme.floating
        border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface : Qt.alpha(ShellTheme.onSurface, 0.13)
    }
    contentItem: RowLayout {
        id: layout
        spacing: ControlMetrics.precise || ControlMetrics.structured ? 10 : 16

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: ControlMetrics.precise ? 1 : 3

            Label {
                Layout.fillWidth: true
                text: row.title
                color: row.palette.text
                font.pixelSize: 14
                font.weight: ControlMetrics.structured ? Font.DemiBold : Font.Medium
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: row.description
                color: row.palette.placeholderText
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }
}
