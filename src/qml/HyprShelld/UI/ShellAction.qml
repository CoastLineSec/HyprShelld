import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ToolButton {
    id: root

    property string glyph: ""
    property string hint: ""
    property color accent: "transparent"
    property int glyphSize: 17
    readonly property bool highlightedAction: accent.a > 0 || checked
    readonly property color ink: accent.a > 0 ? accent : checked ? ShellTheme.primary
        : text || hovered ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted

    implicitHeight: 32
    implicitWidth: contentItem.implicitWidth + (text ? 22 : 13)
    padding: 0
    hoverEnabled: true
    opacity: enabled ? 1 : 0.48
    Accessible.name: hint || text
    Basic.ToolTip.text: hint
    Basic.ToolTip.visible: !!hint && (hovered || visualFocus)
    Basic.ToolTip.delay: 550

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 7
            ShellGlyph {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!root.glyph
                name: root.glyph
                size: root.glyphSize
                color: root.ink
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!root.text
                text: root.text
                textFormat: Text.PlainText
                font.family: ShellTheme.fontFamily
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: root.ink
            }
        }
    }
    background: Rectangle {
        radius: 8
        color: Qt.alpha(root.ink, root.down ? 0.22 : (root.highlightedAction ? 0.125 : 0)
                        + (root.hovered ? 0.07 : 0))
        border.width: root.visualFocus ? 2 : 0
        border.color: ShellTheme.primary
        Behavior on color { ColorAnimation { duration: 100 } }
    }
}
