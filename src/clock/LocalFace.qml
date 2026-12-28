pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Rectangle {
    id: dial
    required property date now
    readonly property color ink: ShellTheme.onSurface
    readonly property color secondInk: ShellTheme.appAccent("Clock")
    readonly property real scaleFactor: width / 276
    readonly property int minute: now.getMinutes()
    readonly property int second: now.getSeconds()

    height: width
    radius: width / 2
    border.color: ShellTheme.divider
    border.width: 1
    gradient: Gradient {
        GradientStop { position: 0; color: ShellTheme.isLight ? ShellTheme.canvas : ShellTheme.track }
        GradientStop { position: 1; color: ShellTheme.sidebar }
    }
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        anchors.margins: Math.round(4 * dial.scaleFactor)
        radius: width / 2
        border.color: ShellTheme.divider
        gradient: Gradient {
            GradientStop { position: 0; color: ShellTheme.isLight ? ShellTheme.canvas : ShellTheme.card }
            GradientStop { position: 1; color: ShellTheme.isLight ? ShellTheme.header : ShellTheme.sidebar }
        }
    }

    Repeater {
        model: 60
        delegate: Rectangle {
            id: tick
            required property int index
            readonly property bool major: index % 5 === 0
            width: Math.max(1, (major ? 3.2 : 1.2) * dial.scaleFactor)
            height: (major ? 14 : 6) * dial.scaleFactor
            radius: width / 2
            x: dial.radius - width / 2
            y: 12 * dial.scaleFactor
            color: major ? dial.ink : ShellTheme.onSurfaceMuted
            antialiasing: true
            transform: Rotation {
                origin.x: tick.width / 2
                origin.y: dial.radius - tick.y
                angle: tick.index * 6
            }
        }
    }

    Repeater {
        model: 12
        delegate: Label {
            required property int index
            readonly property real angle: index * Math.PI / 6
            text: index || 12
            x: dial.radius + Math.sin(angle) * dial.width * 0.345 - width / 2
            y: dial.radius - Math.cos(angle) * dial.width * 0.345 - height / 2
            font.pixelSize: Math.max(9, Math.round(19 * dial.scaleFactor))
            font.weight: Font.DemiBold
            color: dial.ink
        }
    }

    component Hand: Rectangle {
        anchors.bottom: parent.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        transformOrigin: Item.Bottom
        radius: width / 2
        antialiasing: true
        color: dial.ink
    }
    Hand {
        width: 8 * dial.scaleFactor
        height: dial.width * 0.25
        rotation: (dial.now.getHours() % 12) * 30 + dial.minute / 2
    }
    Hand {
        width: 6 * dial.scaleFactor
        height: dial.width * 0.375
        rotation: dial.minute * 6 + dial.second / 10
    }
    Hand {
        width: Math.max(1, 2 * dial.scaleFactor)
        height: dial.width * 0.41
        color: dial.secondInk
        rotation: dial.second * 6
        Rectangle {
            anchors.top: parent.bottom
            width: parent.width
            height: dial.width * 0.08
            color: parent.color
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 13 * dial.scaleFactor
        height: width
        radius: width / 2
        color: ShellTheme.canvas
        border.color: dial.secondInk
        border.width: Math.max(2, 4 * dial.scaleFactor)
    }
}
