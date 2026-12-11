pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

ToolTip {
    id: tip
    required property string edge
    readonly property bool vertical: FrameGeometry.vertical(edge)

    popupType: Popup.Window
    delay: 500
    horizontalPadding: 12
    verticalPadding: 8
    width: Math.min(344, implicitWidth)
    background: Rectangle {
        color: ShellTheme.floating
        radius: ControlMetrics.radius(height)
        border.width: 1
        border.color: ShellTheme.outline
    }
    x: vertical ? (edge === "left" ? parent.width + 4 : -implicitWidth - 4) : (parent.width - implicitWidth) / 2
    y: vertical ? (parent.height - implicitHeight) / 2 : (edge === "top" ? parent.height + 4 : -implicitHeight - 4)
    contentItem: Text {
        text: tip.text
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        maximumLineCount: 5
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
}
