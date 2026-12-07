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
    readonly property bool connectedFrameEnabled: FrameGeometry.appliesToOutput(
        ConfigClient.connectedFrameEnabled, ConfigClient.connectedFrameOutput, modelData?.name ?? "")
    readonly property bool vertical: !connectedFrameEnabled && ConfigClient.standaloneDockEdge === "left"
    readonly property int edgeMargin: root.connectedFrameEnabled ? ConfigClient.frameRailThickness : 8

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
    onConnectedFrameEnabledChanged: {
        if (root.pinMenu?.sourceDock === root)
            root.pinMenu.dismiss();
        if (dragArea?.sourceIndex >= 1)
            dragArea.cancel();
    }
    onVerticalChanged: {
        if (root.pinMenu?.sourceDock === root)
            root.pinMenu.dismiss();
        if (dockViewport) {
            dockViewport.cancelFlick();
            dockViewport.contentX = 0;
            dockViewport.contentY = 0;
        }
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
    anchors { top: root.vertical; bottom: true; left: true; right: !root.vertical }
    implicitWidth: root.vertical ? dockGeometry.bodySize + edgeMargin : 0
    implicitHeight: root.vertical ? 0 : dockGeometry.bodySize + edgeMargin
    exclusionMode: root.connectedFrameEnabled ? ExclusionMode.Ignore : ExclusionMode.Auto
    WlrLayershell.layer: WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:dock"
    focusable: dragArea.armed
    WlrLayershell.keyboardFocus: dragArea.armed ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

    mask: Region {
        item: dock
        topLeftRadius: dock.radius
        topRightRadius: dock.radius
        bottomLeftRadius: root.connectedFrameEnabled ? 0 : dock.radius
        bottomRightRadius: root.connectedFrameEnabled ? 0 : dock.radius
    }

    Rectangle {
        id: dock

        readonly property real length: root.dockGeometry.visibleLength(root.applications.items.length,
            root.vertical ? root.height : root.width, root.edgeMargin)
        x: root.vertical ? root.edgeMargin : Math.round((parent.width - width) / 2)
        y: root.vertical ? Math.round((parent.height - height) / 2) : 0
        width: root.vertical ? root.dockGeometry.bodySize : length
        height: root.vertical ? length : root.dockGeometry.bodySize
        radius: root.connectedFrameEnabled ? FrameGeometry.dockCrestRadius
            : Math.min(width / 2, height / 2, ConfigClient.shellBorderRadius)
        color: root.connectedFrameEnabled ? "transparent" : ShellTheme.floating
        border.width: !root.connectedFrameEnabled && ConfigClient.shellBorderEnabled
            ? ConfigClient.shellBorderWidth : 0
        border.color: ShellTheme.shellBorder

        // The frame paints the island and its join. Overlap the aperture slightly
        // so fractional scaling and layer remapping cannot expose the desktop.
        Rectangle {
            visible: root.connectedFrameEnabled
            anchors.centerIn: parent
            height: root.dockGeometry.cutoutSize + 4
            width: height + dock.width - dock.height
            radius: 2
            color: FrameGeometry.surfaceColor
        }

        Flickable {
            id: dockViewport
            anchors.fill: parent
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
                    model: root.applications.items
                    DockAppButton {
                        id: slot
                        required property int index
                        required property var modelData
                        dockGeometry: root.dockGeometry
                        vertical: root.vertical
                        app: modelData
                        first: index === 0
                        last: index === root.applications.items.length - 1
                        startsRunningGroup: !app.fixed && !app.pinned && index > 0
                            && (root.applications.items[index - 1]?.pinned || index === 1)
                        canActivate: root.canActivate(app)
                        hovered: !dragArea.dragging && dragArea.hoveredIndex === index
                        held: dragArea.sourceIndex === index && (!dragArea.moved || dragArea.dragging)
                        z: dragArea.dragging && dragArea.sourceIndex === index ? 1 : 0
                        transform: Translate {
                            x: root.vertical ? 0 : dragArea.shiftFor(slot.index)
                            y: root.vertical ? dragArea.shiftFor(slot.index) : 0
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
                            root.pinMenu.showFor(root, app, root.vertical ? center.y : center.x, root.vertical);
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
                roundBottom: !root.connectedFrameEnabled
                ready: ConfigClient.dockPinDropSupported && !ConfigClient.busy && !root.pinMenu.visible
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
