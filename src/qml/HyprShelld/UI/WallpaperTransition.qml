pragma ComponentBehavior: Bound

import QtQuick

// Receives bounded presentation textures; wallpaper selection and native apply
// belong to the caller. Completion is an animation endpoint, not a frame receipt.
Item {
    id: root

    property string effect: "crossfade"
    property string direction: "left"
    readonly property bool maskEffectsSupported: GraphicsInfo.api !== GraphicsInfo.Software
        && GraphicsInfo.api !== GraphicsInfo.Unknown
    readonly property bool effectSupported: (effect !== "wipe" && effect !== "circle") || maskEffectsSupported
    property string activeEffect: "crossfade"
    property string activeDirection: "left"
    property bool animationAllowed: true
    property string requestToken: ""
    property string phase: "idle"
    property real progress: 0
    property int currentIndex: 0
    property bool pending: false
    property bool startRequested: false
    property bool motionEnabled: true
    property int durationMs: 500
    property real decodeWidth: width
    property real decodeHeight: height
    property real rasterScale: 1
    property bool changing: false
    property bool preparedEmitted: false
    readonly property var currentPlane: currentIndex === 0 ? first : second
    readonly property var nextPlane: currentIndex === 0 ? second : first
    readonly property url currentSource: currentPlane.imageSource
    readonly property string currentFit: currentPlane.fit
    readonly property bool currentReady: currentPlane.imageStatus === Image.Ready
    readonly property bool nextReady: pending && nextPlane.imageStatus === Image.Ready
    readonly property bool running: fade.running

    signal prepared(string token)
    signal started(string token)
    signal finished(string token)
    signal failed(string token)
    signal cancelled(string token)

    clip: true
    onMotionEnabledChanged: {
        if (!motionEnabled && pending && startRequested && nextReady)
            finish(requestToken);
    }

    function validFit(fit) {
        return fit === "cover" || fit === "contain" || fit === "tile";
    }
    function validEffect(value) {
        return ["none", "crossfade", "slide", "wipe", "zoom", "circle"].indexOf(value) >= 0;
    }
    function validDirection(value) {
        return ["left", "right", "up", "down"].indexOf(value) >= 0;
    }
    function present(source, fit = "cover") {
        if (!source || !validFit(fit))
            return false;
        if (pending)
            cancel(requestToken);
        changing = true;
        currentPlane.fit = fit;
        currentPlane.imageSource = source;
        nextPlane.imageSource = "";
        requestToken = "";
        phase = "idle";
        progress = 0;
        changing = false;
        return true;
    }
    function prepare(token, source, fit = "cover") {
        if (!token || token === requestToken || !source || !validFit(fit)
                || !validEffect(effect) || !validDirection(direction))
            return false;
        if (pending)
            cancel(requestToken);
        changing = true;
        requestToken = token;
        startRequested = false;
        activeEffect = effect;
        activeDirection = direction;
        preparedEmitted = false;
        progress = 0;
        phase = "loading";
        pending = true;
        nextPlane.fit = fit;
        nextPlane.imageSource = source;
        changing = false;
        checkReadiness();
        return true;
    }
    function begin(token, duration = 500, animate = true) {
        if (!pending || token !== requestToken || startRequested || !isFinite(duration) || duration < 0 || duration > 2000)
            return false;
        durationMs = Math.round(duration);
        animationAllowed = animate;
        startRequested = true;
        checkReadiness();
        return true;
    }
    function checkReadiness() {
        if (changing || !pending)
            return;
        if (nextPlane.imageStatus === Image.Error) {
            const token = requestToken;
            clearPending("error");
            failed(token);
            return;
        }
        if (!nextReady)
            return;
        if (!preparedEmitted) {
            preparedEmitted = true;
            phase = "ready";
            const token = requestToken;
            prepared(token);
            if (!pending || token !== requestToken)
                return;
        }
        if (phase === "running") {
            // A geometry-triggered re-decode can still be Loading when the
            // animation reaches its endpoint. Retry that endpoint once the
            // retained target is Ready; never restart or re-emit started.
            if (!running && progress >= 1)
                finish(requestToken);
            return;
        }
        if (!startRequested || running || currentPlane.imageStatus === Image.Loading)
            return;
        const token = requestToken;
        phase = "running";
        started(token);
        if (!pending || token !== requestToken)
            return;
        if (!motionEnabled || !animationAllowed || activeEffect === "none"
                || ((activeEffect === "wipe" || activeEffect === "circle") && !maskEffectsSupported)
                || durationMs === 0 || !currentReady) {
            finish(token);
            return;
        }
        fade.token = token;
        fade.start();
    }
    function finish(token) {
        if (!pending || token !== requestToken || !nextReady)
            return false;
        changing = true;
        fade.stop();
        progress = 1;
        currentIndex = 1 - currentIndex;
        pending = false;
        startRequested = false;
        // Retain the already decoded target plane. Never clear/reload it at
        // the endpoint before the external owner removes this presentation.
        nextPlane.imageSource = "";
        phase = "complete";
        changing = false;
        finished(token);
        return true;
    }
    function clearPending(nextPhase) {
        changing = true;
        fade.stop();
        pending = false;
        startRequested = false;
        progress = 0;
        nextPlane.imageSource = "";
        phase = nextPhase;
        changing = false;
    }
    function cancel(token) {
        if (!pending || token !== requestToken)
            return false;
        clearPending("cancelled");
        cancelled(token);
        return true;
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }
    component ImagePlane: Rectangle {
        id: plane
        required property int index
        property url imageSource
        property string fit: "cover"
        readonly property int imageStatus: image.status
        readonly property real paintedWidth: image.paintedWidth
        readonly property real paintedHeight: image.paintedHeight
        readonly property bool incoming: index !== root.currentIndex
        readonly property real travelX: root.activeDirection === "left" ? -1 : root.activeDirection === "right" ? 1 : 0
        readonly property real travelY: root.activeDirection === "up" ? -1 : root.activeDirection === "down" ? 1 : 0
        width: root.width
        height: root.height
        x: root.pending && root.activeEffect === "slide"
            ? travelX * width * (incoming ? root.progress - 1 : root.progress) : 0
        y: root.pending && root.activeEffect === "slide"
            ? travelY * height * (incoming ? root.progress - 1 : root.progress) : 0
        scale: root.pending && root.activeEffect === "zoom" && incoming ? 1.06 - 0.06 * root.progress : 1
        color: "black"
        visible: index === root.currentIndex || root.pending
        z: index === root.currentIndex ? 0 : 1
        opacity: !incoming || !root.pending ? 1
            : root.activeEffect === "none"
                || ((root.activeEffect === "wipe" || root.activeEffect === "circle") && !root.maskEffectsSupported) ? 0
            : (root.activeEffect === "crossfade" || root.activeEffect === "zoom") ? root.progress : 1
        // Group the image and its black letterbox backing before applying
        // opacity; per-primitive opacity otherwise introduces a dark dip.
        layer.enabled: incoming && root.pending && root.activeEffect !== "none" && root.activeEffect !== "slide"
        layer.textureSize: Qt.size(Math.min(4096, Math.max(1, Math.ceil(root.width * root.rasterScale))), Math.min(4096, Math.max(1, Math.ceil(root.height * root.rasterScale))))
        layer.effect: root.maskEffectsSupported && root.pending
            && (root.activeEffect === "wipe" || root.activeEffect === "circle") ? revealEffect : null
        Image {
            id: image
            readonly property real ratio: implicitHeight > 0 ? implicitWidth / implicitHeight : 1
            readonly property real containedWidth: plane.width / plane.height > ratio
                ? plane.height * ratio : plane.width
            readonly property real containedHeight: plane.width / plane.height > ratio
                ? plane.height : plane.width / ratio
            // Match Hyprpaper's physical edge rounding, including the retained
            // fractional origin when computing right and bottom edges.
            x: plane.fit === "contain"
                ? Math.round((plane.width - containedWidth) * root.rasterScale / 2) / root.rasterScale : 0
            y: plane.fit === "contain"
                ? Math.round((plane.height - containedHeight) * root.rasterScale / 2) / root.rasterScale : 0
            width: plane.fit === "contain"
                ? Math.round(((plane.width - containedWidth) / 2 + containedWidth) * root.rasterScale) / root.rasterScale - x : plane.width
            height: plane.fit === "contain"
                ? Math.round(((plane.height - containedHeight) / 2 + containedHeight) * root.rasterScale) / root.rasterScale - y : plane.height
            source: plane.imageSource
            fillMode: plane.fit === "contain" ? Image.Stretch : plane.fit === "tile" ? Image.Tile : Image.PreserveAspectCrop
            asynchronous: true
            retainWhileLoading: true
            cache: false
            sourceSize.width: plane.fit === "tile" ? 0 : Math.min(4096, Math.max(1, Math.ceil(root.decodeWidth)))
            sourceSize.height: plane.fit === "tile" ? 0 : Math.min(4096, Math.max(1, Math.ceil(root.decodeHeight)))
            onStatusChanged: Qt.callLater(root.checkReadiness)
        }
    }
    Component {
        id: revealEffect
        ShaderEffect {
            property variant source
            property real revealProgress: root.progress
            property real circleReveal: root.activeEffect === "circle" ? 1 : 0
            property real directionCode: root.activeDirection === "right" ? 1
                : root.activeDirection === "up" ? 2 : root.activeDirection === "down" ? 3 : 0
            property vector2d viewport: Qt.vector2d(root.width, root.height)
            fragmentShader: "qrc:/qt/qml/HyprShelld/UI/shaders/wallpaper-reveal.frag.qsb"
        }
    }
    ImagePlane {
        id: first
        index: 0
    }
    ImagePlane {
        id: second
        index: 1
    }
    NumberAnimation {
        id: fade
        objectName: "wallpaperTransitionAnimation"
        property string token: ""
        target: root
        property: "progress"
        from: 0
        to: 1
        duration: root.durationMs
        easing.type: Easing.InOutCubic
        onFinished: root.finish(token)
    }
}
