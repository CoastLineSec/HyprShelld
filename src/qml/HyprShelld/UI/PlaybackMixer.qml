pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var client
    readonly property bool showError: client.error.length > 0

    component Caption: Text {
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }

    ListView {
        id: list
        objectName: "playbackApps"
        anchors.fill: parent
        anchors.bottomMargin: root.showError ? 44 : 0
        model: root.client
        clip: true
        focus: true
        activeFocusOnTab: count > 0
        keyNavigationEnabled: true
        readonly property ApplicationRow selected: currentItem as ApplicationRow
        Keys.onReturnPressed: selected?.editVolume()
        Keys.onEnterPressed: selected?.editVolume()
        Keys.onSpacePressed: { if (selected) root.client.setMuted(selected.token, !selected.muted); }
        highlightMoveDuration: 0
        highlight: Rectangle {
            radius: ControlMetrics.radius(32)
            color: "transparent"
            border.width: list.activeFocus ? ControlMetrics.focusWidth : 0
            border.color: ControlMetrics.focusColor
        }
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ShellScrollBar { policy: ScrollBar.AsNeeded }

        delegate: ApplicationRow {}
        component ApplicationRow: Item {
            id: app
            required property int index
            required property string token
            required property string label
            required property int volume
            required property bool muted
            function editVolume() { gain.forceActiveFocus(Qt.TabFocusReason); }
            readonly property int level: gain.pressed ? Math.round(gain.value) : volume
            width: list.width - (list.contentHeight > list.height ? 12 : 0)
            height: 66

            Caption {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.right: percent.left
                anchors.rightMargin: 8
                height: 23
                text: app.label
                font.weight: Font.Medium
            }
            Caption {
                id: percent
                anchors.right: parent.right
                anchors.rightMargin: 8
                height: 23
                text: app.muted ? qsTr("Muted · %1%").arg(app.level) : qsTr("%1%").arg(app.level)
                color: app.muted ? ShellTheme.onSurfaceMuted : ShellTheme.accentText
                font.features: ({"tnum": 1})
            }
            ShellButton {
                id: mute
                objectName: "playbackMute-" + app.token
                x: 2
                y: 24
                width: 36
                height: 32
                Accessible.name: app.muted ? qsTr("Unmute %1").arg(app.label) : qsTr("Mute %1").arg(app.label)
                Accessible.checkable: true
                Accessible.checked: app.muted
                onActiveFocusChanged: { if (activeFocus) list.currentIndex = app.index; }
                onClicked: root.client.setMuted(app.token, !app.muted)
                contentItem: Item {
                    SpeakerIcon {
                        anchors.centerIn: parent
                        scale: 0.76
                        volume: app.volume
                        muted: app.muted
                        ink: app.muted ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
                    }
                }
            }
            ShellSlider {
                id: gain
                objectName: "playbackVolume-" + app.token
                anchors.left: mute.right
                anchors.leftMargin: 6
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: mute.verticalCenter
                height: 36
                from: 0
                to: 100
                stepSize: 1
                snapMode: Slider.SnapAlways
                Accessible.name: qsTr("%1 volume").arg(app.label)
                onActiveFocusChanged: { if (activeFocus) list.currentIndex = app.index; }
                property int pending: -1
                function flush() {
                    throttle.stop();
                    if (pending >= 0 && enabled)
                        root.client.setVolume(app.token, pending);
                    pending = -1;
                }
                onMoved: {
                    pending = Math.round(value);
                    if (!pressed)
                        flush();
                    else if (!throttle.running)
                        throttle.start();
                }
                onPressedChanged: { if (!pressed) flush(); }
                Binding {
                    target: gain
                    property: "value"
                    value: Math.min(100, app.volume)
                    when: !gain.pressed
                    restoreMode: Binding.RestoreNone
                }
                Timer {
                    id: throttle
                    interval: 100
                    onTriggered: gain.flush()
                }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: ShellTheme.outline
            }
        }
    }
    Caption {
        anchors.fill: list
        anchors.margins: 8
        visible: !list.count && !root.showError
        text: root.client.loading ? qsTr("Loading applications…") : qsTr("No applications are playing audio.")
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
    }
    Caption {
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: retry.left
        anchors.rightMargin: 8
        anchors.verticalCenter: retry.verticalCenter
        visible: root.showError
        text: root.client.error
        color: ShellTheme.error
        wrapMode: Text.Wrap
        maximumLineCount: 2
    }
    ShellButton {
        id: retry
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 32
        visible: root.showError
        text: qsTr("Retry")
        onClicked: root.client.refresh()
    }
}
