pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Rectangle {
    id: avatar
    required property string name
    property color accent: ShellTheme.primary
    implicitWidth: 36
    implicitHeight: implicitWidth
    radius: ControlMetrics.radius(height)
    color: ControlMetrics.highContrast ? ShellTheme.card : ShellTheme.overlay(accent, 0.24, ShellTheme.card)
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.overlay(accent, 0.48, ShellTheme.card)
    border.width: ControlMetrics.precise || ControlMetrics.highContrast ? 1 : 0
    Accessible.ignored: true

    Label {
        anchors.centerIn: parent
        text: Array.from(avatar.name.trim() || "?")[0].toLocaleUpperCase()
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        font.pixelSize: Math.round(avatar.height * 0.41)
        font.weight: Font.DemiBold
    }
}
