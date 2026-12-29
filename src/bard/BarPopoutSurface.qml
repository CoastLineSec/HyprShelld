pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property BarSurface sourceBar
    required property bool yieldToCard
    required property bool requestedOpen
    required property FrameDockOutputs layers
    required property int dockItemCount
    readonly property rect occupiedBounds: FrameGeometry.screenRect(sourceBar.edge,
        popout.detachedRect, width, height)
    readonly property string dockEdge: ConfigClient.standaloneDockEdge
    readonly property DockGeometry dockGeometry: DockGeometry {
        iconSize: ConfigClient.dockIconSize
        itemSpacing: ConfigClient.dockItemSpacing
    }
    function layerRect(namespaceName: string): rect {
        return layers?.bounds(sourceBar.screen, namespaceName) ?? Qt.rect(0, 0, 0, 0);
    }

    // The layer spans the whole available edge; only its centered body (or
    // reveal target) is interactive. The compositor already trims the layer
    // where it meets a perpendicular bar with an exclusive zone.
    function dockBounds(layer: rect, reveal: bool): rect {
        if (layer.width <= 0 || layer.height <= 0 || sourceBar.maximized)
            return layer;
        const vertical = FrameGeometry.vertical(dockEdge);
        const span = vertical ? layer.height : layer.width;
        const margin = dockGeometry.standaloneMargin;
        const length = dockGeometry.visibleLength(dockItemCount, span, margin);
        const start = reveal ? (span - length) / 2 : Math.round((span - length) / 2);
        if (vertical)
            return Qt.rect(layer.x + (!reveal && dockEdge === "left" ? margin : 0), layer.y + start,
                reveal ? layer.width : dockGeometry.bodySize, length);
        return Qt.rect(layer.x + start, layer.y + (!reveal && dockEdge === "top" ? margin : 0),
            length, reveal ? layer.height : dockGeometry.bodySize);
    }
    readonly property rect dockBody: dockBounds(layerRect("hyprshelld:dock"), false)
    readonly property rect revealTarget: dockBounds(layerRect("hyprshelld:dock-reveal"), true)
    readonly property rect barLayer: FrameGeometry.barRect(sourceBar.edge, layerRect("hyprshelld:bar"), width, height)
    readonly property bool hasBarLayer: barLayer.width > 0 && barLayer.height > 0

    // Config changes can rearrange a mapped layer without another map event.
    Timer { id: readLayout; interval: 80; onTriggered: root.layers?.refresh() }
    onDockEdgeChanged: readLayout.restart()
    Connections {
        target: root.sourceBar
        function onWidthChanged() { readLayout.restart(); }
        function onHeightChanged() { readLayout.restart(); }
        function onMaximizedChanged() { readLayout.restart(); }
        function onOuterMarginChanged() { readLayout.restart(); }
    }
    Connections {
        target: ConfigClient
        function onDockIconSizeChanged() { readLayout.restart(); }
        function onPanelPreferencesChanged() { readLayout.restart(); }
    }
    property bool firstFramePresented: false
    signal dismissRequested()
    signal closedCompletely()

    screen: sourceBar.screen
    color: "transparent"
    aboveWindows: true
    exclusionMode: ExclusionMode.Ignore
    anchors { top: true; left: true; right: true; bottom: true }
    surfaceFormat.opaque: false
    // On a cramped display the newer overlay would hide an earlier card
    // and receive clicks intended for it. Reserve the upper layer for the card.
    WlrLayershell.layer: root.yieldToCard ? WlrLayer.Top : WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:bar-popout"
    HoverHandler { id: panelHover }
    BarPopoutFocus {
        id: panelFocus
        trigger: root.requestedOpen && root.sourceBar.panelTakesKeyboard ? root.sourceBar.popoutTrigger : null
        panel: popout
        pointerInsidePanelOrBar: root.sourceBar.pointerInsideBar || panelHover.hovered
        focused: popout.Window.active
        onDismissRequested: root.dismissRequested()
    }
    WlrLayershell.keyboardFocus: !firstFramePresented || !requestedOpen ? WlrKeyboardFocus.None
        : panelFocus.needsFocus ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.OnDemand

    mask: Region {
        readonly property rect bounds: FrameGeometry.screenRect(root.sourceBar.edge, popout.panelRect, root.width, root.height)
        readonly property var corners: FrameGeometry.cornerRadii(root.sourceBar.edge, popout.topRadius,
            popout.topRadius, popout.bottomRadius, popout.bottomRadius)
        x: bounds.x
        y: bounds.y
        width: root.requestedOpen ? bounds.width : 0
        height: root.requestedOpen ? bounds.height : 0
        topLeftRadius: Math.round(corners[0])
        topRightRadius: Math.round(corners[1])
        bottomLeftRadius: Math.round(corners[2])
        bottomRightRadius: Math.round(corners[3])
        // The dock can reveal even if this overlay was mapped after its strip.
        Region {
            intersection: Intersection.Subtract
            x: Math.floor(root.revealTarget.x)
            y: Math.floor(root.revealTarget.y)
            width: Math.ceil(root.revealTarget.right) - x
            height: Math.ceil(root.revealTarget.bottom) - y
        }
    }

    function reconcilePresentation() {
        if (requestedOpen && firstFramePresented && !popout.hasPanelSpace && width > 0 && height > 0) {
            dismissRequested();
            closedCompletely();
        } else if (!requestedOpen && popout.progress === 0) {
            closedCompletely();
        }
    }

    onRequestedOpenChanged: Qt.callLater(reconcilePresentation)
    onFirstFramePresentedChanged: Qt.callLater(reconcilePresentation)
    onClosed: dismissRequested()

    EdgePlane {
        id: plane
        anchors.fill: parent
        edge: root.sourceBar.edge
    }

    BarWidgetPopout {
        parent: plane.planeItem
        barEdge: root.sourceBar.edge
        id: popout

        anchors.fill: parent
        requestedOpen: root.firstFramePresented && root.requestedOpen
        reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
        dockEdge: root.dockEdge
        standaloneDockRect: FrameGeometry.barRect(barEdge, root.dockBody, root.width, root.height)
        anchorX: root.sourceBar.popoutAnchor.x + root.sourceBar.popoutAnchor.width / 2
            + (root.hasBarLayer ? root.barLayer.x - root.sourceBar.sideMargin : 0)
        anchorWidth: root.sourceBar.popoutAnchor.width
        preferredPanelWidth: root.sourceBar.panelWidth
        preferredPanelHeight: root.sourceBar.panelHeight
        contentComponent: root.sourceBar.panelContent
        barEdgeY: root.hasBarLayer ? root.barLayer.bottom : root.sourceBar.popoutBarEdge
        focus: true
        onProgressChanged: { if (progress === 0) Qt.callLater(root.reconcilePresentation); }
        onHasPanelSpaceChanged: { if (!hasPanelSpace) Qt.callLater(root.reconcilePresentation); }
        onDismissRequested: root.dismissRequested()
    }

    Connections {
        target: root.firstFramePresented ? null : popout.Window.window
        function onFrameSwapped() { root.firstFramePresented = true; }
    }
}
