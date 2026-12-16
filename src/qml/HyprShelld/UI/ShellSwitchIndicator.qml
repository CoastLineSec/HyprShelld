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
    readonly property bool strongContrast: SettingsMetrics.active && SettingsMetrics.highContrast

    implicitWidth: fluid ? 45 : structured ? 40 : precise ? 36 : 41
    implicitHeight: structured || precise ? 20 : 23
    radius: height / 2
    opacity: enabled ? 1 : strongContrast ? 0.7 : 0.5
    color: strongContrast ? (checked ? ShellTheme.onSurface : ShellTheme.card)
        : checked ? (precise ? ShellTheme.primaryContainer : ShellTheme.primary)
        : structured ? "transparent" : precise ? ShellTheme.well
        : ShellTheme.overlay(ShellTheme.onSurface, fluid ? 0.29 : 0.42, ShellTheme.card)
    border.width: SettingsMetrics.highContrast || precise || (structured && !checked) ? 1 : 0
    border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface
        : checked || hovered ? ShellTheme.primary : ShellTheme.onSurfaceMuted
    Rectangle {
        anchors.fill: parent
        anchors.margins: track.strongContrast ? -5 : -3
        radius: height / 2
        color: "transparent"
        border.width: track.focused ? SettingsMetrics.focusWidth : track.hovered ? 1 : 0
        border.color: track.focused ? SettingsMetrics.focusColor : ShellTheme.outlineStrong
    }
    Rectangle {
        id: thumb
        height: parent.height - 2 * track.inset
        width: height + (track.fluid ? 5 : 0)
        y: track.inset
        x: track.inset + track.visualPosition * (parent.width - width - 2 * track.inset)
        radius: height / 2
        scale: track.pressed || (track.structured && track.hovered) ? 1.12 : 1
        color: track.strongContrast ? (track.checked ? ShellTheme.card : ShellTheme.onSurface)
            : track.fluid ? Qt.rgba(1, 1, 1, track.pressed ? 0.72 : 1)
            : track.precise ? (track.checked ? ShellTheme.primary : ShellTheme.neutralButtonHover)
            : track.checked ? ShellTheme.primaryForeground
            : track.structured ? ShellTheme.onSurfaceMuted : "white"
        border.width: SettingsMetrics.highContrast || track.precise || track.fluid ? 1 : 0
        border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface
            : track.fluid ? "white" : track.checked ? ShellTheme.primary : ShellTheme.onSurfaceMuted
        Behavior on x {
            enabled: !track.pressed && (!SettingsMetrics.active || SettingsMetrics.motionEnabled)
            NumberAnimation {
                duration: SettingsMetrics.active ? SettingsMetrics.feedbackDuration : 140
                easing.type: SettingsMetrics.active ? SettingsMetrics.easing : Easing.OutCubic
            }
        }
        Behavior on scale {
            enabled: !SettingsMetrics.active || SettingsMetrics.motionEnabled
            NumberAnimation { duration: SettingsMetrics.active ? SettingsMetrics.feedbackDuration : 90 }
        }
    }
}
