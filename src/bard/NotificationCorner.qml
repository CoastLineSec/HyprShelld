pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property var notice
    required property bool permitted
    required property BarSurface bar
    required property int firewallSpace
    readonly property int gap: 12
    readonly property bool left: card.fromLeft
    // Normal exclusion already clears reserved bars. Auto-hidden bars
    // overlay the work area and need the extra inset only while revealed.
    readonly property int overlay: bar?.dynamicVisibility && bar.visible
        ? bar.thickness + bar.outerMargin : 0
    readonly property int sideInset: bar?.edge === (left ? "left" : "right") ? overlay : 0

    function cornerFor(source: BarSurface): string {
        const regions = source?.componentRegions;
        return card.corner(source?.edge ?? "", regions?.start ?? [], regions?.center ?? [], regions?.end ?? []);
    }

    visible: permitted && (!!notice || card.progress > 0)
    color: "transparent"
    anchors { top: true; left: root.left; right: !root.left }
    property margins offsets
    offsets.top: gap + Math.max(firewallSpace, bar?.edge === "top" ? overlay : 0)
    offsets.left: gap + sideInset
    offsets.right: gap + sideInset
    margins: offsets
    required property var output
    screen: output
    implicitWidth: Math.min(card.implicitWidth, Math.max(1, (output?.width ?? 0) - sideInset - 2 * gap))
    implicitHeight: card.implicitHeight
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    WlrLayershell.namespace: "hyprshelld:notification"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    // Never acquire a full-screen input surface, even during the animation.
    component ButtonRegion: Region {
        required property rect bounds
        x: Math.round(bounds.x)
        y: Math.round(bounds.y)
        width: bounds.width
        height: bounds.height
    }
    mask: Region {
        ButtonRegion {
            readonly property Item closeButton: card.dismissButton
            bounds: card.enabled && closeButton.visible
                ? Qt.rect(closeButton.parent.x, closeButton.parent.y, closeButton.width, closeButton.height)
                : Qt.rect(0, 0, 0, 0)
        }
        ButtonRegion { bounds: card.actionRect(0) }
        ButtonRegion { bounds: card.actionRect(1) }
        ButtonRegion { bounds: card.actionRect(2) }
    }

    NotificationCard {
        id: card
        anchors.fill: parent
        notice: root.permitted ? root.notice : null
        reducedMotion: !root.permitted || !ControlMetrics.motionEnabled
        fromLeft: displayed?.side === "left"
        onActionRequested: (token, index) => NotificationBannerClient.invokeAction(token, index)
        onDismissRequested: token => NotificationBannerClient.dismissBanner(token)
    }
}
