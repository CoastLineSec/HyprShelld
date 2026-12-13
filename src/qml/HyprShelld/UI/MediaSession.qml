pragma ComponentBehavior: Bound

import QtQuick

// A single live selection follows the player across all bars. Keep the
// session bus dependency in bard so Settings can use an offline sample.
QtObject {
    id: root

    property bool active: true
    required property var sources
    required property int pausedState
    readonly property var players: {
        if (!active) return [];
        const all = Array.from(sources ?? []).filter(p => p && p.dbusName);
        const direct = all.filter(p => p.dbusName !== "org.mpris.MediaPlayer2.playerctld");
        return (direct.length ? direct : all).sort((a, b) => a.dbusName.localeCompare(b.dbusName));
    }
    property var chosen: null
    // Resume the player we just paused when several applications are paused.
    property var resumeTarget: null
    onPlayersChanged: {
        if (chosen && !players.includes(chosen)) chosen = null;
        if (resumeTarget && !players.includes(resumeTarget)) resumeTarget = null;
    }
    readonly property var automatic: players.find(p => p.isPlaying && p.canControl)
        ?? players.find(p => p.isPlaying)
        ?? (resumeTarget?.playbackState === pausedState ? resumeTarget : null)
        ?? players.find(p => p.playbackState === pausedState)
        ?? resumeTarget ?? players[0] ?? null
    readonly property var player: chosen && players.includes(chosen) ? chosen : automatic
    readonly property bool activeTrack: !!automatic && (automatic.isPlaying || automatic.playbackState === pausedState)
    readonly property bool stopped: !player || (!player.isPlaying && player.playbackState !== pausedState)

    readonly property bool controllable: active && !!player?.canControl
    readonly property bool canPlay: controllable && !player.isPlaying && !!player.canPlay
    readonly property bool canPause: controllable && !!player.isPlaying && !!player.canPause
    readonly property bool canPrevious: controllable && !!player.canGoPrevious
    readonly property bool canNext: controllable && !!player.canGoNext

    function play() {
        if (canPlay) player.play();
    }

    function pause() {
        if (!canPause) return;
        resumeTarget = player;
        player.pause();
    }

    function togglePlaying() {
        if (player?.isPlaying) pause();
        else play();
    }

    function previous() {
        if (canPrevious) player.previous();
    }

    function next() {
        if (canNext) player.next();
    }

    function stop() {
        if (!controllable || stopped) return;
        const target = player;
        resumeTarget = target;
        target.stop();
    }

    function select(source) {
        chosen = players.includes(source) ? source : null;
    }
}
