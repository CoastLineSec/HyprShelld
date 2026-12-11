pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.SpinBox {
    id: spin

    palette.text: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    background: ControlSurface {
        implicitWidth: 140
        field: true
        focused: spin.visualFocus
    }

    component Step: ControlSurface {
        required property bool increment
        implicitWidth: 36
        height: spin.height
        x: increment !== spin.mirrored ? spin.width - width : 0
        pressed: increment ? spin.up.pressed : spin.down.pressed
        hovered: increment ? spin.up.hovered : spin.down.hovered
        Text {
            anchors.centerIn: parent
            text: parent.increment ? "+" : "−"
            color: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
            font.pixelSize: 18
            Accessible.ignored: true
        }
    }
    up.indicator: Step { increment: true }
    down.indicator: Step { increment: false }
}
