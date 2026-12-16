import QtQuick

Rectangle {
    id: section

    property color emphasis: "transparent"

    radius: ControlMetrics.menuRadius
    color: ShellTheme.card
    border.width: ControlMetrics.simple && !ControlMetrics.highContrast && emphasis.a === 0 ? 0 : 1
    border.color: emphasis.a > 0 ? emphasis : ControlMetrics.highContrast ? ShellTheme.onSurface
        : ControlMetrics.precise ? ShellTheme.outline : Qt.alpha(ShellTheme.onSurface, 0.13)
    gradient: ControlMetrics.fluid && !ControlMetrics.highContrast ? tint : null

    Gradient {
        id: tint
        GradientStop { position: 0; color: ShellTheme.overlay(ShellTheme.primary, 0.095, section.color) }
        GradientStop { position: 1; color: section.color }
    }
}
