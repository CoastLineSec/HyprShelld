pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    required property var audio
    property var displaySettings: ({})
    property string edge: "top"
    property bool selected: false
    property bool microphone: false
    property bool muteControl: false
    readonly property bool available: !!audio?.available
    readonly property bool adjustable: enabled && available && !audio.devicePending
    readonly property bool muted: !!audio?.muted
    readonly property int level: audio?.volume ?? 0
    readonly property bool vertical: edge === "left" || edge === "right"
    readonly property bool showsLevel: !muteControl && displaySettings.showLevel === true
    readonly property bool stackedReadout: face.column
    readonly property bool usesDecibels: showsLevel && displaySettings.unit === "decibels"
        && typeof audio?.decibels === "number" && (Number.isFinite(audio.decibels) || audio.decibels === -Infinity)
    readonly property string numberText: {
        if (!available)
            return "—";
        if (!usesDecibels)
            return Number(level).toLocaleString(Qt.locale(), "f", 0);
        if (audio.decibels === -Infinity)
            return "−∞";
        const rounded = Math.round(audio.decibels * 10) / 10;
        return (rounded > 0 ? "+" : "") + (rounded || 0).toLocaleString(Qt.locale(), "f", 1);
    }
    readonly property string unitText: usesDecibels ? qsTr("dB") : qsTr("%")
    readonly property string levelText: !available ? numberText
        : usesDecibels ? qsTr("%1 %2").arg(numberText).arg(unitText) : qsTr("%1%").arg(numberText)
    readonly property string status: microphone
        ? (!available ? (audio?.devices?.length ? qsTr("Choose a microphone") : qsTr("No microphone available"))
            : muted ? qsTr("Microphone muted · %1").arg(levelText)
            : qsTr("Microphone unmuted · %1").arg(levelText))
        : !available ? qsTr("No audio output")
        : muted ? qsTr("Muted · %1").arg(levelText) : qsTr("Volume %1").arg(levelText)

    objectName: microphone ? (muteControl ? "microphoneMute" : "microphoneButton") : muteControl ? "audioMute" : "audioButton"
    padding: 0
    implicitWidth: !showsLevel || vertical ? 40 : Math.max(40, Math.ceil(face.width) + 12)
    implicitHeight: !showsLevel || !vertical ? 40 : Math.max(40, Math.ceil(face.height) + 6)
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
        height: root.muteControl || root.showsLevel && (root.vertical || face.column) ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.hovered || root.selected ? ShellTheme.surfaceHover
            : root.muteControl ? ShellTheme.track : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        BarIconReadout {
            id: face
            prefix: "audio"
            settings: root.displaySettings
            vertical: root.vertical
            availableWidth: root.width
            availableHeight: root.height
            plainIconSize: root.muteControl ? 21.6 : 19.2
            valueText: root.showsLevel ? root.levelText : ""
            referenceText: root.displaySettings.unit === "decibels" ? qsTr("−99.9 dB") : qsTr("100%")
            narrowText: root.available ? root.numberText + "\n" + root.unitText : valueText
            preferLineBreaks: root.usesDecibels
            valueColor: !root.available ? ShellTheme.onSurfaceDisabled
                : root.muted ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
            icons: [
                MicrophoneIcon {
                    visible: root.microphone
                    anchors.centerIn: parent
                    scale: face.iconSize / 24
                    muted: root.muted
                    ink: !root.available ? ShellTheme.onSurfaceDisabled : root.muted ? ShellTheme.warning
                        : root.muteControl || root.selected ? ShellTheme.primary : ShellTheme.onSurface
                },
                SpeakerIcon {
                    visible: !root.microphone
                    anchors.centerIn: parent
                    scale: face.iconSize / 24
                    volume: root.level
                    muted: root.muted || !root.available
                    ink: !root.available ? ShellTheme.onSurfaceDisabled
                        : root.muted ? ShellTheme.onSurfaceMuted : root.level > 100 ? ShellTheme.warning
                        : root.muteControl || root.selected ? ShellTheme.primary : ShellTheme.onSurface
                }
            ]
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.muteControl && !root.selected && !root.down
        text: root.status
    }
}
