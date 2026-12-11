pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    property bool selected: false
    property int notificationCount: 0

    objectName: "notificationButton"
    implicitWidth: 40
    implicitHeight: implicitWidth
    hoverEnabled: true
    text: qsTr("Notifications")
    Accessible.name: text
    Accessible.description: enabled ? qsTr("%n active notification(s)", "", notificationCount) : ""
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }

    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 18
            height: 18
            ShapePath {
                strokeColor: ShellTheme.onSurface
                strokeWidth: 1.6
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M 2,13 C 4,11 4,10 4,7 A 5,5 0 0 1 14,7 C 14,10 14,11 16,13 Z M 7,16 Q 9,18 11,16" }
            }
        }
        Rectangle {
            objectName: "notificationUnreadDot"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: 7
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -6
            width: 7
            height: 7
            radius: width / 2
            color: ShellTheme.primary
            border.width: 1
            border.color: ShellTheme.card
            visible: root.enabled && root.notificationCount > 0
        }
    }
}
