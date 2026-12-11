import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextArea {
    id: control

    color: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    placeholderTextColor: ShellTheme.onSurfaceMuted
    selectionColor: ShellTheme.primary
    selectedTextColor: ShellTheme.primaryForeground
    background: ControlSurface {
        field: true
        focused: control.activeFocus
        hovered: control.hovered
    }
}
