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

    readonly property int sidebarWidth: 227
    readonly property int sidebarGutter: 11
    readonly property int navigationHeight: 44
    readonly property int navigationRadius: ControlMetrics.fluid ? navigationHeight / 2
        : ControlMetrics.precise ? 0 : ControlMetrics.structured ? 5 : 9
    readonly property int titleSize: ControlMetrics.precise ? 24 : ControlMetrics.structured ? 28 : 26
    readonly property int titleWeight: Font.DemiBold
    readonly property int headingSize: ControlMetrics.precise ? 16 : ControlMetrics.fluid ? 18 : 17

    readonly property int pageTop: ControlMetrics.precise ? 18 : ControlMetrics.structured ? 24 : 23
    readonly property int pageInset: ControlMetrics.precise ? 18 : ControlMetrics.structured ? 22 : 32
    readonly property int rowGap: ControlMetrics.precise ? 10 : ControlMetrics.structured ? 8
        : ControlMetrics.fluid ? 18 : 16
    readonly property int sectionGap: ControlMetrics.precise ? 10 : ControlMetrics.structured ? 12
        : ControlMetrics.fluid ? 20 : 15
    readonly property int sectionPadding: ControlMetrics.precise ? 12 : ControlMetrics.structured ? 14
        : ControlMetrics.fluid ? 18 : 16
    readonly property int sectionRadius: ControlMetrics.precise ? 4 : ControlMetrics.structured ? 7
        : ControlMetrics.fluid ? 19 : 13
}
