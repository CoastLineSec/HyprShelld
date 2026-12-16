pragma Singleton

import QtQuick

QtObject {
    function optionOutline(focused: bool, selected: bool, hovered: bool): color {
        if (focused)
            return ControlMetrics.focusColor;
        if (ControlMetrics.highContrast)
            return ShellTheme.onSurface;
        return selected || (ControlMetrics.precise && hovered) ? ShellTheme.primary : ShellTheme.outline;
    }

    readonly property int titleSize: ControlMetrics.precise ? 24 : ControlMetrics.structured ? 30 : 28
    readonly property int titleWeight: ControlMetrics.simple ? Font.Bold : Font.DemiBold
    readonly property int headingSize: ControlMetrics.precise ? 16 : ControlMetrics.fluid ? 18 : 17

    readonly property int pageTop: ControlMetrics.precise ? 18 : ControlMetrics.structured ? 24 : 28
    readonly property int pageInset: ControlMetrics.precise ? 18 : ControlMetrics.structured ? 22 : 24
    readonly property int rowGap: ControlMetrics.precise ? 10 : ControlMetrics.structured ? 8
        : ControlMetrics.fluid ? 18 : 16
    readonly property int sectionGap: ControlMetrics.precise ? 10 : ControlMetrics.structured ? 12
        : ControlMetrics.fluid ? 20 : 16
    readonly property int sectionPadding: ControlMetrics.precise ? 12 : ControlMetrics.structured ? 14
        : ControlMetrics.fluid ? 18 : 16
    readonly property int sectionRadius: ControlMetrics.precise ? 4 : ControlMetrics.structured ? 7
        : ControlMetrics.fluid ? 19 : 13
}
