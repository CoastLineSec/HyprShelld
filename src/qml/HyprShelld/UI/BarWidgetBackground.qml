import QtQuick
import QtQuick.Templates as T

Rectangle {
    id: surface

    property T.AbstractButton control
    property bool hovered: control?.hovered ?? false
    property bool focused: control?.visualFocus ?? false
    property bool selected: false
    property color accent: ShellTheme.primary
    property bool dragging: false
    property bool filled: false
    property bool animationsEnabled: true
    property bool pressed: dragging || (control?.down ?? false)
    readonly property bool highlighted: pressed || hovered || focused || selected

    anchors.centerIn: parent
    width: parent.width
    height: Math.min(parent.height, 32)
    radius: ControlMetrics.radius(Math.min(width, height))
    color: {
        if (pressed)
            return ShellTheme.surfacePressed;
        if (selected)
            return ShellTheme.overlay(accent, ControlMetrics.fluid ? 0.17 : 0.125, ShellTheme.floating);
        if (highlighted)
            return ShellTheme.surfaceHover;
        return filled ? ShellTheme.track : Qt.alpha(ShellTheme.surfaceHover, 0);
    }
    border.width: {
        if (focused)
            return ControlMetrics.focusWidth;
        if (ControlMetrics.highContrast && (highlighted || filled))
            return selected ? 2 : 1;
        if (dragging || (selected && ControlMetrics.simple))
            return 1;
        return highlighted && (ControlMetrics.precise || ControlMetrics.fluid) ? 1 : 0;
    }
    border.color: focused ? ControlMetrics.focusColor
        : ControlMetrics.highContrast ? ShellTheme.onSurface
        : dragging || (selected && ControlMetrics.precise) ? accent
        : ControlMetrics.fluid ? Qt.alpha(ShellTheme.onSurface, 0.16)
        : ControlMetrics.precise ? ShellTheme.outlineStrong : ShellTheme.outline

    Behavior on color {
        enabled: surface.animationsEnabled && ControlMetrics.motionEnabled && !ControlMetrics.highContrast
        ColorAnimation { duration: ControlMetrics.feedbackDuration; easing.type: ControlMetrics.easing }
    }

    Rectangle {
        objectName: "barWidgetSheen"
        anchors.fill: parent
        anchors.margins: surface.border.width
        radius: Math.max(0, surface.radius - surface.border.width)
        visible: ControlMetrics.fluid && !ControlMetrics.highContrast
        opacity: surface.color.a
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, ShellTheme.isLight ? 0.55 : 0.13) }
            GradientStop { position: 0.52; color: "transparent" }
            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.035) }
        }
    }
    Rectangle {
        objectName: "barWidgetAccent"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        width: Math.min(28, Math.floor(parent.width * 0.48))
        height: 2
        radius: 1
        visible: ControlMetrics.structured && surface.selected
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : surface.accent
    }
}
