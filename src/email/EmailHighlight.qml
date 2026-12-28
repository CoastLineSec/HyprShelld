pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Rectangle {
    id: surface

    required property bool selected
    required property bool hovered
    required property bool pressed
    required property bool focused

    readonly property color accent: ShellTheme.appAccent("Emaild")
    radius: ControlMetrics.fluid ? 16 : ControlMetrics.simple ? 11 : ControlMetrics.fieldRadius
    color: pressed ? ShellTheme.surfacePressed
        : selected ? ControlMetrics.highContrast ? ShellTheme.primaryContainer
            : ShellTheme.selection(surface.accent)
        : hovered ? ShellTheme.surfaceHover : "transparent"
    border.width: focused ? ControlMetrics.focusWidth
        : selected && (ControlMetrics.highContrast || ControlMetrics.fluid || ControlMetrics.precise)
            || hovered && ControlMetrics.precise ? 1 : 0
    border.color: focused ? ControlMetrics.focusColor : ControlMetrics.highContrast ? ShellTheme.onSurface
        : ControlMetrics.precise ? surface.accent : Qt.alpha(surface.accent, 0.40)
    Behavior on color {
        enabled: ControlMetrics.motionEnabled && !ControlMetrics.highContrast
        ColorAnimation { duration: ControlMetrics.feedbackDuration }
    }
    Rectangle {
        visible: surface.selected && ControlMetrics.structured
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: 3
        height: Math.round(parent.height * 0.6)
        radius: 1.5
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : surface.accent
    }
}
