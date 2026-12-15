pragma ComponentBehavior: Bound

import HyprShelld.UI

KeepAwakeButton {
    id: sample

    required property var settings
    displaySettings: Object.assign({}, KeepAwakeWidgetSettings.defaults, settings)
    enabled: false
    provider: ({
        active: true, busy: false, displayAvailable: true, errorMessage: "",
        scope: sample.displaySettings.scope, duration: sample.displaySettings.duration,
        remainingSeconds: sample.displaySettings.duration === "indefinite"
            ? -1 : Number(sample.displaySettings.duration) * 60
    })
}
