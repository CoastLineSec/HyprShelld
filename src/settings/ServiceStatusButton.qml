import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellButton {
    id: control

    required property color statusColor
    property bool compact: false

    leftPadding: compact ? 0 : 14
    rightPadding: leftPadding
    hoverEnabled: true
    Accessible.name: qsTr("Desktop services")
    Accessible.description: text
    ToolTip.visible: hovered && (compact || summary.truncated)
    ToolTip.text: text

    background: Rectangle {
        color: control.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: control.visualFocus ? ControlMetrics.focusWidth : 0
        border.color: ControlMetrics.focusColor
        Rectangle { width: parent.width; height: 1; color: ShellTheme.divider }
    }

    contentItem: RowLayout {
        spacing: 9
        Rectangle {
            Layout.alignment: Qt.AlignCenter
            Layout.preferredWidth: 9
            Layout.preferredHeight: 9
            radius: width / 2
            color: control.statusColor
        }
        Label {
            id: summary
            visible: !control.compact
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: control.text
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        ShellGlyph {
            visible: !control.compact
            name: control.mirrored ? "chevron-left" : "chevron-right"
            color: ShellTheme.onSurfaceMuted
            size: 14
            Accessible.ignored: true
        }
    }
}
