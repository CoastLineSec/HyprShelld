pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Slider {
    id: slider

    readonly property bool styled: ControlMetrics.active
    readonly property bool strongContrast: styled && ControlMetrics.highContrast
    readonly property bool marked: styled && ControlMetrics.precise
    readonly property bool glass: styled && ControlMetrics.fluid && !ControlMetrics.highContrast
    readonly property bool ring: styled && ControlMetrics.structured

    handle: Rectangle {
        id: knob
        readonly property real length: slider.glass ? 30 : slider.marked ? 14
            : ControlMetrics.fluid ? 25 : ControlMetrics.precise ? 16 : ControlMetrics.simple ? 15 : 20
        readonly property real breadth: slider.styled && !ControlMetrics.simple ? 20 : length
        implicitWidth: slider.horizontal ? length : breadth
        implicitHeight: slider.horizontal ? breadth : length
        x: slider.leftPadding + (slider.availableWidth - width) * (slider.horizontal ? slider.visualPosition : 0.5)
        y: slider.topPadding + (slider.availableHeight - height) * (slider.horizontal ? 0.5 : slider.visualPosition)
        radius: slider.marked ? 3 : Math.min(width, height) / 2
        scale: slider.pressed ? (slider.ring ? 0.94 : 1.1)
            : slider.styled && slider.hovered && !slider.marked ? 1.05 : 1
        Behavior on scale {
            enabled: ControlMetrics.motionEnabled
            NumberAnimation { duration: ControlMetrics.feedbackDuration; easing.type: ControlMetrics.easing }
        }
        color: !slider.enabled ? ShellTheme.onSurfaceDisabled
            : slider.strongContrast ? ShellTheme.card
            : slider.marked ? ShellTheme.card : ControlMetrics.simple ? "white"
            : ControlMetrics.fluid ? "white" : ControlMetrics.structured ? ShellTheme.floating : ShellTheme.primary
        border.color: slider.strongContrast ? ShellTheme.onSurface
            : ControlMetrics.simple ? Qt.alpha(ShellTheme.onSurface, 0.18)
            : slider.marked ? (slider.enabled ? ShellTheme.primary : ShellTheme.onSurfaceDisabled)
            : ControlMetrics.precise ? ShellTheme.primaryForeground : ShellTheme.outlineStrong
        border.width: slider.marked || slider.strongContrast ? 2 : 1
        gradient: slider.glass && slider.enabled ? sheen : null
        Gradient {
            id: sheen
            GradientStop { position: 0; color: "white" }
            GradientStop { position: 0.55; color: ShellTheme.overlay(ShellTheme.primary, 0.12, Qt.rgba(1, 1, 1, 1)) }
            GradientStop { position: 1; color: "white" }
        }
        Rectangle {
            anchors.centerIn: parent
            visible: ControlMetrics.structured
            width: slider.ring && slider.pressed ? 14 : parent.width / 2
            height: width
            radius: width / 2
            color: slider.enabled ? ShellTheme.primary : ShellTheme.onSurfaceDisabled
            Behavior on width {
                enabled: slider.ring && ControlMetrics.motionEnabled
                NumberAnimation { duration: ControlMetrics.feedbackDuration; easing.type: ControlMetrics.easing }
            }
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: slider.strongContrast ? -5 : -3
            visible: slider.visualFocus
            radius: slider.marked ? 5 : Math.min(width, height) / 2
            border.width: ControlMetrics.focusWidth
            border.color: ControlMetrics.focusColor
            color: "transparent"
        }
    }
    background: Rectangle {
        id: rail
        readonly property real thickness: slider.glass ? 8 : slider.ring ? 4 : ControlMetrics.railHeight
        implicitWidth: slider.horizontal ? 200 : slider.styled ? 44 : thickness
        implicitHeight: slider.horizontal ? slider.styled ? 44 : thickness : 200
        width: slider.horizontal ? slider.availableWidth : thickness
        height: slider.horizontal ? thickness : slider.availableHeight
        x: slider.leftPadding + (slider.availableWidth - width) / 2
        y: slider.topPadding + (slider.availableHeight - height) / 2
        radius: thickness / 2
        color: slider.strongContrast ? ShellTheme.card : ShellTheme.track
        border.width: slider.strongContrast ? 1 : 0
        border.color: ShellTheme.onSurface
        Rectangle {
            x: slider.horizontal && slider.mirrored ? parent.width - width : 0
            y: slider.horizontal ? 0 : parent.height - height
            width: parent.width * (slider.horizontal ? slider.position : 1)
            height: parent.height * (slider.horizontal ? 1 : slider.position)
            radius: parent.radius
            color: !slider.enabled ? ShellTheme.onSurfaceDisabled
                : slider.strongContrast ? ShellTheme.onSurface : ShellTheme.primary
        }

        // Place marks on reachable values along the actual thumb travel.
        // Limit their count even for very fine or continuous ranges.
        Repeater {
            id: ticks
            readonly property int divisions: {
                if (!slider.marked)
                    return 0;
                const travel = (slider.horizontal ? rail.width : rail.height) - knob.length;
                const range = Math.abs(slider.to - slider.from);
                if (travel < 36 || !range)
                    return 0;
                const steps = slider.stepSize > 0 ? range / slider.stepSize : 0;
                for (let count = Math.min(10, Math.floor(travel / 12)); count >= 1; --count) {
                    if (!steps || Math.abs(steps / count - Math.round(steps / count)) < 0.000001)
                        return count;
                }
                return 1;
            }
            model: divisions ? divisions + 1 : 0
            Rectangle {
                required property int index
                readonly property real fraction: index / Math.max(1, ticks.divisions)
                readonly property int length: index === 0 || fraction === 0.5 || fraction === 1 ? 6 : 3
                width: slider.horizontal ? 1 : length
                height: slider.horizontal ? length : 1
                x: slider.horizontal ? Math.round(knob.width / 2 + (rail.width - knob.width) * fraction) : rail.width + 3
                y: slider.horizontal ? rail.height + 3 : Math.round(knob.height / 2 + (rail.height - knob.height) * fraction)
                color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outlineStrong
            }
        }
    }
}
