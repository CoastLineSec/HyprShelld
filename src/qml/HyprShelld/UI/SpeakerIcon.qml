pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Shape {
    id: root

    required property real volume
    required property bool muted
    required property color ink
    implicitWidth: 24
    implicitHeight: 24

    ShapePath {
        fillColor: root.ink
        strokeWidth: -1
        PathSvg { path: "M2 9 Q2 8 3 8 H6 L11 4 Q12 3.3 12 4.8 V19.2 Q12 20.7 11 20 L6 16 H3 Q2 16 2 15 Z" }
    }
    ShapePath {
        fillColor: "transparent"
        strokeColor: root.ink
        strokeWidth: 1.9
        capStyle: ShapePath.RoundCap
        PathSvg {
            path: root.muted ? "M16 9 L22 15 M22 9 L16 15"
                : root.volume === 0 ? ""
                : root.volume < 50 ? "M16 9 Q19 12 16 15"
                : "M16 9 Q19 12 16 15 M19 5.5 Q25.5 12 19 18.5"
        }
    }
}
