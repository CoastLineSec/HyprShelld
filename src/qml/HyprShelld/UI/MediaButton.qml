pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root
    property var media: null
    property var displaySettings: ({})
    property string edge: "top"
    property bool selected: false
    readonly property var player: media?.player ?? null
    readonly property bool shown: displaySettings.hideWhenInactive === false || !!media?.activeTrack
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool showText: !vertical && displaySettings.display !== "icon" && !!player && !media.stopped
    readonly property string title: player?.trackTitle || player?.identity || qsTr("Media Player")
    readonly property string artist: player?.trackArtist ?? ""
    readonly property string caption: displaySettings.display === "artist-title" && artist
        ? qsTr("%1 · %2").arg(artist).arg(title) : title
    readonly property bool showArt: shown && !!player && !media.stopped && displaySettings.showArtwork !== false
    readonly property string summary: !player ? qsTr("No media players available")
        : (player.identity || qsTr("Media Player")) + " · "
            + (media.stopped ? qsTr("Stopped") : player.isPlaying ? qsTr("Playing") : qsTr("Paused"))
            + (media.stopped ? "" : "\n" + title + (artist ? "\n" + artist : ""))

    objectName: "mediaButton"
    visible: shown
    padding: 0
    hoverEnabled: true
    implicitWidth: !shown ? 0 : showText ? Math.min(displaySettings.maxWidth ?? 220, 49 + Math.ceil(measure.advanceWidth)) : 40
    implicitHeight: shown ? 40 : 0
    text: qsTr("Media Player")
    Accessible.name: text
    Accessible.description: summary
    Accessible.ignored: !shown || !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    // A clipped label can initially have zero width after the widget was hidden.
    TextMetrics {
        id: measure
        font: label.font
        text: label.text
    }
    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: Math.min(parent.height, 34)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered) ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        MediaArtwork {
            id: artwork
            x: label.visible ? 6 : (parent.width - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(26, parent.height - 4, parent.width - 4))
            height: width
            source: root.showArt ? root.player.trackArtUrl || "" : ""
            sample: root.showArt && root.media.sampleArtwork === true
            paused: !!root.player && !root.media.stopped && !root.player.isPlaying
        }
        Text {
            id: label
            objectName: "mediaCaption"
            visible: root.showText && parent.width >= 64
            anchors.verticalCenter: parent.verticalCenter
            x: 39
            width: Math.max(0, parent.width - 49)
            text: root.showText ? root.caption : ""
            textFormat: Text.PlainText
            maximumLineCount: 1
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: 13
            color: ShellTheme.onSurface
            Accessible.ignored: true
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
