pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.Dock
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    property var modelData
    required property int coveringMode
    readonly property bool maximized: coveringMode === 1
    readonly property bool fullscreen: coveringMode === 2
    readonly property bool connectedFrameEnabled: FrameGeometry.appliesToOutput(
        ConfigClient.connectedFrameEnabled, ConfigClient.connectedFrameOutput, modelData?.name ?? "")
    readonly property string edge: connectedFrameEnabled ? ConfigClient.connectedFrameDockEdge : ConfigClient.standaloneDockEdge
    readonly property string barEdge: connectedFrameEnabled ? ConfigClient.connectedFrameBarEdge : ConfigClient.standaloneBarEdge
    readonly property bool vertical: edge === "left" || edge === "right"
    readonly property bool dynamicVisibility: ConfigClient.dockVisibilityMode !== "always"
    property PanelWindowTracker windowTracker
    readonly property bool wantsHidden: ConfigClient.dockVisibilityMode === "auto-hide"
        || (ConfigClient.dockVisibilityMode === "dodge" && (maximized || !!windowTracker?.dockOverlaps(
            modelData?.name ?? "", edge, dockGeometry.bodySize + edgeMargin, modelData?.width ?? 0, modelData?.height ?? 0)))
    property bool edgeHovered: false
    property bool hoverLease: false
    readonly property bool interacting: edgeHovered || bodyHover.hovered || dragArea.pressed || pinMenu?.sourceDock === root
    visible: !fullscreen && (!wantsHidden || hoverLease || interacting || tapReveal.running)
    onInteractingChanged: {
        if (interacting) {
            hideDelay.stop();
            hoverLease = true;
        } else {
            hideDelay.restart();
        }
    }
    function setEdgeHovered(hovered: bool) { edgeHovered = hovered; }
    function revealOnTap() { tapReveal.restart(); }
    // A touch user lifts the first finger before tapping an app in the dock.
    Timer { id: tapReveal; interval: 1800 }
    Timer {
        id: hideDelay
        interval: 260
        onTriggered: { if (!root.interacting) root.hoverLease = false; }
    }
    readonly property int edgeMargin: maximized ? 0 : connectedFrameEnabled ? ConfigClient.frameRailThickness : dockGeometry.standaloneMargin
    readonly property int barThickness: ConfigClient.barHeight
        + 2 * (ConfigClient.shellBorderEnabled ? ConfigClient.shellBorderWidth : 0)
    // In a frame Dockd ignores reservations because Bard owns all four edges.
    // The perpendicular bar owns their shared corner, including its input.
    readonly property int frameCorner: maximized && connectedFrameEnabled && FrameGeometry.vertical(barEdge) !== vertical
        ? Math.max(barThickness, ConfigClient.frameRailThickness) : 0
    readonly property int cornerAtStart: barEdge === "top" || barEdge === "left" ? frameCorner : 0

    readonly property DockGeometry dockGeometry: DockGeometry {
        iconSize: ConfigClient.dockIconSize
        itemSpacing: ConfigClient.dockItemSpacing
    }

    required property DockApplications applications
    required property DockPinMenu pinMenu

    Component.onDestruction: {
        if (root.pinMenu?.sourceDock === root)
            root.pinMenu.dismiss();
    }
    onCoveringModeChanged: {
        if (pinMenu?.sourceDock === root)
            pinMenu.dismiss();
        if (dragArea?.sourceIndex >= 1)
            dragArea.cancel();
        if (fullscreen) {
            edgeHovered = false;
            hoverLease = false;
            if (tapReveal) tapReveal.stop();
            if (hideDelay) hideDelay.stop();
        }
    }
    onConnectedFrameEnabledChanged: {
        if (root.pinMenu?.sourceDock === root)
            root.pinMenu.dismiss();
        if (dragArea?.sourceIndex >= 1)
            dragArea.cancel();
    }
    onEdgeChanged: {
        if (dragArea?.sourceIndex >= 1) dragArea.cancel();
        hoverLease = false;
        edgeHovered = false;
        if (tapReveal) tapReveal.stop();
        if (root.pinMenu?.sourceDock === root)
            root.pinMenu.dismiss();
        if (dockViewport) {
            dockViewport.cancelFlick();
            dockViewport.contentX = 0;
            dockViewport.contentY = 0;
        }
    }

    function visibleLength(span: real): real {
        const inset = connectedFrameEnabled && !maximized
            ? FrameGeometry.dockLengthInset(edgeMargin, barThickness, barEdge, edge) : edgeMargin;
        return dockGeometry.visibleLength(applications.items.length, span, inset);
    }

    // With exclusive-zone placement Hyprland already removes a perpendicular
    // standalone bar from this layer's span. The menu uses whole-screen coordinates.
    function menuCenter(center: real): real {
        if (connectedFrameEnabled)
            return center;
        if (vertical && barEdge === "top")
            return center + (modelData.height - height);
        if (!vertical && barEdge === "left")
            return center + (modelData.width - width);
        return center;
    }

    function canActivate(app): bool {
        return app.windows.length > 0 || (DockSettingsLauncher.available && !DockSettingsLauncher.busy);
    }

    function activate(app) {
        if (app.windows.length)
            applications.activateRunning(app);
        else if (app.fixed)
            DockSettingsLauncher.openSettings();
        else
            DockSettingsLauncher.openPinnedApplication(app.desktopId);
    }

    function hintFor(app): string {
        if (pinMenu.editedId && pinMenu.editedId === app.desktopId && ConfigClient.lastErrorOperation === "dock-pin")
            return ConfigClient.lastErrorMessage;
        if (DockSettingsLauncher.errorDesktopId && DockSettingsLauncher.errorDesktopId === app.desktopId)
            return DockSettingsLauncher.errorText;
        if (!app.windows.length && !DockSettingsLauncher.available)
            return qsTr("Application launcher unavailable");
        return app.label;
    }

    screen: modelData
    color: "transparent"
    aboveWindows: true
    surfaceFormat.opaque: false
    anchors { top: root.edge !== "bottom"; bottom: root.edge !== "top"; left: root.edge !== "right"; right: root.edge !== "left" }
    implicitWidth: root.vertical ? dockGeometry.bodySize + edgeMargin : 0
    implicitHeight: root.vertical ? 0 : dockGeometry.bodySize + edgeMargin
    exclusionMode: root.connectedFrameEnabled ? ExclusionMode.Ignore
        : root.maximized || !root.dynamicVisibility ? ExclusionMode.Auto : ExclusionMode.Normal
    WlrLayershell.layer: root.maximized || root.dynamicVisibility ? WlrLayer.Overlay : WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:dock"
    focusable: dragArea.armed
    WlrLayershell.keyboardFocus: dragArea.armed ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

    mask: Region {
        item: dock
        topLeftRadius: root.connectedFrameEnabled && (root.edge === "top" || root.edge === "left") ? 0 : dock.radius
        topRightRadius: root.connectedFrameEnabled && (root.edge === "top" || root.edge === "right") ? 0 : dock.radius
        bottomLeftRadius: root.connectedFrameEnabled && (root.edge === "bottom" || root.edge === "left") ? 0 : dock.radius
        bottomRightRadius: root.connectedFrameEnabled && (root.edge === "bottom" || root.edge === "right") ? 0 : dock.radius
    }

    Rectangle {
        id: dock

        readonly property real span: root.vertical ? root.height : root.width
        readonly property real length: root.maximized
            ? Math.max(0, span - root.frameCorner) : root.visibleLength(span)
        readonly property real along: root.maximized && root.connectedFrameEnabled ? root.cornerAtStart
            : Math.round((span - length) / 2)
        x: root.vertical ? (root.edge === "left" ? root.edgeMargin : 0) : along
        y: root.vertical ? along : (root.edge === "top" ? root.edgeMargin : 0)
        width: root.vertical ? root.dockGeometry.bodySize : length
        height: root.vertical ? length : root.dockGeometry.bodySize
        radius: root.maximized ? 0 : root.connectedFrameEnabled ? FrameGeometry.dockCrestRadius
            : Math.min(width / 2, height / 2, ConfigClient.shellBorderRadius)
        color: root.connectedFrameEnabled ? (root.maximized ? FrameGeometry.surfaceColor : "transparent") : ShellTheme.floating
        border.width: !root.connectedFrameEnabled && ConfigClient.shellBorderEnabled
            ? ConfigClient.shellBorderWidth : 0
        border.color: ShellTheme.shellBorder

        // The frame paints the island and its join. Overlap the aperture slightly
        // so fractional scaling and layer remapping cannot expose the desktop.
        Rectangle {
            visible: root.connectedFrameEnabled && !root.maximized
            anchors.centerIn: parent
            readonly property int inset: root.dockGeometry.bodySize - root.dockGeometry.cutoutSize - 4
            height: Math.max(0, dock.height - inset)
            width: Math.max(0, dock.width - inset)
            radius: 2
            color: FrameGeometry.surfaceColor
        }

        HoverHandler { id: bodyHover }

        Flickable {
            id: dockViewport
            anchors.centerIn: parent
            readonly property real iconLength: Math.min(dock.length, root.dockGeometry.contentLength(root.applications.items.length))
            width: root.vertical ? parent.width : iconLength
            height: root.vertical ? iconLength : parent.height
            contentWidth: root.vertical ? width : buttons.width
            contentHeight: root.vertical ? buttons.height : height
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: root.vertical ? Flickable.VerticalFlick : Flickable.HorizontalFlick
            clip: true

            WheelHandler {
                readonly property real limit: root.vertical ? dockViewport.contentHeight - dockViewport.height
                    : dockViewport.contentWidth - dockViewport.width
                enabled: limit > 0
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                function alongEdge(delta: point): real {
                    return root.vertical ? (delta.y || delta.x) : (delta.x || delta.y);
                }
                onWheel: event => {
                    const delta = alongEdge(event.pixelDelta)
                        || alongEdge(event.angleDelta) / 120 * root.dockGeometry.itemStep;
                    dragArea.scrollTo(Math.max(0, Math.min(limit, dragArea.scrollOffset - delta)));
                    event.accepted = true;
                }
            }

            Grid {
                id: buttons
                columns: root.vertical ? 1 : Math.max(1, root.applications.items.length)
                Repeater {
                    model: dragArea.displayOrder(root.applications.items)
                    DockAppButton {
                        id: slot
                        required property int index
                        required property var modelData
                        readonly property int modelIndex: dragArea.modelIndex(index)
                        dockGeometry: root.dockGeometry
                        vertical: root.vertical
                        edge: root.edge
                        app: modelData
                        first: index === 0
                        last: index === root.applications.items.length - 1
                        startsRunningGroup: index > 0 && (app.fixed || (!app.pinned && modelIndex === dragArea.pins.length + 1))
                        canActivate: root.canActivate(app)
                        hovered: !dragArea.dragging && dragArea.hoveredIndex === modelIndex
                        held: dragArea.sourceIndex === modelIndex && (!dragArea.moved || dragArea.dragging)
                        z: dragArea.dragging && dragArea.sourceIndex === modelIndex ? 1 : 0
                        transform: Translate {
                            x: root.vertical ? 0 : dragArea.shiftFor(slot.modelIndex)
                            y: root.vertical ? dragArea.shiftFor(slot.modelIndex) : 0
                        }
                        showHints: !root.pinMenu.visible && !dragArea.pressed
                        hint: root.hintFor(app)
                        cornerRadius: dock.radius
                        hoverMargin: root.connectedFrameEnabled ? (root.dockGeometry.bodySize - root.dockGeometry.cutoutSize) / 2
                            : Math.max(2, dock.border.width)
                        onActivationRequested: root.activate(app)
                        onMenuRequested: {
                            const center = slot.mapToItem(root.contentItem,
                                root.vertical ? slot.width / 2 : slot.iconCenter,
                                root.vertical ? slot.iconCenter : slot.height / 2);
                            root.pinMenu.showFor(root, app, root.menuCenter(root.vertical ? center.y : center.x), root.edge);
                        }
                    }
                }
            }

            DockPinDragArea {
                id: dragArea
                viewport: dockViewport
                vertical: root.vertical
                dockGeometry: root.dockGeometry
                pins: ConfigClient.dockPinnedDesktopIds
                itemCount: root.applications.items.length
                cornerRadius: dock.radius
                joinedEdge: root.connectedFrameEnabled ? root.edge : ""
                ready: ConfigClient.dockPinDropSupported && !ConfigClient.busy && !root.pinMenu.visible
                onSettingsAtEndChanged: {
                    if (root.pinMenu?.sourceDock === root)
                        root.pinMenu.dismiss();
                }
                onPinClicked: desktopId => {
                    const app = root.applications.items.find(row => row.desktopId === desktopId);
                    if (app && root.canActivate(app))
                        root.activate(app);
                }
                onDropRequested: (desktopId, targetId, expectedPins) => {
                    root.pinMenu.editedId = desktopId;
                    ConfigClient.moveDockPinTo(desktopId, targetId, expectedPins);
                }
            }
        }
    }
}
