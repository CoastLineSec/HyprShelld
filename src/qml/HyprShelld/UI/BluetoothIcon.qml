import QtQuick
import QtQuick.Shapes

Shape {
    id: root
    property bool powered: true
    property color color: powered ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
    implicitWidth: 20
    implicitHeight: 20
    width: implicitWidth
    height: implicitHeight

    ShapePath {
        strokeColor: root.color
        strokeWidth: 1.7
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: "M 5.5,5.5 L 14.5,14.5 L 9.5,18 V 2 L 14.5,5.5 L 5.5,14.5" }
    }
    ShapePath {
        strokeColor: root.powered ? "transparent" : root.color
        strokeWidth: 1.5
        capStyle: ShapePath.RoundCap
        PathSvg { path: "M 2,2 L 18,18" }
    }
}
