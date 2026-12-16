pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

SettingsRow {
    id: root

    property bool checked: false

    signal valueModified(bool value)

    ShellSwitch {
        objectName: root.controlObjectName
        implicitHeight: Math.max(
            root.minimumTargetSize,
            implicitBackgroundHeight,
            implicitContentHeight + topPadding + bottomPadding
        )
        checked: root.checked
        enabled: root.enabled
        Accessible.name: root.accessibleName
        Accessible.description: root.description

        onClicked: {
            root.valueModified(checked);
            checked = Qt.binding(() => root.checked);
        }
    }
}
