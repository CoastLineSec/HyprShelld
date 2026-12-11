import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TabButton {
    id: control

    palette.brightText: ShellTheme.onSurfaceMuted
    palette.windowText: ShellTheme.primaryForeground
    background: ControlSurface {
        emphasized: control.checked
        hovered: control.hovered
        pressed: control.down
        focused: control.visualFocus
    }
}
