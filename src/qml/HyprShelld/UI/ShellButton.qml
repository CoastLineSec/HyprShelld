import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control

    horizontalPadding: padding + (ControlMetrics.fluid ? 8 : 4)
    palette.brightText: enabled ? ShellTheme.primaryForeground : ShellTheme.onSurfaceDisabled
    palette.buttonText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.windowText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.highlight: ShellTheme.applicationAccent
    background: ControlSurface {
        accent: ShellTheme.applicationAccent
        implicitWidth: 100
        flat: control.flat
        emphasized: control.highlighted || control.checked
        pressed: control.down
        hovered: control.hovered
        focused: control.visualFocus
    }
}
