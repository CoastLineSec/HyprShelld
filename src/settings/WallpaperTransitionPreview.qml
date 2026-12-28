pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root
    property string effect: "crossfade"
    property string direction: "left"
    property int durationMs: 500
    property bool motionEnabled: true
    property url lightSource: ""
    property url darkSource: ""
    property string fit: "cover"
    readonly property bool usesPair: !!lightSource.toString() && !!darkSource.toString()
        && lightSource.toString() !== darkSource.toString()
    readonly property string description: usesPair
        ? qsTr("Play the transition between your draft light and dark images. Your desktop stays unchanged.")
        : qsTr("Sample landscapes demonstrate this transition. Play does not save preferences or change your desktop.")
    property bool active: true
    property int sequence: 0
    property string pendingToken: ""
    property bool showingNight: false
    property bool nextNight: false
    property string errorMessage: ""
    readonly property bool ready: day.ready && night.ready && transition.currentReady
    readonly property bool playing: pendingToken.length > 0
    property alias presentation: transition
    objectName: "wallpaperTransitionPreview"
    implicitHeight: 190
    clip: true
    Accessible.role: Accessible.Graphic
    Accessible.name: usesPair ? qsTr("Draft wallpaper transition preview") : qsTr("Illustrative wallpaper transition preview")
    Accessible.description: description

    component Landscape: Canvas {
        id: scene
        required property bool dark
        property bool ready: false
        width: 640
        height: 360
        visible: false
        onPaint: {
            const context = getContext("2d");
            const sky = context.createLinearGradient(0, 0, 0, height);
            sky.addColorStop(0, dark ? "#111d3b" : "#548ea1");
            sky.addColorStop(1, dark ? "#636781" : "#edd5b6");
            context.fillStyle = sky;
            context.fillRect(0, 0, width, height);
            context.fillStyle = dark ? "#e4e4ee" : "#ffebbf";
            context.beginPath();
            context.arc(472, 83, dark ? 22 : 29, 0, 2 * Math.PI);
            context.fill();
            if (dark) {
                for (const star of [[48, 38], [133, 82], [272, 46], [384, 102], [563, 47]])
                    context.fillRect(star[0], star[1], 2, 2);
            }
            context.fillStyle = dark ? "#384765" : "#5f939d";
            context.beginPath();
            context.moveTo(0, 273);
            context.lineTo(185, 123);
            context.lineTo(421, 360);
            context.lineTo(0, 360);
            context.fill();
            context.fillStyle = dark ? "#283650" : "#366f80";
            context.beginPath();
            context.moveTo(150, 360);
            context.lineTo(403, 158);
            context.lineTo(640, 300);
            context.lineTo(640, 360);
            context.fill();
            context.fillStyle = dark ? "#16253a" : "#1f4f63";
            context.beginPath();
            context.moveTo(0, 319);
            context.quadraticCurveTo(245, 253, 640, 322);
            context.lineTo(640, 360);
            context.lineTo(0, 360);
            context.fill();
            ready = true;
        }
        onReadyChanged: Qt.callLater(root.initialize)
    }

    Landscape { id: day; dark: false }
    Landscape { id: night; dark: true }

    WallpaperTransition {
        id: transition
        anchors.fill: parent
        effect: root.effect
        direction: root.direction
        motionEnabled: root.motionEnabled
        onPrepared: token => {
            if (token === root.pendingToken && root.active)
                begin(token, root.durationMs, root.motionEnabled);
        }
        onFinished: token => {
            if (token !== root.pendingToken)
                return;
            finish(token);
            root.showingNight = root.nextNight;
            root.pendingToken = "";
        }
        onFailed: token => {
            if (token === root.pendingToken) {
                root.pendingToken = "";
                root.errorMessage = qsTr("The preview could not be prepared. Try Play preview again.");
            }
        }
    }

    function initialize() {
        if (!active || (!usesPair && !(day.ready && night.ready)))
            return;
        stop();
        showingNight = false;
        transition.present(usesPair ? lightSource : day.toDataURL("image/png"), usesPair ? fit : "cover");
    }
    function play() {
        if (!active || !ready || playing)
            return;
        errorMessage = "";
        nextNight = !showingNight;
        pendingToken = "preview-" + (++sequence);
        const image = usesPair ? nextNight ? darkSource : lightSource
            : (nextNight ? night : day).toDataURL("image/png");
        transition.prepare(pendingToken, image, usesPair ? fit : "cover");
    }
    function stop() {
        if (pendingToken.length > 0)
            transition.cancel(pendingToken);
        pendingToken = "";
    }
    onActiveChanged: active ? Qt.callLater(initialize) : stop()
    onLightSourceChanged: Qt.callLater(initialize)
    onDarkSourceChanged: Qt.callLater(initialize)
    onFitChanged: Qt.callLater(initialize)
    onEffectChanged: stop()
    onDirectionChanged: stop()
    onDurationMsChanged: stop()
    Component.onCompleted: {
        day.requestPaint();
        night.requestPaint();
    }
}
