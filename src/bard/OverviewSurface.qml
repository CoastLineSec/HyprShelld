pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: panel
    required property var output
    required property bool permitted
    signal dismissed()
    signal selected(var target)
    readonly property bool presented: permitted && !!output && Quickshell.screens.includes(output)
    readonly property bool windowActive: contentItem.Window.active
    property bool hadFocus: false

    screen: output
    visible: presented
    color: "transparent"
    surfaceFormat.opaque: false
    anchors { top: true; right: true; bottom: true; left: true }
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    focusable: presented
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:overview"
    WlrLayershell.keyboardFocus: presented ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
    onClosed: dismissed()
    onWindowActiveChanged: {
        if (windowActive)
            hadFocus = true;
        else if (hadFocus && presented)
            dismissed();
    }
    HyprlandFocusGrab {
        windows: [panel]
        active: panel.presented
        onCleared: if (panel.presented) panel.dismissed()
    }
    OverviewGrid {
        id: grid
        anchors.fill: parent
        windows: !panel.presented ? [] : ToplevelManager.toplevels.values.filter(
            window => window && !window.parent && window.screens.includes(panel.output))
        onDismissed: panel.dismissed()
        onChosen: target => {
            if (panel.presented && target && windows.includes(target))
                panel.selected(target);
        }

        preview: Component {
            Item {
                id: thumbnail
                readonly property var slot: parent
                readonly property var windowData: panel.presented ? slot?.windowData : null
                readonly property bool canPreview: !!windowData && !windowData.parent && !windowData.minimized
                    && windowData.screens.includes(panel.output)
                readonly property string appId: windowData?.appId || ""
                readonly property var entry: !appId ? null
                    : DesktopEntries.byId(appId) || DesktopEntries.heuristicLookup(appId)
                readonly property string icon: ShellTheme.desktopIcon(entry?.id || appId)
                    || (entry?.icon ? Quickshell.iconPath(entry.icon, true) : "")
                // Request a single frame only while the window belongs to the active overview.
                // Never substitute a screen capture when the app cannot be previewed.
                ScreencopyView {
                    id: still
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height * aspect)
                    height: width / aspect
                    readonly property real aspect: sourceSize.width > 0 && sourceSize.height > 0
                        ? sourceSize.width / sourceSize.height : 1.6
                    constraintSize: Qt.size(parent.width, parent.height)
                    paintCursor: false
                    live: false
                    captureSource: thumbnail.canPreview ? thumbnail.windowData : null
                    visible: !!captureSource
                    onCaptureSourceChanged: if (captureSource) Qt.callLater(requestStill)
                    function requestStill() {
                        if (captureSource && thumbnail.canPreview && captureSource === thumbnail.windowData)
                            captureFrame();
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, parent.height * 1.6)
                    height: Math.min(parent.height, parent.width / 1.6)
                    radius: ControlMetrics.menuRadius
                    color: ShellTheme.canvas
                    border.color: ShellTheme.divider
                    visible: !thumbnail.canPreview || !still.hasContent
                    Image {
                        anchors.centerIn: parent
                        width: Math.min(parent.width, parent.height, 86) * 0.75
                        height: width
                        sourceSize: Qt.size(128, 128)
                        source: thumbnail.icon
                        fillMode: Image.PreserveAspectFit
                    }
                    ShellGlyph {
                        visible: !thumbnail.icon
                        anchors.centerIn: parent
                        name: "square"
                        size: 30
                        color: ShellTheme.onSurfaceMuted
                    }
                }
            }
        }
    }
}
