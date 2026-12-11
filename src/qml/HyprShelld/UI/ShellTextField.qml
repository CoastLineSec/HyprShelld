import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: control

    color: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    placeholderTextColor: ShellTheme.onSurfaceMuted
    selectionColor: ShellTheme.primary
    selectedTextColor: ShellTheme.primaryForeground
    background: ControlSurface {
        implicitWidth: 200
        field: true
        focused: control.activeFocus
        hovered: control.hovered
    }
}
