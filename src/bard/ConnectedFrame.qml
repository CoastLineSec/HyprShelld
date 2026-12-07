pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

Scope {
    id: root

    required property BarSurface sourceBar
    required property bool notificationPresentationAllowed
    required property var notice
    readonly property int barHeight: sourceBar.implicitHeight
    required property int dockItemCount
    readonly property DockGeometry dockGeometry: DockGeometry {
        iconSize: ConfigClient.dockIconSize
        itemSpacing: ConfigClient.dockItemSpacing
    }
    readonly property int dockWidth: dockGeometry.visibleLength(dockItemCount, frame.width, railThickness)
    required property bool hasDock
    required property int railThickness
    required property int innerRadius
    readonly property int bottomInset: root.railThickness + (root.hasDock ? root.dockGeometry.bodySize : 0)

    // Each inner shoulder fills the part of a square outside a quarter circle.
    // Quickshell child regions use the same surface coordinates as their parent.
    component Fillet: Region {
        id: fillet

        required property int reach
        required property bool cutLeft
        width: reach
        height: reach
        Region {
            intersection: Intersection.Subtract
            shape: RegionShape.Ellipse
            x: fillet.cutLeft ? fillet.x - fillet.reach : fillet.x
            y: fillet.y
            width: 2 * fillet.reach
            height: 2 * fillet.reach
        }
    }

    PanelWindow { // qmllint disable uncreatable-type
        id: frame

        screen: root.sourceBar.modelData
        color: "transparent"
        surfaceFormat.opaque: false
        anchors { top: true; bottom: true; left: true; right: true }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "hyprshelld:frame"
        property bool acquiredCenterFocus: false
        readonly property bool needsCenterFocus: root.sourceBar.notificationsOpen && root.sourceBar.popoutOpen
        readonly property bool windowActive: outline.Window.active
        onNeedsCenterFocusChanged: acquiredCenterFocus = needsCenterFocus && windowActive
        onWindowActiveChanged: { if (needsCenterFocus && windowActive) acquiredCenterFocus = true; }
        WlrLayershell.keyboardFocus: !root.sourceBar.popoutActive ? WlrKeyboardFocus.None
            : needsCenterFocus && !acquiredCenterFocus ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.OnDemand
        readonly property BarWidgetPopout popout: popoutLoader.item as BarWidgetPopout
        // The lower banner stays pointer-transparent even while the two bodies are joined.
        mask: Region {
            id: hit
            readonly property var contour: outline.widgetContour
            x: contour.x
            y: contour.y
            width: contour.width
            height: contour.height
            bottomLeftRadius: contour.bottomLeftRadius
            bottomRightRadius: contour.bottomRightRadius
            Fillet {
                x: hit.x - reach
                y: hit.y
                reach: hit.contour.leftShoulder
                cutLeft: true
            }
            Fillet {
                x: hit.x + hit.width
                y: hit.y
                reach: hit.contour.rightShoulder
                cutLeft: false
            }
            Fillet {
                x: hit.x
                y: hit.y + hit.height
                reach: hit.contour.leftFoot
                cutLeft: false
            }
            Fillet {
                x: hit.x + hit.width - reach
                y: hit.y + hit.height
                reach: hit.contour.rightFoot
                cutLeft: true
            }
            Region {
                intersection: Intersection.Intersect
                x: 0
                y: hit.y
                width: frame.width
                height: hit.contour.clipHeight
            }
        }

        FrameOutline {
            id: outline
            anchors.fill: parent
            barHeight: root.barHeight
            hasDock: root.hasDock
            dockWidth: root.dockWidth
            dockGeometry: root.dockGeometry
            railThickness: root.railThickness
            innerRadius: root.innerRadius
            popout: frame.popout
            banner: notificationBanner
        }

        FrameNotificationBanner {
            id: notificationBanner
            anchors.fill: parent
            barHeight: root.barHeight
            railThickness: root.railThickness
            innerRadius: root.innerRadius
            hasDock: root.hasDock
            dockWidth: root.dockWidth
            dockGeometry: root.dockGeometry
            popout: frame.popout
            requestedOpen: root.notificationPresentationAllowed && root.notice !== null
            reducedMotion: !root.notificationPresentationAllowed || CompositorClient.appearanceValues["hyprland.animations.enabled"] === false

            // Retain the accepted text and corner until the last closing frame.
            function rememberNotice() {
                if (root.notificationPresentationAllowed && root.notice) {
                    appName = root.notice.appName;
                    summary = root.notice.summary;
                    body = root.notice.body;
                    attachment = root.notice.side;
                } else if (!root.notificationPresentationAllowed || progress === 0) {
                    appName = "";
                    summary = "";
                    body = "";
                }
            }
            Component.onCompleted: rememberNotice()
            onProgressChanged: { if (progress === 0) rememberNotice(); }
            Connections {
                target: root
                function onNotificationPresentationAllowedChanged() { notificationBanner.rememberNotice(); }
                function onNoticeChanged() { notificationBanner.rememberNotice(); }
            }
        }

        Loader {
            id: popoutLoader
            anchors.fill: parent
            active: root.sourceBar.popoutActive
            focus: active

            sourceComponent: BarWidgetPopout {
                connectedFrame: true
                attachment: root.sourceBar.popoutPlacement
                bannerProgress: notificationBanner.progress
                bannerSide: notificationBanner.attachment
                railThickness: root.railThickness
                innerRadius: root.innerRadius
                hasDock: root.hasDock
                dockWidth: root.dockWidth
                dockGeometry: root.dockGeometry
                anchorX: root.sourceBar.popoutAnchor.x + root.sourceBar.popoutAnchor.width / 2
                anchorWidth: root.sourceBar.popoutAnchor.width
                preferredPanelWidth: root.sourceBar.panelWidth
                preferredPanelHeight: root.sourceBar.panelHeight
                contentComponent: root.sourceBar.panelContent
                barEdgeY: root.barHeight
                requestedOpen: root.sourceBar.popoutOpen
                reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
                focus: true
                onDismissRequested: root.sourceBar.popoutDismissRequested()
                function reconcilePresentation() {
                    if (requestedOpen && !hasPanelSpace && width > 0 && height > 0) {
                        root.sourceBar.popoutDismissRequested();
                        root.sourceBar.popoutClosedCompletely();
                    } else if (!requestedOpen && progress === 0) {
                        root.sourceBar.popoutClosedCompletely();
                    }
                }
                Component.onCompleted: Qt.callLater(reconcilePresentation)
                onRequestedOpenChanged: Qt.callLater(reconcilePresentation)
                onHasPanelSpaceChanged: { if (!hasPanelSpace) Qt.callLater(reconcilePresentation); }
                onProgressChanged: { if (progress === 0) Qt.callLater(reconcilePresentation); }
            }
        }
    }

    // Exactly one layer requests a nonzero zone on each edge, including
    // when Dockd is stopped or is mapping a surface on a newly added output.
    Variants {
        model: ["top", "bottom", "left", "right"]

        PanelWindow { // qmllint disable uncreatable-type
            id: reserve
            required property string modelData

            screen: root.sourceBar.modelData
            color: "transparent"
            mask: Region {}
            implicitWidth: 1
            implicitHeight: 1
            anchors {
                top: reserve.modelData !== "bottom"
                bottom: reserve.modelData !== "top"
                left: reserve.modelData !== "right"
                right: reserve.modelData !== "left"
            }
            exclusiveZone: reserve.modelData === "top" ? Math.max(root.barHeight, root.railThickness)
                : reserve.modelData === "bottom" ? root.bottomInset : root.railThickness
            WlrLayershell.namespace: "hyprshelld:frame-reserve-" + reserve.modelData
            WlrLayershell.layer: WlrLayer.Top
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        }
    }
}
