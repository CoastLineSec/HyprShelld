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
        implicitHeight: SettingsMetrics.active ? 44 : 40
        field: true
        radius: SettingsMetrics.active ? ControlMetrics.radius(height) : ControlMetrics.fieldRadius
        focused: spin.visualFocus || (SettingsMetrics.active && spin.editable && spin.activeFocus)
    }

    // Qt Basic draws a second focus rectangle around its editor. Settings
    // uses a single outline around the value and both step buttons.
    Binding {
        target: spin
        property: "contentItem"
        when: SettingsMetrics.active
        value: Basic.TextField {
            z: 2
            text: spin.displayText
            padding: 1
            leftPadding: padding
            font: spin.font
            color: spin.palette.text
            selectionColor: spin.palette.highlight
            selectedTextColor: spin.palette.highlightedText
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            readOnly: !spin.editable
            validator: spin.validator
            inputMethodHints: spin.inputMethodHints
            Accessible.name: spin.Accessible.name
            Accessible.description: spin.Accessible.description
            background: null
        }
    }

    component Step: Item {
        id: step
        required property bool increment
        implicitWidth: 36
        implicitHeight: 40
        height: spin.height
        x: increment !== spin.mirrored ? spin.width - width : 0
        ControlSurface {
            anchors.fill: parent
            anchors.margins: !SettingsMetrics.active ? 0 : ControlMetrics.fluid ? 5 : 4
            pressed: step.increment ? spin.up.pressed : spin.down.pressed
            hovered: step.increment ? spin.up.hovered : spin.down.hovered
            flat: SettingsMetrics.active && ControlMetrics.structured && !SettingsMetrics.highContrast
            radius: SettingsMetrics.active && ControlMetrics.fluid
                ? Math.min(width, height) / 2 : ControlMetrics.radius(height)
        }
        Text {
            anchors.centerIn: parent
            text: step.increment ? "+" : "−"
            color: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
            font.pixelSize: 18
            Accessible.ignored: true
        }
    }
    up.indicator: Step { increment: true }
    down.indicator: Step { increment: false }
}
