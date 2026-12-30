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
    readonly property string barEdge: sourceBar.edge
    readonly property string dockEdge: ConfigClient.connectedFrameDockEdge
    readonly property int barHeight: sourceBar.thickness
    required property int dockItemCount
    readonly property DockGeometry dockGeometry: DockGeometry {
        iconSize: ConfigClient.dockIconSize
        itemSpacing: ConfigClient.dockItemSpacing
    }
    readonly property int dockWidth: dockGeometry.visibleLength(dockItemCount,
        FrameGeometry.vertical(dockEdge) ? frame.height : frame.width,
        FrameGeometry.dockLengthInset(railThickness, barHeight, barEdge, dockEdge))
    required property bool hasDock
    required property int railThickness
    required property int innerRadius
    readonly property bool spacingSynced: ConfigClient.syncHyprlandWindowSpacing
        && CompositorClient.managementState === "managed" && CompositorClient.sharedSpacingSyncState === "current"

    function reservation(edge: string): int {
        if (edge === barEdge)
            return FrameGeometry.frameBarReservation(railThickness, barHeight, edge,
                sourceBar.maximized || sourceBar.fullscreen, spacingSynced ? sourceBar.configuredInnerSpacing : 0);
        if (edge === dockEdge)
            return FrameGeometry.frameDockReservation(railThickness, dockGeometry.bodySize,
                hasDock, sourceBar.maximized, ConfigClient.dockVisibilityMode);
        return railThickness;
    }

    component MappedRegion: Region {
        required property rect logicalRect
        readonly property rect bounds: FrameGeometry.screenRect(root.barEdge, logicalRect, frame.width, frame.height)
        x: bounds.x
        y: bounds.y
        width: bounds.width
        height: bounds.height
    }

    // Each inner shoulder fills the part of a square outside a quarter circle.
    // Quickshell child regions use the same surface coordinates as their parent.
    component Fillet: MappedRegion {
        id: fillet

        required property int reach
        required property bool cutLeft
        MappedRegion {
            intersection: Intersection.Subtract
            shape: RegionShape.Ellipse
            logicalRect: Qt.rect(fillet.logicalRect.x - (fillet.cutLeft ? fillet.reach : 0),
                fillet.logicalRect.y, 2 * fillet.reach, 2 * fillet.reach)
        }
    }

    PanelWindow { // qmllint disable uncreatable-type
        id: frame
        visible: !root.sourceBar.fullscreen

        screen: root.sourceBar.modelData
        color: "transparent"
        surfaceFormat.opaque: false
        anchors { top: true; bottom: true; left: true; right: true }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "hyprshelld:frame"
        HoverHandler { id: panelHover }
        BarPopoutFocus {
            id: panelFocus
            trigger: root.sourceBar.popoutOpen && root.sourceBar.panelTakesKeyboard ? root.sourceBar.popoutTrigger : null
            panel: outline
            pointerInsidePanelOrBar: root.sourceBar.pointerInsideBar || panelHover.hovered
            focused: outline.Window.active
            onDismissRequested: root.sourceBar.popoutDismissRequested()
        }
        WlrLayershell.keyboardFocus: !root.sourceBar.popoutOpen ? WlrKeyboardFocus.None
            : panelFocus.needsFocus ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.OnDemand
        readonly property BarWidgetPopout popout: popoutLoader.item as BarWidgetPopout
        // Keep the text click-through while allowing clicks on an open action strip.
        mask: MappedRegion {
            id: hit
            readonly property var contour: outline.widgetContour
            logicalRect: Qt.rect(contour.x, contour.y, contour.width, contour.height)
            readonly property var corners: FrameGeometry.cornerRadii(root.barEdge, 0, 0,
                contour.bottomLeftRadius, contour.bottomRightRadius)
            topLeftRadius: corners[0]
            topRightRadius: corners[1]
            bottomLeftRadius: corners[2]
            bottomRightRadius: corners[3]
            Fillet {
                logicalRect: Qt.rect(hit.logicalRect.x - reach, hit.logicalRect.y, reach, reach)
                reach: hit.contour.leftShoulder
                cutLeft: true
            }
            Fillet {
                logicalRect: Qt.rect(hit.logicalRect.right, hit.logicalRect.y, reach, reach)
                reach: hit.contour.rightShoulder
                cutLeft: false
            }
            Fillet {
                logicalRect: Qt.rect(hit.logicalRect.x, hit.logicalRect.bottom, reach, reach)
                reach: hit.contour.leftFoot
                cutLeft: false
            }
            Fillet {
                logicalRect: Qt.rect(hit.logicalRect.right - reach, hit.logicalRect.bottom, reach, reach)
                reach: hit.contour.rightFoot
                cutLeft: true
            }
            MappedRegion {
                intersection: Intersection.Intersect
                logicalRect: Qt.rect(0, hit.logicalRect.y, outline.along,
                    root.sourceBar.popoutOpen ? hit.contour.clipHeight : 0)
            }
            Region {
                readonly property rect panel: FrameGeometry.screenRect(root.barEdge,
                    notificationBanner.panelRect, frame.width, frame.height)
                readonly property rect actions: notificationBanner.actionRect
                x: panel.x + actions.x
                y: panel.y + actions.y
                width: actions.width
                height: actions.height
            }
        }

        EdgePlane {
            id: plane
            z: 1
            anchors.fill: parent
            edge: root.barEdge
        }

        FrameOutline {
            id: outline
            barEdge: root.barEdge
            dockEdge: root.dockEdge
            anchors.fill: parent
            barHeight: root.barHeight
            hasDock: root.hasDock
            dockAttached: root.sourceBar.maximized
            dockWidth: root.dockWidth
            dockGeometry: root.dockGeometry
            railThickness: root.railThickness
            innerRadius: root.innerRadius
            popout: frame.popout
            banner: notificationBanner
        }

        FrameNotificationBanner {
            id: notificationBanner
            parent: plane.planeItem
            barEdge: root.barEdge
            dockEdge: root.dockEdge
            anchors.fill: parent
            barHeight: root.barHeight
            railThickness: root.railThickness
            innerRadius: root.innerRadius
            hasDock: root.hasDock
            dockAttached: root.sourceBar.maximized
            dockWidth: root.dockWidth
            dockGeometry: root.dockGeometry
            popout: frame.popout
            requestedOpen: root.notificationPresentationAllowed && root.notice !== null
            reducedMotion: !root.notificationPresentationAllowed || CompositorClient.appearanceValues["hyprland.animations.enabled"] === false

            onActionRequested: (token, index) => NotificationBannerClient.invokeAction(token, index)
            onDismissRequested: token => NotificationBannerClient.dismissBanner(token)

            // Retain the accepted text and corner until the last closing frame.
            function rememberNotice() {
                if (root.notificationPresentationAllowed && root.notice) {
                    appName = root.notice.appName;
                    summary = root.notice.summary;
                    body = root.notice.body;
                    dismissToken = root.notice.version ?? "";
                    actionToken = root.notice.token ?? "";
                    actionLabels = root.notice.actions ?? [];
                    attachment = root.notice.side;
                } else if (!root.notificationPresentationAllowed || progress === 0) {
                    appName = "";
                    summary = "";
                    body = "";
                    dismissToken = "";
                    actionToken = "";
                    actionLabels = [];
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
            parent: plane.planeItem
            anchors.fill: parent
            active: root.sourceBar.popoutActive
            focus: active

            sourceComponent: BarWidgetPopout {
                connectedFrame: true
                barEdge: root.barEdge
                dockEdge: root.dockEdge
                attachment: root.sourceBar.popoutPlacement
                bannerProgress: notificationBanner.progress
                bannerSide: notificationBanner.attachment
                railThickness: root.railThickness
                innerRadius: root.innerRadius
                hasDock: root.hasDock
                dockAttached: root.sourceBar.maximized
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
            exclusiveZone: root.reservation(reserve.modelData)
            WlrLayershell.namespace: "hyprshelld:frame-reserve-" + reserve.modelData
            WlrLayershell.layer: WlrLayer.Top
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        }
    }
}
