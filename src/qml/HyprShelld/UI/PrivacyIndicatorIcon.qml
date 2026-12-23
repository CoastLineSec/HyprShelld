pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Shape {
    id: root

    required property color ink
    property string resource: "screen"
    property bool warning: false
    readonly property string glyph: warning
        ? "M10 1.5L17 4.5V10Q17 14.5 10 18.5Q3 14.5 3 10V4.5Z M10 6V10M10 13V13.2"
        : resource === "microphone"
        ? "M7 5A3 3 0 0 1 13 5V9A3 3 0 0 1 7 9Z M4 9A6 6 0 0 0 16 9 M10 15V18M7.5 18H12.5"
        : resource === "camera"
        ? "M4 4.5H11Q13 4.5 13 6.5V13.5Q13 15.5 11 15.5H4Q2 15.5 2 13.5V6.5Q2 4.5 4 4.5Z M13 8L18 5V15L13 12"
        : "M4 3H16Q18 3 18 5V12Q18 14 16 14H4Q2 14 2 12V5Q2 3 4 3Z M10 14V17M6 17H14"
    // Keep the selected tint legible even when a new wallpaper changes the surface color.
    readonly property bool outlined: Math.abs(brightness(ink) - brightness(ShellTheme.card)) < 0.28
    function brightness(c: color): real {
        return c.r * 0.299 + c.g * 0.587 + c.b * 0.114;
    }

    implicitWidth: 20
    implicitHeight: 20
    Accessible.ignored: true

    component Stroke: ShapePath {
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: root.glyph }
    }
    Stroke {
        strokeColor: root.outlined ? ShellTheme.onSurface : "transparent"
        strokeWidth: 3.2
    }
    Stroke {
        strokeColor: root.ink
        strokeWidth: 1.6
    }
}
