pragma ComponentBehavior: Bound

import HyprShelld.UI

NightLightButton {
    required property var settings
    displaySettings: Object.assign({}, NightLightWidgetSettings.defaults, settings)
    enabled: false
    provider: ({
        available: true, nightLightRoutineSupported: true, hyprsunsetAvailable: true,
        nightLightEnabled: true, nightLightCurrentTemperature: 4000,
        nightLightAutomatic: false, nightLightOverride: "auto"
    })
}
