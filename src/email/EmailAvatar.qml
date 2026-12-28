pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Rectangle {
    id: avatar
    required property string name
    property color accent: ShellTheme.appAccent("Emaild")
    property bool sender: false
    property string colorSlot: ""
    readonly property color tint: {
        switch (colorSlot) {
        case "primary": return ShellTheme.primary;
        case "companion": return ShellTheme.companion;
        case "secondary": return ShellTheme.secondary;
        case "tertiary": return ShellTheme.tertiary;
        default: return /^#[0-9a-fA-F]{6}$/.test(colorSlot) ? colorSlot : accent;
        }
    }
    implicitWidth: 36
    implicitHeight: implicitWidth
    radius: sender ? height / 2 : ControlMetrics.radius(height)
    color: ControlMetrics.highContrast ? ShellTheme.card : sender ? tint : ShellTheme.overlay(tint, 0.24, ShellTheme.card)
    gradient: sender && !ControlMetrics.highContrast ? avatarGradient : null
    Gradient {
        id: avatarGradient
        GradientStop { position: 0; color: Qt.lighter(avatar.tint, 1.24) }
        GradientStop { position: 1; color: avatar.tint }
    }
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.overlay(tint, 0.48, ShellTheme.card)
    border.width: ControlMetrics.precise || ControlMetrics.highContrast ? 1 : 0
    Accessible.ignored: true

    Label {
        anchors.centerIn: parent
        text: {
            const parts = (avatar.name.trim() || "?").split(/\s+/);
            const last = avatar.sender && parts.length > 1 ? Array.from(parts[parts.length - 1])[0] : "";
            return String(Array.from(parts[0])[0] + last).toLocaleUpperCase();
        }
        textFormat: Text.PlainText
        color: !avatar.sender || ControlMetrics.highContrast ? ShellTheme.onSurface
            : avatar.colorSlot === "primary" ? ShellTheme.primaryForeground
            : avatar.colorSlot && avatar.tint.hslLightness > 0.5 ? "black" : "white"
        font.pixelSize: Math.round(avatar.height * 0.37)
        font.weight: Font.DemiBold
    }
}
