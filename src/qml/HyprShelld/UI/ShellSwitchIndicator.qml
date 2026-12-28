import QtQuick

Rectangle {
    id: track

    property string controlStyle: ShellTheme.controlStyle
    property bool checked: false
    property bool mirrored: false
    property real visualPosition: checked !== mirrored ? 1 : 0
    property bool pressed: false
    property bool hovered: false
    property bool focused: false
    readonly property bool fluid: controlStyle === "fluid"
    readonly property bool structured: controlStyle === "structured"
    readonly property bool precise: controlStyle === "precise"
    readonly property int inset: fluid ? 2 : structured ? 4 : 3
    readonly property bool strongContrast: ControlMetrics.active && ControlMetrics.highContrast

    implicitWidth: fluid ? 45 : structured ? 40 : precise ? 36 : 37
    implicitHeight: structured || precise ? 20 : fluid ? 23 : 21
    radius: controlStyle === "simple" ? 8 : height / 2
    opacity: enabled ? 1 : strongContrast ? 0.7 : 0.5
    color: strongContrast ? (checked ? ShellTheme.onSurface : ShellTheme.card)
        : checked ? (precise ? ShellTheme.primaryContainer : controlStyle === "simple" && ShellTheme.standardAccent
            ? "#00b6bd" : ShellTheme.primary)
        : structured ? "transparent" : precise ? ShellTheme.well
        : ShellTheme.overlay(ShellTheme.onSurface, fluid ? 0.29 : 0.30, ShellTheme.card)
    border.width: ControlMetrics.highContrast || precise || (structured && !checked) ? 1 : 0
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface
        : checked || hovered ? ShellTheme.primary : ShellTheme.onSurfaceMuted
    Rectangle {
        anchors.fill: parent
        anchors.margins: track.strongContrast ? -5 : -3
        radius: track.controlStyle === "simple" ? 5 : height / 2
        color: "transparent"
        border.width: track.focused ? ControlMetrics.focusWidth : track.hovered ? 1 : 0
        border.color: track.focused ? ControlMetrics.focusColor : ShellTheme.outlineStrong
    }
    Rectangle {
        id: thumb
        height: parent.height - 2 * track.inset
        width: height + (track.fluid ? 5 : 0)
        y: track.inset
        x: track.inset + track.visualPosition * (parent.width - width - 2 * track.inset)
        radius: track.controlStyle === "simple" ? 5 : height / 2
        scale: track.pressed || (track.structured && track.hovered) ? 1.12 : 1
        color: track.strongContrast ? (track.checked ? ShellTheme.card : ShellTheme.onSurface)
            : track.fluid ? Qt.rgba(1, 1, 1, track.pressed ? 0.72 : 1)
            : track.precise ? (track.checked ? ShellTheme.primary : ShellTheme.neutralButtonHover)
            : track.checked && track.structured ? ShellTheme.primaryForeground
            : track.structured ? ShellTheme.onSurfaceMuted : "white"
        border.width: ControlMetrics.highContrast || track.precise || track.fluid ? 1 : 0
        border.color: ControlMetrics.highContrast ? ShellTheme.onSurface
            : track.fluid ? "white" : track.checked ? ShellTheme.primary : ShellTheme.onSurfaceMuted
        Behavior on x {
            enabled: !track.pressed && (!ControlMetrics.active || ControlMetrics.motionEnabled)
            NumberAnimation {
                duration: ControlMetrics.active ? ControlMetrics.feedbackDuration : 140
                easing.type: ControlMetrics.active ? ControlMetrics.easing : Easing.OutCubic
            }
        }
        Behavior on scale {
            enabled: !ControlMetrics.active || ControlMetrics.motionEnabled
            NumberAnimation { duration: ControlMetrics.active ? ControlMetrics.feedbackDuration : 90 }
        }
    }
}
