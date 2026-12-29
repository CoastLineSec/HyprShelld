pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    required property NotificationPlacement placement
    readonly property var notice: placement.cornerNotice
    required property bool permitted
    required property BarSurface bar
    readonly property int gap: placement.gap
    readonly property bool left: card.fromLeft
    // Normal exclusion gives us the compositor's work area. Convert the
    // full-output popout coordinates to margins relative to that area.
    readonly property var reserved: output ? Hyprland.monitorFor(output)?.lastIpcObject?.reserved : null
    function inset(edge: string, index: int): int {
        if (bar?.edge === edge)
            return bar.visible && !bar.dynamicVisibility ? bar.outerMargin + bar.thickness + bar.inwardSpacing : 0;
        return reserved?.[index] ?? 0;
    }
    readonly property rect work: Qt.rect(inset("left", 0), inset("top", 1),
        Math.max(0, (output?.width ?? 0) - inset("left", 0) - inset("right", 2)),
        Math.max(0, (output?.height ?? 0) - inset("top", 1) - inset("bottom", 3)))
    function overlay(edge: string): int {
        return bar?.dynamicVisibility && bar.visible && bar.edge === edge ? bar.thickness + bar.outerMargin : 0;
    }
    readonly property int topInset: overlay("top")
    readonly property rect area: Qt.rect(work.x + gap + overlay("left"), work.y + gap + topInset,
        Math.max(1, work.width - 2 * gap - overlay("left") - overlay("right")),
        Math.max(1, work.height - 2 * gap - topInset - overlay("bottom")))
    readonly property size cardSize: Qt.size(Math.min(card.implicitWidth, area.width), card.implicitHeight)

    function cornerFor(source: BarSurface): string {
        const regions = source?.componentRegions;
        return card.corner(source?.edge ?? "", regions?.start ?? [], regions?.center ?? [], regions?.end ?? []);
    }

    visible: permitted && (!!notice || card.progress > 0)
    color: "transparent"
    anchors { top: true; left: root.left; right: !root.left }
    property margins offsets
    offsets.top: Math.round(placement.position.y - work.y)
    offsets.left: Math.round(placement.position.x - work.x)
    offsets.right: Math.round(work.right - placement.position.x - cardSize.width)
    margins: offsets
    required property var output
    screen: output
    implicitWidth: cardSize.width
    implicitHeight: placement.surfaceHeight
    surfaceFormat.opaque: false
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
            bounds: root.placement.blockBody ? Qt.rect(0, 0, card.width, card.height) : Qt.rect(0, 0, 0, 0)
        }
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
        width: parent.width
        height: implicitHeight
        notice: root.permitted ? root.notice : null
        reducedMotion: !root.permitted || !ControlMetrics.motionEnabled
        fromLeft: displayed?.side === "left"
        onActionRequested: (token, index) => NotificationBannerClient.invokeAction(token, index)
        onDismissRequested: token => NotificationBannerClient.dismissBanner(token)
    }
}
