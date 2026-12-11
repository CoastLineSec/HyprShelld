pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Shape {
    id: root

    required property bool muted
    required property color ink
    implicitWidth: 24
    implicitHeight: 24

    ShapePath {
        fillColor: "transparent"
        strokeColor: root.ink
        strokeWidth: 1.9
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg {
            path: root.muted
                ? "M8.5 5.5 C9.3 1.3 15.5 2 15.5 6 V10 M8.5 10 V11.5 Q8.5 15 12 15 Q13.2 15 14 14.4 M5 10.5 V11 C5 17.7 12 20.5 16.6 16.5 M18.3 14 Q19 12.2 19 10.5 M12 18.5 V21 M8.5 21 H15.5 M2.8 2.8 L21.2 21.2"
                : "M8.5 6 A3.5 3.5 0 0 1 15.5 6 V11.5 A3.5 3.5 0 0 1 8.5 11.5 Z M5 10.5 V11 A7 7 0 0 0 19 11 V10.5 M12 18 V21 M8.5 21 H15.5"
        }
    }
}
