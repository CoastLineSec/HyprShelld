pragma ComponentBehavior: Bound

import HyprShelld.UI

ActiveWindowWidget {
    required property var settings
    displaySettings: Object.assign({}, ActiveWindowWidgetSettings.defaults, settings)

    // Use the same example on every monitor without reading open windows.
    enabled: false
    appName: qsTr("Text Editor")
    windowTitle: displaySettings.showTitle ? qsTr("Project notes") : ""
    iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Crect x='3' y='1' width='18' height='22' rx='4' fill='%237faaff'/%3E%3Cpath stroke='white' stroke-width='2' stroke-linecap='round' d='M7 7h10M7 12h10M7 17h5'/%3E%3C/svg%3E"
}
