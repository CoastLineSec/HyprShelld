pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    readonly property bool edgeHovered: hover.hovered || touch.pressed
    signal touchTapped()

    HoverHandler { id: hover }
    TapHandler {
        id: touch
        acceptedDevices: PointerDevice.TouchScreen
        onTapped: root.touchTapped()
    }
}
