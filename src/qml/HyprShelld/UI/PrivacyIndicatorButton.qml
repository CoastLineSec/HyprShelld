pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    property var monitor: null
    property var displaySettings: PrivacyIndicatorWidgetSettings.defaults
    property string edge: "top"
    property bool selected: false
    readonly property bool capturing: monitor?.active ?? false
    readonly property bool unavailable: !capturing && !monitor?.available
    readonly property bool shown: capturing || unavailable || displaySettings.showIdle
    readonly property color tone: ControlMetrics.highContrast ? ShellTheme.onSurface
        : unavailable ? ShellTheme.warning
        : PrivacyIndicatorWidgetSettings.color(capturing ? displaySettings.captureColor : displaySettings.idleColor,
            ShellTheme)
    readonly property string status: unavailable ? qsTr("Status unavailable")
        : capturing ? qsTr("In use now") : qsTr("No current activity")

    objectName: "privacyIndicatorButton"
    visible: shown
    implicitWidth: shown ? 40 : 0
    implicitHeight: shown ? 40 : 0
    padding: 0
    hoverEnabled: true
    text: qsTr("Screen capture")
    Accessible.name: text
    Accessible.description: status
    Accessible.ignored: !shown || !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: BarWidgetBackground {
        control: root
        selected: root.selected
        accent: root.tone
        height: Math.min(parent.height, 34)
    }
    contentItem: Item {
        PrivacyIndicatorIcon {
            id: icon
            anchors.centerIn: parent
            ink: root.tone
            warning: root.unavailable
        }
        Rectangle {
            objectName: "privacyCaptureDot"
            visible: root.capturing
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 9
            anchors.verticalCenterOffset: -8
            width: 9
            height: width
            radius: width / 2
            color: root.tone
            border.width: 1
            border.color: icon.outlined ? ShellTheme.onSurface : ShellTheme.card
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: qsTr("%1 · %2").arg(root.text).arg(root.status)
    }
}
