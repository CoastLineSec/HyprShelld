pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    objectName: "mediaPanel"
    required property var media
    property bool showArtwork: true
    readonly property var player: media?.player ?? null
    readonly property bool track: !!player && !media.stopped
    readonly property bool controllable: !!player?.canControl
    readonly property bool playing: !!player?.isPlaying
    readonly property real duration: track && player.lengthSupported && Number.isFinite(player.length)
        ? Math.max(0, player.length) : 0
    readonly property bool timed: duration > 0 && !!player?.positionSupported
    readonly property bool seekable: timed && controllable && !!player.canSeek
    readonly property var choices: {
        const players = media?.players ?? [];
        const names = players.map(p => String(p.identity || p.dbusName).replace(/[<>\r\n]/g, " ").trim().slice(0, 100));
        return [{label: qsTr("Automatic"), source: null}].concat(players.map((p, i) => ({
            source: p,
            label: names.indexOf(names[i]) === names.lastIndexOf(names[i]) ? names[i]
                : qsTr("%1 (%2)").arg(names[i]).arg(i + 1)
        })));
    }

    function clock(seconds: real): string {
        const whole = Math.max(0, Math.floor(seconds));
        const minutes = Math.floor(whole / 60) % 60;
        const hours = Math.floor(whole / 3600);
        return (hours ? hours + ":" + String(minutes).padStart(2, "0") : String(minutes))
            + ":" + String(whole % 60).padStart(2, "0");
    }

    focus: true
    implicitWidth: 348
    implicitHeight: body.implicitHeight + 28

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        maximumLineCount: 1
        elide: Text.ElideRight
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
    }
    component Transport: ShellButton {
        id: button
        required property string symbol
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 94
        Layout.preferredHeight: 40
        Accessible.name: text
        contentItem: Item {
            MediaGlyph {
                anchors.centerIn: parent
                symbol: button.symbol
                scale: button.highlighted ? 0.94 : 0.82
                ink: !button.enabled ? ShellTheme.onSurfaceDisabled
                    : button.highlighted ? ShellTheme.primaryForeground : ShellTheme.onSurface
            }
        }
        ToolTip.text: text
        ToolTip.delay: 500
        ToolTip.visible: hovered && enabled
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: 14
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Caption {
                    text: !root.track ? qsTr("Media") : root.playing ? qsTr("Now playing") : qsTr("Paused")
                    Accessible.role: Accessible.Heading
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                ShellComboBox {
                    id: selector
                    objectName: "mediaPlayerSelector"
                    Layout.preferredWidth: Math.min(body.width * 0.55, 178)
                    Layout.minimumWidth: 0
                    visible: !!root.player
                    Accessible.name: qsTr("Media player")
                    model: root.choices
                    textRole: "label"
                    currentIndex: Math.max(0, root.choices.findIndex(entry => entry.source === root.media?.chosen))
                    onActivated: index => root.media?.select(root.choices[index]?.source ?? null)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                MediaArtwork {
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 72
                    source: root.track && root.showArtwork ? root.player.trackArtUrl || "" : ""
                    tile: true
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Caption {
                        objectName: "mediaTrackTitle"
                        text: !root.player ? qsTr("No player available") : !root.track ? qsTr("Playback stopped")
                            : root.player.trackTitle || qsTr("Unknown track")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    Caption {
                        text: !root.player ? qsTr("Start playback in a media app.")
                            : root.track ? root.player.trackArtist || "" : ""
                        visible: text.length > 0
                        color: ShellTheme.onSurface
                    }
                    Caption {
                        text: root.player ? [root.track ? root.player.trackAlbum : "", root.player.identity]
                            .filter(value => !!value).join(" · ") : ""
                        visible: text.length > 0
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.timed
                spacing: 5
                Caption {
                    Layout.fillWidth: false
                    text: root.clock(seek.pressed ? seek.position * seek.to : seek.value)
                    font.pixelSize: 12
                    font.features: ({"tnum": 1})
                }
                ShellSlider {
                    id: seek
                    objectName: "mediaSeek"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Accessible.name: qsTr("Playback position")
                    enabled: root.seekable
                    from: 0
                    to: root.timed ? root.duration : 1
                    stepSize: Math.min(5, to / 50)
                    live: false
                    property var dragPlayer: null
                    property var dragTrack: null
                    property bool movedDuringPress: false
                    function sync() {
                        const seconds = root.timed ? root.player.position : 0;
                        value = Number.isFinite(seconds) ? Math.min(to, Math.max(0, seconds)) : 0;
                    }
                    // A release from the old player or track must never seek its replacement.
                    onMoved: if (pressed) movedDuringPress = true
                    onPressedChanged: {
                        if (pressed) {
                            dragPlayer = root.player;
                            dragTrack = root.player?.uniqueId;
                            movedDuringPress = false;
                            return;
                        }
                        if (movedDuringPress && enabled && root.visible && dragPlayer === root.player
                                && dragTrack === root.player?.uniqueId) {
                            root.player.position = Math.min(value, Math.max(0, to - 0.001));
                        } else {
                            sync();
                        }
                        dragPlayer = null;
                    }
                    Timer {
                        running: root.visible && root.enabled && root.timed && root.playing && !seek.pressed
                        interval: 500
                        repeat: true
                        triggeredOnStart: true
                        onTriggered: seek.sync()
                    }
                    Connections {
                        target: root.player
                        function onPositionChanged() { if (!seek.pressed) seek.sync(); }
                        function onUniqueIdChanged() { seek.sync(); }
                    }
                    Connections {
                        target: root
                        function onPlayerChanged() { seek.sync(); }
                        function onTimedChanged() { seek.sync(); }
                    }
                    Component.onCompleted: sync()
                }
                Caption {
                    Layout.fillWidth: false
                    text: root.clock(root.duration)
                    font.pixelSize: 12
                    font.features: ({"tnum": 1})
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: !!root.player
                Transport {
                    objectName: "mediaPrevious"
                    text: qsTr("Previous track")
                    symbol: "previous"
                    enabled: root.controllable && !!root.player.canGoPrevious
                    onClicked: root.player.previous()
                }
                Transport {
                    objectName: "mediaPlayPause"
                    text: root.playing ? qsTr("Pause") : qsTr("Play")
                    symbol: root.playing ? "pause" : "play"
                    enabled: root.controllable && (root.playing ? !!root.player.canPause : !!root.player.canPlay)
                    highlighted: enabled
                    focus: true
                    onClicked: root.playing ? root.player.pause() : root.player.play()
                }
                Transport {
                    objectName: "mediaNext"
                    text: qsTr("Next track")
                    symbol: "next"
                    enabled: root.controllable && !!root.player.canGoNext
                    onClicked: root.player.next()
                }
            }
        }
    }
}
