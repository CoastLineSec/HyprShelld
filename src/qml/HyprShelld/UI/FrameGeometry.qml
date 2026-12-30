pragma Singleton

import QtQuick

QtObject {
    readonly property int trayCellSize: 32

    function appliesToOutput(enabled: bool, selectedOutput: string, outputName: string): bool {
        return enabled && (!selectedOutput || selectedOutput === outputName);
    }

    function vertical(edge: string): bool {
        return edge === "left" || edge === "right";
    }

    // Along a bar, x increases left to right or top to bottom. Its local y
    // always points into the desktop. Input regions use the same transform.
    function screenRect(edge: string, rect: rect, width: real, height: real): rect {
        if (edge === "bottom")
            return Qt.rect(rect.x, height - rect.bottom, rect.width, rect.height);
        if (edge === "left")
            return Qt.rect(rect.y, rect.x, rect.height, rect.width);
        if (edge === "right")
            return Qt.rect(width - rect.bottom, rect.x, rect.height, rect.width);
        return rect;
    }

    // Inverse of screenRect, from output coordinates to the bar's local plane.
    function barRect(edge: string, rect: rect, width: real, height: real): rect {
        if (edge === "right")
            return Qt.rect(rect.y, width - rect.right, rect.height, rect.width);
        return screenRect(edge, rect, width, height);
    }

    // transformChange is the Quickshell TransformWatcher's binding dependency.
    // mapToItem accounts for the side widget's counter-rotation and its pivot.
    function barAnchor(layout: Item, trigger: Item, margin: point, transformChange: QtObject): rect {
        let ancestor = trigger;
        while (ancestor && ancestor !== layout)
            ancestor = ancestor.parent;
        if (!layout || ancestor !== layout || !trigger.visible || trigger.width <= 0 || trigger.height <= 0)
            return Qt.rect(0, 0, 0, 0);

        const bounds = trigger.mapToItem(layout, Qt.rect(0, 0, trigger.width, trigger.height));
        return Qt.rect(margin.x + bounds.x, margin.y + bounds.y, bounds.width, bounds.height);
    }

    function relativeEdge(barEdge: string, edge: string): string {
        if (barEdge === "bottom")
            return edge === "bottom" ? "top" : edge === "top" ? "bottom" : edge;
        if (barEdge === "left")
            return ({left: "top", right: "bottom", top: "left", bottom: "right"})[edge];
        if (barEdge === "right")
            return ({right: "top", left: "bottom", top: "left", bottom: "right"})[edge];
        return edge;
    }

    function dockLengthInset(rail: int, barThickness: int, barEdge: string, dockEdge: string): int {
        return vertical(barEdge) === vertical(dockEdge) ? rail : Math.max(rail, barThickness);
    }

    // Synchronized outer gaps leave the top to the bar. The other edges
    // already have a compositor gap, and covering windows sit flush.
    function frameBarReservation(rail: int, barThickness: int, edge: string, covering: bool,
                                 innerSpacing: int): int {
        return Math.max(rail, barThickness) + (edge === "top" && !covering ? innerSpacing : 0);
    }

    function frameDockReservation(rail: int, bodySize: int, hasDock: bool, maximized: bool, mode: string): int {
        if (!hasDock)
            return rail;
        if (maximized)
            return Math.max(rail, bodySize);
        return mode === "always" ? rail + bodySize : rail;
    }

    function cornerRadii(edge: string, tl: real, tr: real, bl: real, br: real): var {
        if (edge === "bottom")
            return [bl, br, tl, tr];
        if (edge === "left")
            return [tl, bl, tr, br];
        if (edge === "right")
            return [bl, tl, br, tr];
        return [tl, tr, bl, br];
    }

    readonly property int railThickness: 8
    readonly property int innerRadius: 19

    readonly property int widgetPanelWidth: 224
    readonly property int widgetPanelHeight: 88

    readonly property int calendarPanelWidth: 332
    readonly property int calendarPanelHeight: 324

    readonly property int audioPanelWidth: 320
    readonly property int playbackPanelHeight: 352
    readonly property int audioOutputRowHeight: 40
    function audioPanelHeight(count: int, error: bool): int {
        return 140 + audioOutputRowHeight * Math.max(1, Math.min(5, count)) + (error ? 42 : 0);
    }

    readonly property int notificationCenterWidth: 352
    readonly property int notificationCenterHeight: 360

    readonly property DockGeometry defaultDock: DockGeometry { iconSize: 48; itemSpacing: 13 }
    readonly property int dockIconSize: defaultDock.iconSize
    readonly property int dockPadding: defaultDock.padding
    readonly property int dockShoulderRadius: 23
    readonly property int dockCrestRadius: 2 * dockPadding
    readonly property int dockBodySize: defaultDock.bodySize
    readonly property int dockItemStep: defaultDock.itemStep
    function dockWidth(extraItems: int): int {
        return defaultDock.contentLength(extraItems + 1);
    }

    function visibleDockWidth(itemCount: int, outputWidth: real, inset: real): int {
        return defaultDock.visibleLength(itemCount, outputWidth, inset);
    }

    readonly property int dockCutoutSize: defaultDock.cutoutSize

    readonly property color surfaceColor: Qt.rgba(
        ShellTheme.floating.r, ShellTheme.floating.g, ShellTheme.floating.b, 1
    )
}
