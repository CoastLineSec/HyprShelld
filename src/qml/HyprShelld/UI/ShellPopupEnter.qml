import QtQuick

Transition {
    NumberAnimation {
        property: "opacity"
        from: 0
        to: 1
        duration: ControlMetrics.active ? ControlMetrics.popupDuration : 95
        easing.type: ControlMetrics.active ? Easing.OutQuad : Easing.Linear
    }
    NumberAnimation {
        property: "scale"
        from: !ControlMetrics.motionEnabled ? 1
            : ControlMetrics.fluid ? 0.94 : ControlMetrics.structured ? 0.98 : 1
        to: 1
        duration: ControlMetrics.popupDuration
        easing.type: ControlMetrics.easing
    }
}
