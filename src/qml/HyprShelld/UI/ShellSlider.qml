import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Slider {
    id: slider

    handle: Rectangle {
        implicitWidth: ControlMetrics.fluid ? 25 : ControlMetrics.precise ? 16 : 20
        implicitHeight: implicitWidth
        x: slider.leftPadding + (slider.availableWidth - width) * (slider.horizontal ? slider.visualPosition : 0.5)
        y: slider.topPadding + (slider.availableHeight - height) * (slider.horizontal ? 0.5 : slider.visualPosition)
        radius: width / 2
        scale: slider.pressed ? 1.1 : 1
        color: !slider.enabled ? ShellTheme.onSurfaceDisabled
            : ControlMetrics.fluid ? "white" : ControlMetrics.structured ? ShellTheme.floating : ShellTheme.primary
        border.color: ControlMetrics.precise ? ShellTheme.primaryForeground : ShellTheme.outlineStrong
        border.width: 1
        Rectangle {
            anchors.centerIn: parent
            visible: ControlMetrics.structured
            width: parent.width / 2
            height: width
            radius: width / 2
            color: slider.enabled ? ShellTheme.primary : ShellTheme.onSurfaceDisabled
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            visible: slider.visualFocus
            radius: height / 2
            border.width: 2
            border.color: ShellTheme.primary
            color: "transparent"
        }
    }
    background: Rectangle {
        implicitWidth: slider.horizontal ? 200 : ControlMetrics.railHeight
        implicitHeight: slider.horizontal ? ControlMetrics.railHeight : 200
        width: slider.horizontal ? slider.availableWidth : implicitWidth
        height: slider.horizontal ? implicitHeight : slider.availableHeight
        x: slider.leftPadding + (slider.availableWidth - width) / 2
        y: slider.topPadding + (slider.availableHeight - height) / 2
        radius: ControlMetrics.railHeight / 2
        color: ShellTheme.outline
        Rectangle {
            x: slider.horizontal && slider.mirrored ? parent.width - width : 0
            y: slider.horizontal ? 0 : parent.height - height
            width: parent.width * (slider.horizontal ? slider.position : 1)
            height: parent.height * (slider.horizontal ? 1 : slider.position)
            radius: parent.radius
            color: slider.enabled ? ShellTheme.primary : ShellTheme.onSurfaceDisabled
        }
    }
}
