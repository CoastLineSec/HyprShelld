pragma Singleton

import QtQuick

QtObject {
    function appliesToOutput(enabled: bool, selectedOutput: string, outputName: string): bool {
        return enabled && (!selectedOutput || selectedOutput === outputName);
    }

    readonly property int railThickness: 16
    readonly property int innerRadius: 23

    readonly property int widgetPanelWidth: 224
    readonly property int widgetPanelHeight: 88

    readonly property int notificationCenterWidth: 352
    readonly property int notificationCenterHeight: 360

    readonly property DockGeometry defaultDock: DockGeometry { iconSize: 42 }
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
        ShellTheme.card.r, ShellTheme.card.g, ShellTheme.card.b, 1
    )
}
