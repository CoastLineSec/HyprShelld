pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

TimeWidget {
    id: root

    required property var activation
    widgetSettings: root.activation.settings
    objectName: "timeComponent"
}
