import QtQuick

Rectangle {
    id: surface

    property color accent: ShellTheme.primary
    property bool emphasized: false
    property bool focused: false
    property bool pressed: false
    property bool hovered: false
    property bool field: false
    property bool flat: false
    property color restingColor: field ? ShellTheme.well : ShellTheme.neutralButton

    implicitHeight: 40
    radius: field ? ControlMetrics.fieldRadius : ControlMetrics.radius(height)
    color: {
        if (flat && !emphasized && !pressed && !hovered)
            return "transparent";
        if (!enabled)
            return ShellTheme.track;
        if (emphasized)
            return pressed ? ShellTheme.overlay(ShellTheme.primaryForeground, 0.14, accent)
                           : accent;
        if (pressed)
            return ShellTheme.surfacePressed;
        if (hovered && !field)
            return ShellTheme.neutralButtonHover;
        return restingColor;
    }
    border.width: focused ? ControlMetrics.focusWidth : ControlMetrics.highContrast ? 1 : flat && !hovered ? 0
        : field || ControlMetrics.fluid ? 1 : ControlMetrics.borderWidth
    border.color: focused ? (emphasized ? ShellTheme.primaryForeground : ControlMetrics.focusColor)
        : ControlMetrics.highContrast ? ShellTheme.onSurface
        : ControlMetrics.precise && hovered ? accent
        : ControlMetrics.precise ? ShellTheme.outlineStrong : ControlMetrics.simple ? ShellTheme.divider : ShellTheme.outline

    // Keep highlights in the control itself, independent of the window material.
    Rectangle {
        anchors.fill: parent
        anchors.margins: surface.border.width
        visible: ControlMetrics.fluid && !ControlMetrics.highContrast && !surface.flat && surface.enabled
        radius: Math.max(0, surface.radius - surface.border.width)
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, ShellTheme.isLight ? 0.55 : 0.13) }
            GradientStop { position: 0.52; color: "transparent" }
            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.035) }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        visible: ControlMetrics.structured && !surface.flat && !(ControlMetrics.active && ControlMetrics.highContrast)
        width: Math.max(0, parent.width - 2 * parent.radius)
        height: surface.focused ? 2 : 1
        color: surface.focused ? (ControlMetrics.active ? surface.border.color : ShellTheme.primary)
            : ShellTheme.outlineStrong
    }
    // Separate the inner focus stroke from the surrounding card, even when
    // the palette's on-primary color is close to the card color.
    Rectangle {
        visible: ControlMetrics.active && surface.focused && surface.emphasized
        anchors.fill: parent
        anchors.margins: -1
        radius: surface.radius + 1
        color: "transparent"
        border.color: ShellTheme.onSurface
    }
}
