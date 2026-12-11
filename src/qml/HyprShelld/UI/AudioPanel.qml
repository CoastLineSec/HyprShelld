pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var audio
    readonly property bool adjustable: audio.available && !audio.outputPending
    readonly property int level: slider.pressed ? Math.round(slider.value) : audio.volume
    readonly property bool compact: height < 168
    readonly property int selectedIndex: audio.outputs.findIndex(row => row.token === audio.selectedOutput)
    readonly property bool showError: audio.outputError.length > 0

    objectName: "audioPanel"
    implicitWidth: FrameGeometry.audioPanelWidth
    implicitHeight: FrameGeometry.audioPanelHeight(audio.outputs.length, showError)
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
        text: qsTr("Volume")
        font.weight: Font.DemiBold
        visible: !root.compact
    }
    Caption {
        id: levelLabel
        objectName: "audioPercentage"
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

        objectName: "audioSlider"
        anchors.left: mute.right
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: mute.verticalCenter
        height: 40
        from: 0
        to: 100
        stepSize: 1
        snapMode: Slider.SnapAlways
        enabled: root.adjustable
        focus: true
        Accessible.name: qsTr("Output volume")
        KeyNavigation.tab: outputs
        KeyNavigation.down: outputs

        // Coalesce drag events, but always send the last position on release.
        // A hotplug or external default switch invalidates the ongoing drag.
        property string dragOutput: ""
        property int pendingLevel: -1
        function flush() {
            throttle.stop();
            if (pendingLevel >= 0 && enabled && dragOutput === root.audio.selectedOutput)
                root.audio.setVolume(pendingLevel);
            pendingLevel = -1;
        }
        onPressedChanged: {
            if (pressed)
                dragOutput = root.audio.selectedOutput;
            else
                flush();
        }
        onMoved: {
            if (!pressed) {
                root.audio.setVolume(Math.round(value));
            } else if (dragOutput === root.audio.selectedOutput) {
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
            value: Math.min(100, root.audio.volume)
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
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: mute.y + mute.height + 20
        height: 22
        text: root.audio.outputPending ? qsTr("Switching output…") : qsTr("Output device")
        font.pixelSize: 13
        font.weight: Font.Medium
        color: ShellTheme.onSurfaceMuted
    }
    ListView {
        id: outputs

        objectName: "audioOutputs"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.top: heading.bottom
        anchors.topMargin: 6
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.showError ? 52 : 10
        model: root.audio.outputs
        clip: true
        visible: count > 0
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
            objectName: "audioOutput-" + index
            width: outputs.width - (outputs.contentHeight > outputs.height ? 10 : 0)
            height: FrameGeometry.audioOutputRowHeight
            hoverEnabled: true
            enabled: !root.audio.outputPending
            focusPolicy: Qt.NoFocus
            text: modelData.label
            checked: modelData.token === root.audio.selectedOutput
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
                    root.audio.selectOutput(modelData.token);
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
        objectName: "audioEmpty"
        anchors.fill: outputs
        anchors.leftMargin: 8
        visible: outputs.count === 0
        text: qsTr("No outputs available")
    }
    Caption {
        objectName: "audioError"
        visible: root.showError
        anchors.left: parent.left
        anchors.leftMargin: 18
        anchors.right: retry.left
        anchors.rightMargin: 6
        anchors.verticalCenter: retry.verticalCenter
        maximumLineCount: 2
        wrapMode: Text.Wrap
        text: root.audio.outputError
        color: ShellTheme.error
        font.pixelSize: 12
    }
    ShellButton {
        id: retry
        objectName: "audioRetry"
        visible: root.showError
        enabled: !root.audio.outputPending
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        height: 32
        text: qsTr("Retry")
        onClicked: root.audio.refreshOutputs()
    }
}
