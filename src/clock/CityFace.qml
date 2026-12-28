pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Rectangle {
    id: face
    required property int minutes
    required property bool night
    implicitWidth: 86
    implicitHeight: implicitWidth
    color: night ? ShellTheme.well : ShellTheme.selection(ShellTheme.appAccent("Clock"))
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
    readonly property color ink: night ? ShellTheme.onSurface : ShellTheme.appAccent("Clock")
    radius: width / 2
    component Hand: Rectangle {
        anchors.bottom: parent.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        radius: width / 2
        transformOrigin: Item.Bottom
    }

    Repeater {
        model: 12
        Rectangle {
            id: tick
            required property int index
            x: face.radius - width / 2
            y: 6
            width: index % 3 === 0 ? 2 : 1
            height: index % 3 === 0 ? 7 : 4
            color: face.ink
            transform: Rotation {
                origin.x: tick.width / 2
                origin.y: face.radius - 6
                angle: tick.index * 30
            }
        }
    }
    Hand { color: face.ink; width: 4; height: 19; rotation: (face.minutes % 720) / 2 }
    Hand { color: face.ink; width: 2; height: 29; rotation: (face.minutes % 60) * 6 }
    Rectangle {
        anchors.centerIn: parent
        width: 6
        height: width
        radius: width / 2
        color: face.ink
    }
}
