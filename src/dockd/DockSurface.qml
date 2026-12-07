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
    anchors { bottom: true; left: true; right: true }
    implicitHeight: dock.height + edgeMargin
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

        anchors.horizontalCenter: parent.horizontalCenter
        width: root.dockGeometry.visibleWidth(root.applications.items.length, root.width, root.edgeMargin)
        height: root.dockGeometry.bodySize
        radius: root.connectedFrameEnabled ? FrameGeometry.dockCrestRadius
            : Math.min(height / 2, ConfigClient.shellBorderRadius)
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
            contentWidth: buttons.width
            contentHeight: height
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            clip: true

            WheelHandler {
                enabled: dockViewport.contentWidth > dockViewport.width
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const delta = event.pixelDelta.x || event.pixelDelta.y
                        || (event.angleDelta.x || event.angleDelta.y) / 120 * root.dockGeometry.itemStep;
                    dockViewport.contentX = Math.max(0, Math.min(dockViewport.contentWidth - dockViewport.width, dockViewport.contentX - delta));
                    event.accepted = true;
                }
            }

            Row {
                id: buttons
                Repeater {
                    model: root.applications.items
                    DockAppButton {
                        id: slot
                        required property int index
                        required property var modelData
                        dockGeometry: root.dockGeometry
                        app: modelData
                        first: index === 0
                        last: index === root.applications.items.length - 1
                        startsRunningGroup: !app.fixed && !app.pinned && index > 0
                            && (root.applications.items[index - 1]?.pinned || index === 1)
                        canActivate: root.canActivate(app)
                        hovered: !dragArea.dragging && dragArea.hoveredIndex === index
                        held: dragArea.sourceIndex === index && (!dragArea.moved || dragArea.dragging)
                        z: dragArea.dragging && dragArea.sourceIndex === index ? 1 : 0
                        transform: Translate { x: dragArea.shiftFor(slot.index) }
                        showHints: !root.pinMenu.visible && !dragArea.pressed
                        hint: root.hintFor(app)
                        cornerRadius: dock.radius
                        hoverMargin: root.connectedFrameEnabled ? (root.dockGeometry.bodySize - root.dockGeometry.cutoutSize) / 2
                            : Math.max(2, dock.border.width)
                        onActivationRequested: root.activate(app)
                        onMenuRequested: {
                            const center = slot.mapToItem(root.contentItem, slot.iconCenterX, 0);
                            root.pinMenu.showFor(root, app, center.x);
                        }
                    }
                }
            }

            DockPinDragArea {
                id: dragArea
                viewport: dockViewport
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
