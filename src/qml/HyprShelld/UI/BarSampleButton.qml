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

    background: BarWidgetBackground {
        control: root
        selected: root.selected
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
