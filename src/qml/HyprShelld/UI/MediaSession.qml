pragma ComponentBehavior: Bound

import QtQuick

// A single live selection follows the player across all bars. Keep the
// session bus dependency in bard so Settings can use an offline sample.
QtObject {
    id: root

    required property var sources
    required property int pausedState
    readonly property var players: {
        const all = Array.from(sources ?? []).filter(p => p && p.dbusName);
        const direct = all.filter(p => p.dbusName !== "org.mpris.MediaPlayer2.playerctld");
        return (direct.length ? direct : all).sort((a, b) => a.dbusName.localeCompare(b.dbusName));
    }
    property var chosen: null
    onPlayersChanged: if (chosen && !players.includes(chosen)) chosen = null
    readonly property var automatic: players.find(p => p.isPlaying && p.canControl)
        ?? players.find(p => p.isPlaying)
        ?? players.find(p => p.playbackState === pausedState)
        ?? players[0] ?? null
    readonly property var player: chosen && players.includes(chosen) ? chosen : automatic
    readonly property bool activeTrack: !!automatic && (automatic.isPlaying || automatic.playbackState === pausedState)
    readonly property bool stopped: !player || (!player.isPlaying && player.playbackState !== pausedState)

    function select(source) {
        chosen = players.includes(source) ? source : null;
    }
}
