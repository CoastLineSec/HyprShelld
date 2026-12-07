import QtQuick

QtObject {
    required property int iconSize

    readonly property int padding: 8
    readonly property int bodySize: iconSize + 2 * padding
    readonly property int itemStep: iconSize + padding
    // Dockd paints the icon and its pressed/hover state through this opening.
    readonly property int cutoutSize: iconSize + 4

    function contentWidth(itemCount: int): int {
        return Math.max(1, itemCount) * itemStep + padding;
    }

    function visibleWidth(itemCount: int, outputWidth: real, inset: real): int {
        const available = Math.max(0, Math.floor(outputWidth - 2 * inset));
        return Math.min(contentWidth(itemCount), available);
    }
}
