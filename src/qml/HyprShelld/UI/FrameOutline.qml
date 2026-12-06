pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import "FrameOutlinePath.js" as Outline

Shape {
    id: root

    required property int barHeight
    required property bool hasDock
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius

    ShapePath {
        fillColor: FrameGeometry.surfaceColor
        fillRule: ShapePath.OddEvenFill
        strokeWidth: -1
        PathSvg {
            path: Outline.path(root.width, root.height, root.barHeight,
                root.railThickness, root.innerRadius,
                root.hasDock ? FrameGeometry.dockBodySize : 0,
                FrameGeometry.dockShoulderRadius, FrameGeometry.dockCrestRadius, FrameGeometry.dockCutoutSize)
        }
    }
}
