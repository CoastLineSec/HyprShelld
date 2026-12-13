pragma ComponentBehavior: Bound

import HyprShelld.UI

MediaButton {
    // Both Settings previews use a local example without inspecting active players.
    enabled: false
    media: ({
        activeTrack: true,
        stopped: false,
        sampleArtwork: true,
        player: {
            identity: qsTr("Music"),
            trackTitle: qsTr("The Last Ferry"),
            trackArtist: qsTr("Harbor Lights"),
            trackAlbum: qsTr("Quiet Hours"),
            trackArtUrl: "",
            isPlaying: true
        }
    })
}
