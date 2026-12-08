import QtQuick

QtObject {
    required property int iconSize
    property int itemSpacing: 8

    readonly property int standaloneMargin: 8
    readonly property int padding: 8
    readonly property int bodySize: iconSize + 2 * padding
    readonly property int itemStep: iconSize + itemSpacing
    // Between apps each hit area owns half the gap. At the ends it owns the outer padding.
    readonly property real halfGap: itemSpacing / 2
    readonly property real edgeAdjustment: padding - halfGap
    // Dockd paints the icon and its pressed/hover state through this opening.
    readonly property int cutoutSize: iconSize + 4

    function contentLength(itemCount: int): int {
        return bodySize + Math.max(0, itemCount - 1) * itemStep;
    }

    function visibleLength(itemCount: int, outputLength: real, inset: real): int {
        const available = Math.max(0, Math.floor(outputLength - 2 * inset));
        return Math.min(contentLength(itemCount), available);
    }

    function contentWidth(itemCount: int): int {
        return contentLength(itemCount);
    }

    function visibleWidth(itemCount: int, outputWidth: real, inset: real): int {
        return visibleLength(itemCount, outputWidth, inset);
    }
}
