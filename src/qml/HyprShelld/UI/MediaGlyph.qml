pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Shape {
    id: root
    property string symbol: "note"
    property color ink: ShellTheme.onSurface
    width: 24
    height: 24
    Accessible.ignored: true

    ShapePath {
        strokeWidth: -1
        fillColor: root.ink
        PathSvg {
            path: root.symbol === "pause" ? "M5 4h5v16H5z M14 4h5v16h-5z"
                : root.symbol === "play" ? "M6 4Q6 2 8 3L21 11Q22 12 21 13L8 21Q6 22 6 20z"
                : root.symbol === "previous" ? "M4 5h3v14H4z M20 5L8 12l12 7z"
                : root.symbol === "next" ? "M17 5h3v14h-3z M4 5l12 7-12 7z"
                : "M8 5L21 2V16C21 20 14 21 14 17C14 14 17 13 19 13V8L10 10V19C10 23 3 24 3 20C3 17 6 16 8 16Z"
        }
    }
}
