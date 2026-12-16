pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    property bool selected: false
    property string instanceId: ""
    property string edge: "top"
    property var battery: null
    property var displaySettings: PowerWidgetSettings.defaults

    objectName: "powerButton"
    implicitWidth: 40
    implicitHeight: implicitWidth
    hoverEnabled: true
    text: qsTr("Power")
    Accessible.name: text
    Accessible.description: enabled && batteryIcon.present ? batteryIcon.description : qsTr("Open session and power actions")
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: BarWidgetBackground {
        control: root
        selected: root.selected
    }

    contentItem: Item {
        PowerIcon {
            objectName: "powerSessionIcon"
            visible: !batteryIcon.present
            anchors.centerIn: parent
        }
        PowerBatteryIndicator {
            id: batteryIcon
            objectName: "powerBatteryIcon"
            anchors.centerIn: parent
            battery: root.battery
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: batteryIcon.present && root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: batteryIcon.description
    }
}
