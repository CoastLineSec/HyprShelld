pragma Singleton

import QtQuick

QtObject {
    readonly property int railThickness: 16
    readonly property int innerRadius: 23

    readonly property int widgetPanelWidth: 224
    readonly property int widgetPanelHeight: 88

    readonly property int notificationCenterWidth: 352
    readonly property int notificationCenterHeight: 360

    readonly property int dockIconSize: 42
    readonly property int dockPadding: 8
    readonly property int dockShoulderRadius: 23
    readonly property int dockCrestRadius: 2 * dockPadding
    readonly property int dockBodySize: dockIconSize + 2 * dockPadding
    readonly property int dockItemStep: dockIconSize + dockPadding
    function dockWidth(extraItems: int): int {
        return dockBodySize + extraItems * dockItemStep;
    }

    function visibleDockWidth(itemCount: int, outputWidth: real, inset: real): int {
        const available = Math.max(0, Math.floor(outputWidth - 2 * inset));
        return Math.min(dockWidth(Math.max(0, itemCount - 1)), available);
    }

    // Dockd paints the icon and its pressed/hover state through this opening.
    readonly property int dockCutoutSize: dockIconSize + 4

    readonly property color surfaceColor: Qt.rgba(
        ShellTheme.card.r, ShellTheme.card.g, ShellTheme.card.b, 1
    )
}
