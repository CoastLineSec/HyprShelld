import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ScrollBar {
    id: bar

    readonly property bool engaged: hovered || pressed
    readonly property real extent: horizontal ? availableWidth : availableHeight
    property real thickness: ControlMetrics.precise ? 8
        : ControlMetrics.fluid ? (engaged ? 8 : 4)
        : ControlMetrics.structured ? (engaged ? 7 : 3) : (engaged ? 8 : 6)

    padding: 1
    hoverEnabled: true
    visible: policy === Basic.ScrollBar.AlwaysOn || (policy === Basic.ScrollBar.AsNeeded && size < 1)
    minimumSize: extent > 0 ? Math.min(1, 28 / extent) : 1
    // Keep the drag target stable while the visible thumb expands.
    contentItem: Item {
        implicitWidth: 10
        implicitHeight: 10

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: bar.horizontal ? 0 : (parent.implicitWidth - bar.thickness) / 2
            anchors.rightMargin: anchors.leftMargin
            anchors.topMargin: bar.horizontal ? (parent.implicitHeight - bar.thickness) / 2 : 0
            anchors.bottomMargin: anchors.topMargin
            radius: ControlMetrics.precise ? 1 : ControlMetrics.structured ? 2 : bar.thickness / 2
            color: bar.pressed ? ShellTheme.primary
                : SettingsMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
            opacity: bar.engaged || SettingsMetrics.highContrast ? 1
                : bar.active || ControlMetrics.precise ? 0.85 : ControlMetrics.fluid ? 0.45 : 0.6
            border.width: ControlMetrics.precise ? 1 : 0
            border.color: ShellTheme.outlineStrong
            Behavior on opacity {
                enabled: SettingsMetrics.motionEnabled
                NumberAnimation { duration: SettingsMetrics.feedbackDuration }
            }
        }
    }
    background: Rectangle {
        radius: ControlMetrics.precise ? 1 : ControlMetrics.fieldRadius
        color: Qt.alpha(ShellTheme.onSurface, SettingsMetrics.highContrast ? 0.20 : 0.08)
        visible: ControlMetrics.precise || bar.engaged || SettingsMetrics.highContrast
    }
    Behavior on thickness {
        enabled: SettingsMetrics.motionEnabled
        NumberAnimation {
            duration: SettingsMetrics.feedbackDuration
            easing.type: SettingsMetrics.easing
        }
    }
}
