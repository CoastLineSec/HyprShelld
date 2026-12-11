pragma ComponentBehavior: Bound

import QtQuick

// Physical alignment is shared by stacked bar widgets, including their
// unrotated contents on a side bar. Scaling a short face keeps its chosen edge.
Item {
    id: root

    property string stackAlignment: "center"
    property real horizontalInset: 0
    readonly property real alignmentFactor: stackAlignment === "left" ? 0 : stackAlignment === "right" ? 1 : 0.5
    readonly property int textAlignment: alignmentFactor === 0 ? Text.AlignLeft
        : alignmentFactor === 1 ? Text.AlignRight : Text.AlignHCenter

    function rowX(rowWidth: real): real {
        return alignmentFactor * (width - rowWidth);
    }

    x: horizontalInset + alignmentFactor * ((parent?.width ?? 0) - 2 * horizontalInset - width)
    anchors.verticalCenter: parent.verticalCenter
    anchors.alignWhenCentered: false
    transformOrigin: alignmentFactor === 0 ? Item.Left : alignmentFactor === 1 ? Item.Right : Item.Center
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
}
