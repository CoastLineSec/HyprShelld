pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    required property var audio
    property string edge: "top"
    property bool selected: false
    property bool microphone: false
    property bool muteControl: false
    readonly property bool available: !!audio?.available
    readonly property bool adjustable: enabled && available && !audio.devicePending
    readonly property bool muted: !!audio?.muted
    readonly property int level: audio?.volume ?? 0
    readonly property string status: microphone
        ? (!available ? (audio?.devices?.length ? qsTr("Choose a microphone") : qsTr("No microphone available"))
            : muted ? qsTr("Microphone muted · %1%").arg(level)
            : qsTr("Microphone unmuted · %1%").arg(level))
        : !available ? qsTr("No audio output")
        : muted ? qsTr("Muted · %1%").arg(level) : qsTr("Volume %1%").arg(level)

    objectName: microphone ? (muteControl ? "microphoneMute" : "microphoneButton") : muteControl ? "audioMute" : "audioButton"
    implicitWidth: 40
    implicitHeight: 40
    hoverEnabled: true
    text: microphone ? (!muteControl ? qsTr("Microphone")
        : muted ? qsTr("Unmute microphone") : qsTr("Mute microphone"))
        : !muteControl ? qsTr("Audio") : muted ? qsTr("Unmute") : qsTr("Mute")
    Accessible.name: text
    Accessible.description: status
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: muteControl ? muted : selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    TapHandler {
        enabled: root.adjustable && !root.muteControl
        acceptedButtons: Qt.MiddleButton
        onTapped: root.audio.toggleMute()
    }
    WheelHandler {
        id: wheel
        enabled: root.adjustable
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        property real remainder: 0
        onActiveChanged: { if (!active) remainder = 0; }
        onWheel: event => {
            // On Wayland a physical wheel can report both pixels and angles.
            // Only phased finger gestures use the finer pixel scale.
            const finger = event.phase !== Qt.NoScrollPhase && event.pixelDelta.y !== 0;
            const delta = finger ? event.pixelDelta : event.angleDelta;
            if (!delta.y || Math.abs(delta.x) > Math.abs(delta.y) || (event.modifiers & Qt.ShiftModifier)) {
                event.accepted = false;
                return;
            }
            if (event.phase === Qt.ScrollBegin || remainder * delta.y < 0)
                remainder = 0;
            remainder += finger ? delta.y / 12 : delta.y / 120 * 5;
            const step = Math.trunc(remainder);
            if (step !== 0) {
                root.audio.adjustVolume(Math.max(-100, Math.min(100, step)));
                remainder -= step;
            }
            event.accepted = true;
        }
    }

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: root.muteControl ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.hovered || root.selected ? ShellTheme.surfaceHover
            : root.muteControl ? ShellTheme.track : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        MicrophoneIcon {
            visible: root.microphone
            anchors.centerIn: parent
            scale: root.muteControl ? 0.9 : 0.8
            muted: root.muted
            ink: !root.available ? ShellTheme.onSurfaceDisabled : root.muted ? ShellTheme.warning
                : root.muteControl || root.selected ? ShellTheme.primary : ShellTheme.onSurface
        }
        SpeakerIcon {
            visible: !root.microphone
            anchors.centerIn: parent
            scale: root.muteControl ? 0.9 : 0.8
            volume: root.level
            muted: root.muted || !root.available
            ink: !root.available ? ShellTheme.onSurfaceDisabled
                : root.muted ? ShellTheme.onSurfaceMuted
                : root.level > 100 ? ShellTheme.warning
                : root.muteControl || root.selected ? ShellTheme.primary : ShellTheme.onSurface
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.muteControl && !root.selected && !root.down
        text: root.status
    }
}
