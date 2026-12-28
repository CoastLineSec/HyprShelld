pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import HyprShelld.UI

// Render in the output's logical coordinate space. The two halves of Automatic
// use the same viewport and crop, even when the assigned images differ in size.
Item {
    id: root
    property var desktop: null
    property string mode: ShellTheme.effectiveMode
    property bool layoutPreview: false
    property real cornerRadius: layoutPreview ? 0 : 10
    property color cornerSurface: desktop?.colorFor(mode, "canvas") ?? ShellTheme.canvas
    readonly property real sceneWidth: Math.max(1, desktop?.displayWidth || width)
    readonly property real sceneHeight: Math.max(1, desktop?.displayHeight || height)
    readonly property real factor: Math.min(width / sceneWidth, height / sceneHeight)
    readonly property bool split: mode === "automatic"
    readonly property real ratio: sceneWidth / sceneHeight
    readonly property bool joined: !!desktop?.joined

    Item {
        id: viewport
        anchors.centerIn: parent
        width: root.sceneWidth * root.factor
        height: root.sceneHeight * root.factor
        clip: true
        Repeater {
            model: root.split ? ["light", "dark"] : [root.mode]
            delegate: Loader {
                id: slice
                required property int index
                required property string modelData
                active: root.visible && !!root.desktop && viewport.width > 0
                width: root.split ? viewport.width / 2 : viewport.width
                height: viewport.height
                x: index * width
                clip: true
                sourceComponent: Item {
                    Item {
                        id: scene
                        x: -slice.x
                        width: root.sceneWidth
                        height: root.sceneHeight
                        scale: root.factor
                        transformOrigin: Item.TopLeft
                        readonly property var stateView: root.desktop
                        readonly property var bar: stateView.bar
                        readonly property string variant: slice.modelData

                        DesktopBackdrop {
                            anchors.fill: parent
                            wallpaper: scene.stateView.wallpaper
                            mode: scene.variant
                            fallback: scene.stateView.colorFor(scene.variant, "well")
                        }
                        Loader {
                            active: !root.layoutPreview
                            x: edges.leftInset
                            y: edges.topInset
                            width: Math.max(0, parent.width - x - edges.rightInset)
                            height: Math.max(0, parent.height - y - edges.bottomInset)
                            sourceComponent: DesktopWindows {
                                desktop: scene.stateView
                                mode: scene.variant
                            }
                        }
                        DesktopEdgesPreview {
                            id: edges
                            anchors.fill: parent
                            desktop: scene.stateView
                            mode: scene.variant
                            desktopScale: 1
                            connectedFrame: root.joined
                            barEdge: strip.edge
                            barReservation: strip.visible ? strip.implicitHeight + strip.inset
                                + (strip.attachedToTopEdge ? 0 : scene.bar.spacingDraftInner) : 0
                            renderedBarHeight: strip.visible ? strip.implicitHeight : 0
                            borderWidth: strip.shellBorderEnabled ? strip.shellBorderWidth : 0
                            cornerRadius: strip.shellBorderRadius
                            innerRadius: desktop.innerRadius
                            railThickness: desktop.railThickness
                            dockVisible: desktop.showDock
                            dockEdge: desktop.dockEdge
                            dockPins: scene.bar.dockPins
                            dockIconSize: desktop.dockSize
                            dockItemSpacing: desktop.dockSpacing
                            visibilityMode: scene.bar.dockVisibilityMode
                        }
                        DesktopBarContent {
                            id: strip
                            desktop: scene.stateView
                            mode: scene.variant
                            visible: desktop.showBar && (root.joined || scene.bar.standaloneBarVisibilityMode !== "auto-hide" || hover.hovered)
                            edge: desktop.barEdge
                            screenName: desktop.connector
                            configurationAvailable: scene.bar.coreServiceAvailable
                            barHeight: scene.bar.editingBarHeight ?? scene.bar.barHeight
                            shellBorderEnabled: scene.bar.borderDraftEnabled
                            shellBorderWidth: scene.bar.borderDraftWidth
                            shellBorderRadius: scene.bar.borderDraftRadius
                            connectedFrameEnabled: root.joined
                            attachedToTopEdge: root.joined || scene.bar.barAttachmentMode === "always-attached"
                            readonly property real inset: attachedToTopEdge ? 0 : scene.bar.spacingDraftOuter
                            width: vertical ? implicitHeight : Math.max(0, parent.width - 2 * inset)
                            height: vertical ? Math.max(0, parent.height - 2 * inset) : implicitHeight
                            x: edge === "right" ? parent.width - width - inset : inset
                            y: edge === "bottom" ? parent.height - height - inset : inset
                            enabled: false
                            animationsEnabled: false
                        }
                    }
                }
            }
        }
        HoverHandler { id: hover }
    }
    Item {
        anchors.fill: viewport
        // Clip the finished scene once, including both halves of Automatic.
        // Corner fills also work with the software backend, without a shader
        // pass or a second copy of the desktop at the display's resolution.
        Repeater {
            model: root.cornerRadius > 0 ? 4 : 0
            delegate: Shape {
                id: corner
                required property int index
                // Overlap the outer edge by one pixel. At fractional scales
                // the scene clip can round out while a shape rounds in.
                width: 1 + Math.min(root.cornerRadius, viewport.width / 2, viewport.height / 2)
                height: width
                x: index === 1 || index === 2 ? viewport.width - width + 1 : -1
                y: index >= 2 ? viewport.height - height + 1 : -1
                rotation: 90 * index
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: root.cornerSurface
                    startX: corner.width
                    startY: 1
                    PathArc {
                        x: 1
                        y: corner.height
                        radiusX: corner.width - 1
                        radiusY: corner.height - 1
                        direction: PathArc.Counterclockwise
                    }
                    PathLine { x: 0; y: corner.height }
                    PathLine { x: 0; y: 0 }
                    PathLine { x: corner.width; y: 0 }
                }
            }
        }
    }
}
