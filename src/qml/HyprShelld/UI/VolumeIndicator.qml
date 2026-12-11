pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Rectangle {
    id: root

    required property var audio
    required property bool presentationAllowed
    property bool reducedMotion: false
    property int holdDuration: 3000
    readonly property bool allowed: presentationAllowed && !!audio?.available
    readonly property bool active: allowed && opacity > 0
    readonly property real volume: Math.max(0, audio?.volume ?? 0)
    readonly property bool muted: audio?.muted ?? false
    readonly property bool boosted: !muted && volume > 100
    readonly property color ink: muted ? ShellTheme.onSurfaceMuted
        : boosted ? ShellTheme.warning : ShellTheme.primary
    readonly property string levelText: muted ? qsTr("Muted") : qsTr("%1%").arg(String(volume))

    objectName: "volumeIndicator"
    implicitWidth: 312
    implicitHeight: 54
    color: ShellTheme.floating
    radius: ControlMetrics.fluid ? height / 2 : ControlMetrics.menuRadius
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
    border.width: 1
    opacity: 0
    visible: active
    clip: true
    Accessible.role: Accessible.StaticText
    Accessible.name: muted ? qsTr("Audio muted") : qsTr("Volume %1%").arg(String(volume))
    Accessible.ignored: !active

    function dismiss() {
        hold.stop();
        fade.stop();
        opacity = 0;
    }

    // A state snapshot, an unlock or a newly focused output is silent.
    // Only feedback for an observed change can start the display timer.
    Connections {
        target: root.audio
        function onFeedbackRequested() {
            if (!root.allowed)
                return;
            fade.stop();
            root.opacity = 1;
            hold.restart();
        }
        function onFeedbackCancelled() { root.dismiss(); }
    }
    onAllowedChanged: { if (!allowed) dismiss(); }
    onReducedMotionChanged: { if (reducedMotion && fade.running) dismiss(); }
    Timer {
        id: hold
        interval: root.holdDuration
        onTriggered: {
            if (root.reducedMotion)
                root.dismiss();
            else
                fade.start();
        }
    }
    NumberAnimation {
        id: fade
        target: root
        property: "opacity"
        to: 0
        duration: 150
        easing.type: Easing.OutQuad
    }

    Shape {
        id: speaker
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        height: 24
        ShapePath {
            fillColor: root.ink
            strokeWidth: -1
            PathSvg { path: "M2 9 Q2 8 3 8 H6 L11 4 Q12 3.3 12 4.8 V19.2 Q12 20.7 11 20 L6 16 H3 Q2 16 2 15 Z" }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: root.ink
            strokeWidth: 1.9
            capStyle: ShapePath.RoundCap
            PathSvg {
                path: root.muted ? "M16 9 L22 15 M22 9 L16 15"
                    : root.volume === 0 ? ""
                    : root.volume < 50 ? "M16 9 Q19 12 16 15"
                    : "M16 9 Q19 12 16 15 M19 5.5 Q25.5 12 19 18.5"
            }
        }
    }

    Text {
        id: level
        objectName: "volumeLevel"
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, Math.min(root.width - 70, Math.max(48, implicitWidth)))
        horizontalAlignment: Text.AlignRight
        text: root.levelText
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        font.weight: Font.DemiBold
        font.features: ({"tnum": 1})
        color: root.boosted ? ShellTheme.warning : ShellTheme.onSurface
        elide: Text.ElideRight
        Accessible.ignored: true
    }
    Rectangle {
        id: track
        objectName: "volumeTrack"
        x: speaker.x + speaker.width + 14
        width: Math.max(0, level.x - x - 12)
        anchors.verticalCenter: parent.verticalCenter
        height: ControlMetrics.railHeight + 2
        radius: ControlMetrics.radius(height)
        color: ShellTheme.track
        Rectangle {
            objectName: "volumeFill"
            width: track.width * Math.min(100, root.volume) / 100
            height: track.height
            radius: track.radius
            color: root.ink
            opacity: root.muted ? 0.55 : 1
            Behavior on width {
                enabled: root.active && !root.reducedMotion
                NumberAnimation { duration: 85; easing.type: Easing.OutQuad }
            }
        }
    }
}
