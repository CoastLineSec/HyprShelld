pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.Dock
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property DockApplications applications
    property PanelWindow sourceDock: null
    property string itemKey: ""
    property bool pinnedAtOpen: false
    property real iconCenter: 0
    property string edge: "bottom"
    readonly property bool vertical: edge === "left" || edge === "right"
    property string editedId: ""
    readonly property var app: itemKey ? applications.items.find(row => row.key === itemKey) : null
    readonly property bool full: ConfigClient.dockPinnedDesktopIds.length >= ConfigClient.maximumDockPins

    function showFor(dock: PanelWindow, target, center: real, fromEdge: string) {
        sourceDock = dock;
        edge = fromEdge;
        iconCenter = center;
        pinnedAtOpen = target.pinned;
        itemKey = target.key;
        action.forceActiveFocus();
    }

    function dismiss() {
        itemKey = "";
        sourceDock = null;
    }

    Connections {
        target: ConfigClient
        function onDockIconSizeChanged() { if (root.visible) root.dismiss(); }
        function onDockItemSpacingChanged() { if (root.visible) root.dismiss(); }
    }
    onAppChanged: { if (itemKey && (!app || app.pinned !== pinnedAtOpen)) dismiss(); }
    screen: sourceDock?.screen ?? null
    visible: !!sourceDock && !!app
    color: "transparent"
    surfaceFormat.opaque: false
    aboveWindows: true
    anchors { top: true; bottom: true; left: true; right: true }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:dock-menu"
    focusable: visible
    WlrLayershell.keyboardFocus: visible ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None

    HyprlandFocusGrab {
        windows: [root]
        active: root.visible
        onCleared: root.dismiss()
    }

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: root.dismiss()

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: root.dismiss()
        }

        Rectangle {
            id: menu
            width: Math.min(Math.max(0, root.width - 12), Math.max(148, action.implicitWidth + 12))
            height: action.implicitHeight + 12
            readonly property real dockDepth: root.vertical ? (root.sourceDock?.width ?? 0) : (root.sourceDock?.height ?? 0)
            readonly property real anchorX: root.vertical ? (root.edge === "left" ? dockDepth + 4 : root.width - dockDepth - width - 4)
                : root.iconCenter - width / 2
            readonly property real anchorY: root.vertical ? root.iconCenter - height / 2
                : (root.edge === "top" ? dockDepth + 4 : root.height - dockDepth - height - 4)
            x: Math.max(6, Math.min(root.width - width - 6, anchorX))
            y: Math.max(6, Math.min(root.height - height - 6, anchorY))
            radius: ControlMetrics.menuRadius
            color: ShellTheme.floating
            border.color: ShellTheme.outline
            border.width: 1

            ShellButton {
                id: action
                anchors.fill: parent
                anchors.margins: 6
                implicitHeight: 36
                focus: true
                hoverEnabled: true
                enabled: !!root.app?.desktopId && ConfigClient.dockPinsSupported && !ConfigClient.busy
                    && (root.app.pinned || !root.full)
                text: !root.app ? "" : !ConfigClient.dockPinsSupported ? qsTr("Dock preferences unavailable")
                    : root.app.pinned ? qsTr("Unpin from Dock")
                    : !root.app.desktopId ? qsTr("No matching installed application")
                    : root.full ? qsTr("Dock pin limit reached") : qsTr("Pin to Dock")
                Accessible.role: Accessible.MenuItem
                readonly property bool highlightedAction: enabled && (hovered || visualFocus)
                background: Rectangle {
                    radius: ControlMetrics.radius(height)
                    color: action.down ? ShellTheme.surfacePressed
                        : !action.highlightedAction ? "transparent"
                        : ControlMetrics.fluid ? ShellTheme.primary : ShellTheme.surfaceHover
                    border.color: ShellTheme.primary
                    border.width: ControlMetrics.precise && action.highlightedAction ? 1 : 0
                    Rectangle {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 3
                        height: parent.height / 2
                        radius: width / 2
                        color: ShellTheme.primary
                        visible: ControlMetrics.structured && action.highlightedAction
                    }
                }
                contentItem: Text {
                    text: action.text
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: !action.enabled ? ShellTheme.onSurfaceMuted
                        : ControlMetrics.fluid && action.highlightedAction && !action.down
                            ? ShellTheme.primaryForeground : ShellTheme.onSurface
                    font.family: ShellTheme.fontFamily
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    const app = root.app;
                    if (!app?.desktopId)
                        return;
                    root.editedId = app.desktopId;
                    if (app.pinned)
                        ConfigClient.removeDockPin(app.desktopId);
                    else
                        ConfigClient.addDockPin(app.desktopId);
                    root.dismiss();
                }
            }
        }
    }
}
