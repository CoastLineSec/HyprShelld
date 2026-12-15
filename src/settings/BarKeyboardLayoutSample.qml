pragma ComponentBehavior: Bound

import HyprShelld.UI

KeyboardLayoutButton {
    required property var settings
    displaySettings: Object.assign({}, KeyboardLayoutWidgetSettings.defaults, settings)

    // Show both indicators in the preview without observing the user's keyboard.
    enabled: false
    keyboard: ({
        available: true,
        code: "US",
        name: qsTr("English (US)"),
        capsLock: true,
        numLock: true,
        layouts: [{ code: "US", variant: "", label: "US" }],
        index: 0
    })
}
