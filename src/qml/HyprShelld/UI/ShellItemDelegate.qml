import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ItemDelegate {
    id: control

    property bool selectedOption: false
    palette.text: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.highlightedText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    background: ControlSurface {
        implicitWidth: 100
        radius: Math.min(ControlMetrics.fieldRadius, height / 2)
        flat: !control.selectedOption
        restingColor: ShellTheme.overlay(ShellTheme.primary, 0.13, ShellTheme.floating)
        hovered: control.hovered || control.highlighted
        pressed: control.down
        focused: control.visualFocus || (control.highlighted && (ControlMetrics.precise || SettingsMetrics.highContrast))
        Rectangle {
            visible: control.selectedOption && ControlMetrics.structured
            x: control.mirrored ? parent.width - width : 0
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: parent.height / 2
            radius: 1.5
            color: ShellTheme.primary
        }
    }
}
