pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    property var displaySettings: ScratchPadWidgetSettings.defaults
    property bool hasText: false
    property bool selected: false
    property string edge: "top"

    objectName: "scratchPadButton"
    implicitWidth: 40
    implicitHeight: 40
    padding: 0
    hoverEnabled: true
    text: qsTr("Scratch Pad")
    Accessible.name: text
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: BarWidgetBackground {
        control: root
        selected: root.selected
        height: FrameGeometry.vertical(root.edge) ? parent.height : Math.min(parent.height, 32)
    }
    contentItem: Item {
        Shape {
            width: 20
            height: 20
            anchors.centerIn: parent
            ShapePath {
                strokeColor: ShellTheme.onSurface
                strokeWidth: 1.6
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                fillColor: "transparent"
                PathSvg {
                    path: "M9 3H4Q2 3 2 5V16Q2 18 4 18H15Q17 18 17 16V11 M7 13L8 9.5L15.5 2Q16.5 1 17.5 2L18 2.5Q19 3.5 18 4.5L10.5 12Z M14 3.5L16.5 6"
                }
            }
        }
        Rectangle {
            objectName: "scratchPadIndicator"
            visible: root.displaySettings.showIndicator && root.hasText
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 8
            anchors.verticalCenterOffset: 7
            width: 8
            height: 8
            radius: 4
            color: ShellTheme.primary
            border.width: 1
            border.color: ShellTheme.card
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.text
    }
}
