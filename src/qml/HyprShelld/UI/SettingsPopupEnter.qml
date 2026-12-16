import QtQuick

Transition {
    NumberAnimation {
        property: "opacity"
        from: 0
        to: 1
        duration: SettingsMetrics.active ? SettingsMetrics.popupDuration : 95
        easing.type: SettingsMetrics.active ? Easing.OutQuad : Easing.Linear
    }
    NumberAnimation {
        property: "scale"
        from: !SettingsMetrics.motionEnabled ? 1
            : ControlMetrics.fluid ? 0.94 : ControlMetrics.structured ? 0.98 : 1
        to: 1
        duration: SettingsMetrics.popupDuration
        easing.type: SettingsMetrics.easing
    }
}
