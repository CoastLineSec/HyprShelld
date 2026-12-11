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
        BarWidgetFace {
            id: face

            readonly property bool valueFirst: root.showsLevel && root.displaySettings.order === "value-first"
            readonly property bool emphasizeIcon: root.showsLevel && root.displaySettings.emphasis === "icon"
            readonly property bool emphasizeValue: root.showsLevel && root.displaySettings.emphasis === "value"
            readonly property real iconSize: !root.showsLevel ? (root.muteControl ? 21.6 : 19.2)
                : emphasizeIcon ? 21 : emphasizeValue ? 14 : 17
            readonly property int gap: column ? 1 : 4
            // Reserve room for typical levels so a wheel step does not move the button.
            readonly property real labelWidth: Math.ceil(Math.max(reference.advanceWidth, measured.advanceWidth))
            readonly property bool column: root.showsLevel && (root.displaySettings.layout === "stacked"
                || (root.vertical && root.width < iconSize + labelWidth + 8))
            readonly property bool splitUnit: root.vertical && column && root.available
                && (root.usesDecibels ? labelWidth > root.width - 2
                    : measured.advanceWidth * value.minimumPixelSize / value.font.pixelSize > root.width - 2)
            stackAlignment: column ? (root.displaySettings.stackAlignment ?? "center") : "center"
            horizontalInset: root.vertical ? 1 : 6
            width: !root.showsLevel ? iconSize : column ? Math.max(iconSize, value.width) : iconSize + gap + value.width
            height: !root.showsLevel ? iconSize : column ? iconSize + gap + value.implicitHeight : Math.max(iconSize, value.implicitHeight)
            scale: !root.vertical && height > 0 ? Math.min(1, root.height / height) : 1

            TextMetrics {
                id: reference
                font: value.font
                text: root.showsLevel && root.displaySettings.unit === "decibels" ? qsTr("−99.9 dB") : qsTr("100%")
            }
            TextMetrics {
                id: measured
                font: value.font
                text: root.levelText
            }
            Item {
                objectName: "audioFaceIcon"
                width: face.iconSize
                height: width
                x: face.column ? face.rowX(width) : face.valueFirst ? face.width - width : 0
                y: face.column ? (face.valueFirst ? face.height - height : 0) : (face.height - height) / 2

                MicrophoneIcon {
                    visible: root.microphone
                    anchors.centerIn: parent
                    scale: face.iconSize / 24
                    muted: root.muted
                    ink: !root.available ? ShellTheme.onSurfaceDisabled : root.muted ? ShellTheme.warning
                        : root.muteControl || root.selected ? ShellTheme.primary : ShellTheme.onSurface
                }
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
            }
            Text {
                id: value
                objectName: "audioFaceValue"
                visible: root.showsLevel
                width: root.vertical ? Math.max(1, Math.min(face.labelWidth, root.width - 2)) : face.labelWidth
                x: face.column ? face.rowX(width) : face.valueFirst ? 0 : face.width - width
                y: face.column ? (face.valueFirst ? 0 : face.height - height) : (face.height - height) / 2
                text: face.splitUnit ? root.numberText + "\n" + root.unitText : root.levelText
                textFormat: Text.PlainText
                font.family: ShellTheme.fontFamily
                font.pixelSize: face.emphasizeValue ? 16 : face.emphasizeIcon ? 11 : 14
                font.weight: face.emphasizeValue ? Font.DemiBold : Font.Medium
                font.features: ({"tnum": 1})
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 7
                horizontalAlignment: face.textAlignment
                verticalAlignment: Text.AlignVCenter
                color: !root.available ? ShellTheme.onSurfaceDisabled
                    : root.muted ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
                Accessible.ignored: true
            }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.muteControl && !root.selected && !root.down
        text: root.status
    }
}
