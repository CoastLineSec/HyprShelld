import QtQuick
import QtQuick.Controls.Basic as Basic
import HyprShelld.UI

Basic.TabBar {
    spacing: 0

    background: Rectangle {
        radius: ControlMetrics.radius(height)
        color: ControlMetrics.structured ? "transparent" : ShellTheme.card
        border.width: ControlMetrics.precise || ControlMetrics.highContrast ? 1 : 0
        border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
    }
}
