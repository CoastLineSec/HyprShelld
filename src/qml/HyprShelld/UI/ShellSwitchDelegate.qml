import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.SwitchDelegate {
    id: control

    indicator: ShellSwitchIndicator {
        checked: control.checked
        mirrored: control.mirrored
        visualPosition: control.visualPosition
        focused: control.visualFocus
        pressed: control.down
        hovered: control.hovered
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: control.topPadding + (control.availableHeight - height) / 2
    }
    background: ControlSurface {
        flat: true
        pressed: control.down
        hovered: control.hovered || control.highlighted
        radius: ControlMetrics.fieldRadius
    }
}
