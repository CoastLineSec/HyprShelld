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
    readonly property bool connectedFrameEnabled: ConfigClient.connectedFrameEnabled
    readonly property int edgeMargin: root.connectedFrameEnabled ? ConfigClient.frameRailThickness : 8

    required property DockApplications applications
    required property DockPinMenu pinMenu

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
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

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
        width: FrameGeometry.visibleDockWidth(root.applications.items.length, root.width, root.edgeMargin)
        height: FrameGeometry.dockBodySize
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
            height: FrameGeometry.dockCutoutSize + 4
            width: height + dock.width - dock.height
            radius: 2
            color: FrameGeometry.surfaceColor
        }

        Flickable {
            id: viewport
            anchors.fill: parent
            contentWidth: buttons.width
            contentHeight: height
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            clip: true

            WheelHandler {
                enabled: viewport.contentWidth > viewport.width
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const delta = event.pixelDelta.x || event.pixelDelta.y
                        || (event.angleDelta.x || event.angleDelta.y) / 120 * FrameGeometry.dockItemStep;
                    viewport.contentX = Math.max(0, Math.min(viewport.contentWidth - viewport.width, viewport.contentX - delta));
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
                        app: modelData
                        first: index === 0
                        last: index === root.applications.items.length - 1
                        startsRunningGroup: !app.fixed && !app.pinned && index > 0
                            && (root.applications.items[index - 1]?.pinned || index === 1)
                        canActivate: app.windows.length > 0 || (DockSettingsLauncher.available && !DockSettingsLauncher.busy)
                        showHints: !root.pinMenu.visible
                        hint: root.hintFor(app)
                        cornerRadius: dock.radius
                        hoverMargin: root.connectedFrameEnabled ? (FrameGeometry.dockBodySize - FrameGeometry.dockCutoutSize) / 2
                            : Math.max(2, dock.border.width)
                        onActivationRequested: root.activate(app)
                        onMenuRequested: {
                            const center = slot.mapToItem(root.contentItem, slot.width / 2, 0);
                            root.pinMenu.showFor(root, app, center.x);
                        }
                    }
                }
            }
        }
    }
}
