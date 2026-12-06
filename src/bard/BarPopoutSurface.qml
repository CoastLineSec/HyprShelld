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
    required property bool requestedOpen
    property bool firstFramePresented: false
    signal dismissRequested()
    signal closedCompletely()

    screen: sourceBar.screen
    color: "transparent"
    aboveWindows: true
    exclusionMode: ExclusionMode.Ignore
    anchors { top: true; left: true; right: true; bottom: true }
    surfaceFormat.opaque: false
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:bar-popout"
    // Map without taking the pointer from the invoking bar. Once presented,
    // the user can focus this panel on demand for its entire visible lifetime.
    WlrLayershell.keyboardFocus: firstFramePresented ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None

    mask: Region {
        item: popout.panelItem
        topLeftRadius: Math.round(popout.topRadius)
        topRightRadius: Math.round(popout.topRadius)
        bottomLeftRadius: Math.round(popout.bottomRadius)
        bottomRightRadius: Math.round(popout.bottomRadius)
    }

    function retireIfClosed() {
        if (!requestedOpen && popout.progress === 0)
            closedCompletely();
    }

    onRequestedOpenChanged: Qt.callLater(retireIfClosed)
    onClosed: dismissRequested()

    BarWidgetPopout {
        id: popout

        anchors.fill: parent
        requestedOpen: root.firstFramePresented && root.requestedOpen
        reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
        anchorX: root.sourceBar.sampleAnchor.x + root.sourceBar.sampleAnchor.width / 2
        anchorWidth: root.sourceBar.sampleAnchor.width
        barEdgeY: root.sourceBar.sampleBarEdge
        focus: true
        onProgressChanged: { if (progress === 0) Qt.callLater(root.retireIfClosed); }
        onDismissRequested: root.dismissRequested()
    }

    Connections {
        target: root.firstFramePresented ? null : popout.Window.window
        function onFrameSwapped() { root.firstFramePresented = true; }
    }
}
