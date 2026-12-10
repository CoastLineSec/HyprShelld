pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: action
    property string actionName: text
    property bool arrow: false
    property bool destructive: false
    implicitWidth: Math.max(34, actionLabel.implicitWidth + 16)
    implicitHeight: 34
    hoverEnabled: true
    Accessible.name: actionName
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    contentItem: Text {
        id: actionLabel
        text: action.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.family: ShellTheme.fontFamily
        font.pixelSize: action.arrow ? 22 : 13
        color: !action.enabled ? ShellTheme.onSurfaceDisabled : action.destructive ? ShellTheme.error : ShellTheme.primary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 8
        color: action.down ? ShellTheme.surfacePressed : action.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: action.visualFocus ? 1 : 0
        border.color: ShellTheme.primary
    }
}
