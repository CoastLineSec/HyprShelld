import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ToolButton {
    id: control

    palette.buttonText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    background: ControlSurface {
        implicitWidth: 40
        flat: true
        hovered: control.hovered || control.checked
        pressed: control.down
        focused: control.visualFocus
    }
}
