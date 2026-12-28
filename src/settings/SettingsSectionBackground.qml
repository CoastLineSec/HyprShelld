import HyprShelld.UI

ShellSectionBackground {
    radius: SettingsMetrics.sectionRadius
    border.width: 1
    border.color: emphasis.a > 0 ? emphasis : ControlMetrics.highContrast ? ShellTheme.onSurface
        : ControlMetrics.precise ? ShellTheme.outline : ShellTheme.divider
}
