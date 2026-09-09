pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: surface
    required property var presenter
    required property var request
    required property var targetScreen
    property bool motionEnabled: true
    property bool oldImageReady: false
    property string loadedToken: ""
    property string surfaceToken: ""
    property var initialRequest: ({})
    readonly property real preparedWidth: targetScreen ? targetScreen.width : 0
    readonly property real preparedHeight: targetScreen ? targetScreen.height : 0
    property real initialWidth: 0
    property real initialHeight: 0
    property real initialScale: 0
    visible: false
    aboveWindows: false
    focusable: false
    exclusionMode: ExclusionMode.Ignore
    color: "black"
    surfaceFormat.opaque: true
    WlrLayershell.layer: WlrLayer.Bottom
    WlrLayershell.namespace: "hyprshelld:wallpaper-transition"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    anchors { top: true; bottom: true; left: true; right: true }
    mask: Region {}

    function fail(message) { if (surfaceToken) presenter.fail(surfaceToken, message); }
    function loadImages() {
        if (!surfaceToken || request.token !== surfaceToken || loadedToken === surfaceToken || !presenter.oldImage.toString() || !presenter.newImage.toString()) return;
        loadedToken = surfaceToken;
        transition.present(presenter.oldImage, "cover");
        transition.prepare(surfaceToken, presenter.newImage, "cover");
        Qt.callLater(reconcileVisibility);
    }
    function reconcileVisibility() {
        if (transition.currentReady && transition.nextReady) oldImageReady = true;
        const desired = !!surfaceToken && request.token === surfaceToken && oldImageReady && screen === targetScreen;
        if (visible !== desired) visible = desired;
    }
    function checkGeometry() {
        if (initialWidth && (preparedWidth !== initialWidth || preparedHeight !== initialHeight
            || !targetScreen || Math.abs(preparedWidth * initialScale - initialRequest.width) > 1
            || Math.abs(preparedHeight * initialScale - initialRequest.height) > 1))
            fail(qsTr("The wallpaper display geometry changed. Using the static renderer."));
    }
    onPreparedWidthChanged: Qt.callLater(checkGeometry)
    onPreparedHeightChanged: Qt.callLater(checkGeometry)
    onScreenChanged: Qt.callLater(reconcileVisibility)
    onResourcesLost: fail(qsTr("The transition surface was lost."))
    onClosed: fail(qsTr("The transition surface closed."))
    Component.onCompleted: {
        surfaceToken = request.token || "";
        initialRequest = Object.assign({}, request);
        initialWidth = preparedWidth; initialHeight = preparedHeight;
        initialScale = initialRequest.scale || 1;
        checkGeometry();
        loadImages();
    }
    Connections {
        target: surface.presenter
        function onImagesChanged() { surface.loadImages(); }
        function onBeginRequested(token) {
            if (token !== surface.loadedToken) return;
            if (!transition.effectSupported) {
                surface.fail(qsTr("This graphics backend cannot render the selected effect.")); return;
            }
            transition.begin(token, surface.initialRequest.durationMs, surface.motionEnabled);
        }
    }
    WallpaperTransition {
        id: transition
        anchors.fill: parent
        effect: surface.initialRequest.effect || "crossfade"
        direction: surface.initialRequest.direction || "left"
        motionEnabled: surface.motionEnabled
        decodeWidth: surface.initialRequest.width || 1
        decodeHeight: surface.initialRequest.height || 1
        rasterScale: surface.devicePixelRatio
        onCurrentReadyChanged: Qt.callLater(surface.reconcileVisibility)
        onNextReadyChanged: Qt.callLater(surface.reconcileVisibility)
        onFailed: token => surface.fail(qsTr("The prepared wallpaper texture could not be loaded."))
        onFinished: token => surface.presenter.completed(token)
    }
    Connections {
        target: transition.Window.window
        function onFrameSwapped() {
            // This acknowledges only our queued old-image frame, not native
            // hyprpaper presentation. The coordinator still owns native apply.
            if (surface.visible && Math.abs(surface.devicePixelRatio - surface.initialScale) > 0.001) {
                surface.fail(qsTr("The mapped display scale changed. Using the static renderer.")); return;
            }
            if (surface.visible && transition.currentReady && transition.nextReady)
                surface.presenter.prepared(surface.loadedToken);
        }
    }
}
