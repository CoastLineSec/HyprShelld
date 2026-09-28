pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Button {
    id: root

    implicitHeight: 44
    leftPadding: 14
    rightPadding: 14
    font.family: ShellTheme.fontFamily

    background: Rectangle {
        radius: 12
        color: !root.enabled ? ShellTheme.track
            : root.highlighted ? ShellTheme.primary
            : root.down ? ShellTheme.surfacePressed
            : root.hovered ? ShellTheme.neutralButtonHover : ShellTheme.neutralButton
        border.width: root.visualFocus ? 2 : 0
        border.color: ShellTheme.primary
    }

    contentItem: Label {
        text: root.text
        textFormat: Text.PlainText
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: !root.enabled ? ShellTheme.onSurfaceDisabled
            : root.highlighted ? ShellTheme.primaryForeground : ShellTheme.onSurface
    }
}
