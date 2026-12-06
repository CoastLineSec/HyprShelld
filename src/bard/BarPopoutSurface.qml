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
    property bool acquiredCenterFocus: false
    readonly property bool needsCenterFocus: sourceBar.notificationsOpen && requestedOpen
    readonly property bool windowActive: popout.Window.active
    onNeedsCenterFocusChanged: acquiredCenterFocus = needsCenterFocus && windowActive
    onWindowActiveChanged: { if (needsCenterFocus && windowActive) acquiredCenterFocus = true; }
    WlrLayershell.keyboardFocus: !firstFramePresented ? WlrKeyboardFocus.None
        : needsCenterFocus && !acquiredCenterFocus ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.OnDemand

    mask: Region {
        item: popout.panelItem
        topLeftRadius: Math.round(popout.topRadius)
        topRightRadius: Math.round(popout.topRadius)
        bottomLeftRadius: Math.round(popout.bottomRadius)
        bottomRightRadius: Math.round(popout.bottomRadius)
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

    BarWidgetPopout {
        id: popout

        anchors.fill: parent
        requestedOpen: root.firstFramePresented && root.requestedOpen
        reducedMotion: CompositorClient.appearanceValues["hyprland.animations.enabled"] === false
        anchorX: root.sourceBar.popoutAnchor.x + root.sourceBar.popoutAnchor.width / 2
        anchorWidth: root.sourceBar.popoutAnchor.width
        preferredPanelWidth: root.sourceBar.panelWidth
        preferredPanelHeight: root.sourceBar.panelHeight
        contentComponent: root.sourceBar.panelContent
        barEdgeY: root.sourceBar.popoutBarEdge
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
