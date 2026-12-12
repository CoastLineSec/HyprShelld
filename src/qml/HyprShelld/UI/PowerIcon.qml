import QtQuick
import QtQuick.Shapes

Shape {
    id: root
    property color color: ShellTheme.onSurface
    implicitWidth: 18
    implicitHeight: 18
    width: implicitWidth
    height: implicitHeight
    ShapePath {
        strokeColor: root.color
        strokeWidth: 1.7
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        PathSvg { path: "M 9,1.5 V 8.4 M 5.2,3.8 A 6.5,6.5 0 1 0 12.8,3.8" }
    }
}
