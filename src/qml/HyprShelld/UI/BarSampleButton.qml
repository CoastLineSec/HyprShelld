pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    property bool selected: false
    implicitWidth: label.implicitWidth + 20
    implicitHeight: 32
    hoverEnabled: true
    text: qsTr("Sample widget")
    Accessible.name: text
    Accessible.role: Accessible.Button
    Accessible.checkable: true
    Accessible.checked: selected

    background: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }

    contentItem: Text {
        id: label
        text: root.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurface
    }
}
