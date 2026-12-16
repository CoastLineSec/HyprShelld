pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI
import QtQuick.Layouts

SettingsRow {
    id: root

    property var model: []
    property int currentIndex: 0
    property real controlWidth: 160

    signal valueModified(int index)

    ShellComboBox {
        objectName: root.controlObjectName
        Layout.preferredWidth: root.controlWidth
        Layout.maximumWidth: root.controlWidth
        implicitHeight: Math.max(
            root.minimumTargetSize,
            implicitBackgroundHeight,
            implicitContentHeight + topPadding + bottomPadding
        )
        model: root.model
        currentIndex: root.currentIndex
        enabled: root.enabled
        Accessible.name: root.accessibleName
        Accessible.description: root.description

        onActivated: index => root.valueModified(index)
    }
}
