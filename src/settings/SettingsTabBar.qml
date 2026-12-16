import QtQuick
import QtQuick.Controls.Basic as Basic
import HyprShelld.UI

Basic.TabBar {
    spacing: 0

    background: Rectangle {
        radius: ControlMetrics.radius(height)
        color: ControlMetrics.structured ? "transparent" : ShellTheme.card
        border.width: ControlMetrics.precise || SettingsMetrics.highContrast ? 1 : 0
        border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
    }
}
