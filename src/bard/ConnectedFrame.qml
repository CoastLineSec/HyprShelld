pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

Scope {
    id: root

    required property BarSurface sourceBar
    readonly property int barHeight: sourceBar.implicitHeight
    required property bool hasDock
    required property int railThickness
    required property int innerRadius
    readonly property int bottomInset: root.railThickness + (root.hasDock ? FrameGeometry.dockBodySize : 0)

    // Each inner shoulder fills the part of a square outside a quarter circle.
    // Quickshell child regions use the same surface coordinates as their parent.
    component Shoulder: Region {
        id: shoulder

        required property bool leftSide
        required property int bodyEdge
        required property int reach
        x: leftSide ? bodyEdge - reach : bodyEdge
        width: reach
        height: reach
        Region {
            intersection: Intersection.Subtract
            shape: RegionShape.Ellipse
            x: shoulder.leftSide ? shoulder.x - shoulder.reach : shoulder.x
            y: shoulder.y
            width: 2 * shoulder.reach
            height: 2 * shoulder.reach
        }
    }

    PanelWindow { // qmllint disable uncreatable-type
        id: frame

        screen: root.sourceBar.screen
        color: "transparent"
        surfaceFormat.opaque: false
        anchors { top: true; bottom: true; left: true; right: true }
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "hyprshelld:frame"
        WlrLayershell.keyboardFocus: root.sourceBar.sampleActive ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
        readonly property BarWidgetPopout popout: popoutLoader.item as BarWidgetPopout
        readonly property Item body: popout?.panelItem ?? null
        readonly property int shoulderRadius: body?.visible ? popout.shoulderRadius : 0

        mask: Region {
            item: frame.body
            bottomLeftRadius: frame.popout?.bottomRadius ?? 0
            bottomRightRadius: bottomLeftRadius
            Shoulder {
                leftSide: true
                bodyEdge: frame.body?.x ?? 0
                y: frame.body?.y ?? 0
                reach: frame.shoulderRadius
            }
            Shoulder {
                leftSide: false
                bodyEdge: frame.body ? frame.body.x + frame.body.width : 0
                y: frame.body?.y ?? 0
                reach: frame.shoulderRadius
            }
        }

        FrameOutline {
            anchors.fill: parent
            barHeight: root.barHeight
            hasDock: root.hasDock
            railThickness: root.railThickness
            innerRadius: root.innerRadius
            popout: frame.popout
        }

        Loader {
            id: popoutLoader
            anchors.fill: parent
            active: root.sourceBar.sampleActive
            focus: active

            sourceComponent: BarWidgetPopout {
                connectedFrame: true
                railThickness: root.railThickness
                innerRadius: root.innerRadius
                hasDock: root.hasDock
                anchorX: root.sourceBar.sampleAnchor.x + root.sourceBar.sampleAnchor.width / 2
                anchorWidth: root.sourceBar.sampleAnchor.width
                barEdgeY: root.barHeight
                requestedOpen: root.sourceBar.sampleOpen
                reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
                focus: true
                onDismissRequested: root.sourceBar.sampleDismissRequested()
                function reconcilePresentation() {
                    if (requestedOpen && !hasPanelSpace && width > 0 && height > 0) {
                        root.sourceBar.sampleDismissRequested();
                        root.sourceBar.sampleClosedCompletely();
                    } else if (!requestedOpen && progress === 0) {
                        root.sourceBar.sampleClosedCompletely();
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

            screen: root.sourceBar.screen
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
