import QtQuick

Rectangle {
    id: card

    property bool focused: false
    property bool hovered: false

    radius: ControlMetrics.menuRadius
    color: hovered ? ShellTheme.surfaceHover : ShellTheme.card
    border.width: focused ? ControlMetrics.focusWidth : ControlMetrics.simple && !ControlMetrics.highContrast ? 0 : 1
    border.color: focused ? ControlMetrics.focusColor : ControlMetrics.highContrast ? ShellTheme.onSurface
        : ControlMetrics.precise ? (hovered ? ShellTheme.primary : ShellTheme.outline)
        : Qt.alpha(ShellTheme.onSurface, 0.13)
    gradient: ControlMetrics.fluid && !ControlMetrics.highContrast ? tint : null

    Gradient {
        id: tint
        GradientStop { position: 0; color: ShellTheme.overlay(ShellTheme.primary, 0.095, card.color) }
        GradientStop { position: 1; color: card.color }
    }
}
