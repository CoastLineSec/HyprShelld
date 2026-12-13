pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root
    property string source: ""
    property bool sample: false
    property bool paused: false
    property bool tile: false
    readonly property bool hasArt: cover.ready || sample
    readonly property real side: Math.min(width, height)
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        visible: root.sample || (root.tile && !cover.ready)
        radius: Math.min(12, width * 0.22)
        color: ShellTheme.primaryContainer
        gradient: root.sample ? sampleGradient : null
        Gradient {
            id: sampleGradient
            GradientStop { position: 0; color: ShellTheme.primary }
            GradientStop { position: 1; color: ShellTheme.secondary }
        }
        Rectangle {
            visible: root.sample
            anchors.centerIn: parent
            width: parent.width * 0.68
            height: width
            radius: width / 2
            color: ShellTheme.primaryForeground
            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.36
                height: width
                radius: width / 2
                color: ShellTheme.primary
            }
        }
    }
    MediaCover {
        id: cover
        objectName: "mediaCover"
        anchors.fill: parent
        source: root.source
        visible: ready
    }
    MediaGlyph {
        anchors.centerIn: parent
        visible: !root.hasArt
        scale: Math.min(root.side * 0.86, 34) / 24
        ink: root.tile ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
    }
    Rectangle {
        visible: root.paused
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: Math.min(14, root.side * 0.56)
        height: width
        radius: width / 2
        color: ShellTheme.primary
        MediaGlyph {
            anchors.centerIn: parent
            symbol: "pause"
            ink: ShellTheme.primaryForeground
            scale: parent.width / 27
        }
    }
}
