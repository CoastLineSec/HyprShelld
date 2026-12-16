pragma Singleton

import QtQuick

QtObject {
    // Each application owns its QML engine. Only Settings opts shared controls
    // into the settings presentation, including those inside embedded panels.
    property bool active: false
    property int contrastPreference: Application.styleHints.accessibility?.contrastPreference ?? 0
    readonly property bool highContrast: active ? contrastPreference === Qt.HighContrast : ControlMetrics.highContrast
    readonly property int focusWidth: active && highContrast ? 3 : 2
    readonly property color focusColor: !active ? ShellTheme.primary
        : highContrast ? ShellTheme.onSurface : ShellTheme.accentText

    function optionOutline(focused: bool, selected: bool, hovered: bool): color {
        if (focused)
            return focusColor;
        if (highContrast)
            return ShellTheme.onSurface;
        return selected || (ControlMetrics.precise && hovered) ? ShellTheme.primary : ShellTheme.outline;
    }

    property bool animationsEnabled: true
    readonly property bool motionEnabled: active && animationsEnabled && !ControlMetrics.precise
        && !prefersReducedMotion(Application.styleHints.accessibility)
    readonly property int feedbackDuration: !motionEnabled ? 0
        : ControlMetrics.fluid ? 165 : ControlMetrics.structured ? 80 : 120
    readonly property int popupDuration: !motionEnabled ? 0
        : ControlMetrics.fluid ? 220 : ControlMetrics.structured ? 110 : 145
    readonly property int easing: ControlMetrics.fluid ? Easing.OutBack
        : ControlMetrics.structured ? Easing.OutQuad : ControlMetrics.precise ? Easing.Linear : Easing.OutCubic

    // Qt 6.11 has neither the preference nor its enum. Only read the enum
    // on 6.12+ when the accessibility hints expose the new property.
    function prefersReducedMotion(hints): bool {
        if (hints?.motionPreference === undefined)
            return false;
        // qmllint disable missing-property
        return hints.motionPreference === Qt.ReducedMotion;
        // qmllint enable missing-property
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
