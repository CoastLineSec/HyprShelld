pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var audio
    property bool microphone: false
    property Component playbackContent
    property bool applicationsPage: false
    onEnabledChanged: { if (!enabled) applicationsPage = false; }
    readonly property bool adjustable: audio.available && !audio.devicePending
    readonly property int level: slider.pressed ? Math.round(slider.value) : audio.volume
    readonly property bool compact: height < 168
    readonly property int selectedIndex: audio.devices.findIndex(row => row.token === audio.selectedDevice)
    readonly property bool showError: audio.deviceError.length > 0

    objectName: root.microphone ? "microphonePanel" : "audioPanel"
    implicitWidth: FrameGeometry.audioPanelWidth
    implicitHeight: applicationsPage ? FrameGeometry.playbackPanelHeight : FrameGeometry.audioPanelHeight(audio.devices.length, showError)
    focus: true
    clip: true

    component Caption: Text {
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    Caption {
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.right: levelLabel.left
        anchors.rightMargin: 8
        y: 12
        height: 24
        text: root.microphone ? qsTr("Microphone gain") : qsTr("Volume")
        font.weight: Font.DemiBold
        visible: !root.compact
    }
    Caption {
        id: levelLabel
        objectName: root.microphone ? "microphonePercentage" : "audioPercentage"
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 12
        height: 24
        text: !root.audio.available ? "—" : root.audio.muted ? qsTr("Muted · %1%").arg(root.level)
            : qsTr("%1%").arg(root.level)
        font.features: ({"tnum": 1})
        font.weight: Font.DemiBold
        color: root.audio.muted ? ShellTheme.onSurfaceMuted
            : root.level > 100 ? ShellTheme.warning : ShellTheme.primary
        visible: !root.compact
    }

    AudioButton {
        id: mute
        audio: root.audio
        microphone: root.microphone
        muteControl: true
        enabled: root.adjustable
        x: 14
        y: root.compact ? 8 : 44
        width: 38
        height: 38
        onClicked: root.audio.toggleMute()
        KeyNavigation.tab: slider
    }
    ShellSlider {
        id: slider

        objectName: root.microphone ? "microphoneSlider" : "audioSlider"
        anchors.left: mute.right
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: mute.verticalCenter
        height: 40
        from: 0
        to: root.microphone ? 100 : (root.audio.maximumVolume ?? 100)
        stepSize: 1
        snapMode: Slider.SnapAlways
        enabled: root.adjustable
        focus: true
        Accessible.name: root.microphone ? qsTr("Microphone gain") : qsTr("Output volume")
        KeyNavigation.tab: pageSwitch.visible ? pageSwitch : outputs
        KeyNavigation.down: root.applicationsPage ? playback : outputs

        // Coalesce drag events, but always send the last position on release.
        // A hotplug or external default switch invalidates the ongoing drag.
        property string dragDevice: ""
        property int pendingLevel: -1
        function flush() {
            throttle.stop();
            if (pendingLevel >= 0 && enabled && dragDevice === root.audio.selectedDevice)
                root.audio.setVolume(pendingLevel);
            pendingLevel = -1;
        }
        onPressedChanged: {
            if (pressed)
                dragDevice = root.audio.selectedDevice;
            else
                flush();
        }
        onMoved: {
            if (!pressed) {
                root.audio.setVolume(Math.round(value));
            } else if (dragDevice === root.audio.selectedDevice) {
                pendingLevel = Math.round(value);
                if (!throttle.running)
                    throttle.start();
            }
        }
        Timer {
            id: throttle
            interval: 32
            onTriggered: slider.flush()
        }
        Binding {
            target: slider
            property: "value"
            value: Math.min(slider.to, root.audio.volume)
            when: !slider.pressed
            restoreMode: Binding.RestoreNone
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 18
        y: mute.y + mute.height + 12
        height: 1
        color: ShellTheme.outline
    }
    Caption {
        id: heading
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.right: pageSwitch.visible ? pageSwitch.left : parent.right
        anchors.rightMargin: pageSwitch.visible ? 6 : 18
        y: mute.y + mute.height + 20
        height: 22
        text: root.applicationsPage ? qsTr("Applications")
            : root.microphone ? (root.audio.devicePending ? qsTr("Switching input…") : qsTr("Input device"))
            : root.audio.devicePending ? qsTr("Switching output…") : qsTr("Output device")
        font.pixelSize: 13
        font.weight: Font.Medium
        color: ShellTheme.onSurfaceMuted
    }
    ShellButton {
        id: pageSwitch
        objectName: "audioPageSwitch"
        visible: !root.microphone && !!root.playbackContent
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: heading.verticalCenter
        height: 30
        text: root.applicationsPage ? qsTr("Outputs") : qsTr("Applications")
        Accessible.name: root.applicationsPage ? qsTr("Show output devices") : qsTr("Show application volume controls")
        onClicked: root.applicationsPage = !root.applicationsPage
        KeyNavigation.tab: root.applicationsPage ? playback : outputs
        KeyNavigation.down: root.applicationsPage ? playback : outputs
    }
    Loader {
        id: playback
        active: root.enabled && root.applicationsPage && !root.microphone
        visible: active
        focus: active
        sourceComponent: root.playbackContent
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 12
        anchors.top: heading.bottom
        anchors.bottom: parent.bottom
    }
    ListView {
        id: outputs

        objectName: root.microphone ? "microphoneInputs" : "audioOutputs"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.top: heading.bottom
        anchors.topMargin: 6
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.showError ? 52 : 10
        model: root.audio.devices
        clip: true
        visible: !root.applicationsPage && count > 0
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        keyNavigationWraps: true
        KeyNavigation.tab: mute
        KeyNavigation.backtab: slider
        readonly property AbstractButton currentButton: currentItem as AbstractButton
        Keys.onReturnPressed: currentButton?.click()
        Keys.onEnterPressed: currentButton?.click()
        Keys.onSpacePressed: currentButton?.click()
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        function followSelection() {
            currentIndex = Math.max(0, root.selectedIndex);
            positionViewAtIndex(currentIndex, ListView.Contain);
        }
        onModelChanged: Qt.callLater(followSelection)
        Connections {
            target: root
            function onSelectedIndexChanged() { Qt.callLater(outputs.followSelection); }
        }

        delegate: AbstractButton {
            id: row

            required property var modelData
            required property int index
            objectName: (root.microphone ? "microphoneInput-" : "audioOutput-") + index
            width: outputs.width - (outputs.contentHeight > outputs.height ? 10 : 0)
            height: FrameGeometry.audioOutputRowHeight
            hoverEnabled: true
            enabled: !root.audio.devicePending
            focusPolicy: Qt.NoFocus
            text: modelData.label
            checked: modelData.token === root.audio.selectedDevice
            checkable: false
            Accessible.role: Accessible.RadioButton
            Accessible.name: text
            Accessible.checkable: true
            Accessible.checked: checked
            leftPadding: 12
            rightPadding: 12
            onClicked: {
                outputs.currentIndex = index;
                if (!checked && enabled)
                    root.audio.selectDevice(modelData.token);
            }
            indicator: ChoiceIndicator {
                control: row
                radio: true
            }
            background: Rectangle {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: ControlMetrics.radius(height)
                color: row.down ? ShellTheme.surfacePressed : row.hovered ? ShellTheme.surfaceHover
                    : row.checked ? ShellTheme.primaryContainer : "transparent"
                border.width: outputs.activeFocus && row.ListView.isCurrentItem ? 1 : 0
                border.color: ShellTheme.primary
            }
            contentItem: Caption {
                leftPadding: row.mirrored ? 0 : 30
                rightPadding: row.mirrored ? 30 : 0
                text: row.text
                color: row.checked ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
                font.weight: row.checked ? Font.Medium : Font.Normal
            }
        }
    }
    Caption {
        objectName: root.microphone ? "microphoneEmpty" : "audioEmpty"
        anchors.fill: outputs
        anchors.leftMargin: 8
        visible: !root.applicationsPage && outputs.count === 0
        text: root.microphone ? qsTr("No microphones available") : qsTr("No outputs available")
    }
    Caption {
        objectName: root.microphone ? "microphoneError" : "audioError"
        visible: !root.applicationsPage && root.showError
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.right: retry.left
        anchors.rightMargin: 6
        anchors.verticalCenter: retry.verticalCenter
        maximumLineCount: 2
        wrapMode: Text.Wrap
        text: root.audio.deviceError
        color: ShellTheme.error
        font.pixelSize: 12
    }
    ShellButton {
        id: retry
        objectName: root.microphone ? "microphoneRetry" : "audioRetry"
        visible: !root.applicationsPage && root.showError
        enabled: !root.audio.devicePending
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        height: 32
        text: qsTr("Retry")
        onClicked: root.audio.refreshDevices()
    }
}
