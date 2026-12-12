pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    property bool selected: false
    property string instanceId: ""
    property var displaySettings: PowerWidgetSettings.defaults

    objectName: "powerButton"
    implicitWidth: 40
    implicitHeight: implicitWidth
    hoverEnabled: true
    text: qsTr("Power")
    Accessible.name: text
    Accessible.description: qsTr("Open session and power actions")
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
        PowerIcon { anchors.centerIn: parent }
    }
}
