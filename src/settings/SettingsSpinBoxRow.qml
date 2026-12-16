pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

SettingsRow {
    id: root

    property int from: 0
    property int to: 100
    property int value: 0
    property bool editable: false
    property int stepSize: 1

    signal valueModified(int value)

    ShellSpinBox {
        objectName: root.controlObjectName
        implicitHeight: Math.max(
            root.minimumTargetSize,
            implicitBackgroundHeight,
            implicitContentHeight + topPadding + bottomPadding
        )
        from: root.from
        to: root.to
        value: root.value
        editable: root.editable
        stepSize: root.stepSize
        enabled: root.enabled
        Accessible.name: root.accessibleName
        Accessible.description: root.description

        onValueModified: root.valueModified(value)
    }
}
