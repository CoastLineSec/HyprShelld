pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import HyprShelld.Client
import "WallpaperTransitionRouting.js" as Routing

Scope {
    id: root
    property var targetScreen: null
    property string routedToken: ""
    readonly property var request: presentationClient.request
    readonly property bool motionEnabled: CompositorClient.appearanceProjectionAvailable
        && CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    readonly property var matchingScreens: Quickshell.screens.filter(screen => screen.name === root.request.output)

    function reconcile() {
        const route = Routing.next(routedToken, targetScreen, request.token, matchingScreens, motionEnabled);
        if (route.action === "clear") { targetScreen = null; routedToken = ""; return; }
        if (route.action === "replace") {
            // A superseding request on the same screen is still a new pair.
            // Unload the old surface before preparing/mapping the new token.
            targetScreen = null;
            routedToken = route.token;
            Qt.callLater(reconcile);
            return;
        }
        if (route.action === "fail") {
            presentationClient.fail(request.token, route.reason === "motion"
                ? qsTr("Animations are disabled or their preference is unavailable. Using a static change.")
                : qsTr("The wallpaper display is unavailable or changed."));
            return;
        }
        if (route.action === "prepare") {
            targetScreen = route.screen;
            presentationClient.prepareImages(request.token, request.width, request.height, request.scale);
        }
    }
    onMatchingScreensChanged: Qt.callLater(reconcile)
    WallpaperPresentationClient {
        id: presentationClient
        onRequestChanged: Qt.callLater(root.reconcile)
        Component.onCompleted: start()
    }
    LazyLoader {
        active: !!root.targetScreen && !!root.request.token && root.request.token === root.routedToken
        WallpaperTransitionSurface {
            screen: root.targetScreen
            presenter: presentationClient
            request: root.request
            motionEnabled: root.motionEnabled
            targetScreen: root.targetScreen
        }
    }
}
