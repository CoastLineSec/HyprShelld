pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Item {
    id: root

    required property var reading
    property int size: 20
    readonly property string kind: reading?.icon ?? ""
    readonly property bool night: reading?.isDay === false
    readonly property bool clearSky: kind === "clear"
    readonly property bool partly: kind === "partly-cloudy"
    readonly property color ink: ShellTheme.onSurface
    readonly property color sun: ControlMetrics.highContrast ? ink : ShellTheme.warning
    readonly property color rain: ControlMetrics.highContrast ? ink : ShellTheme.info
    implicitWidth: size
    implicitHeight: size
    Accessible.ignored: true

    component Stroke: ShapePath {
        strokeColor: root.ink
        strokeWidth: 1.9
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
    }

    Shape {
        visible: root.clearSky || root.partly
        width: 24
        height: 24
        x: parent.width * (root.partly ? 0.63 : 0.5) - 12
        y: parent.height * (root.partly ? 0.36 : 0.5) - 12
        scale: Math.min(parent.width, parent.height) / 24 * (root.partly ? 0.71 : 1)
        Stroke {
            strokeColor: root.night ? root.ink : root.sun
            fillColor: root.night ? root.ink : root.sun
            PathSvg {
                path: root.night
                    ? "M17 16A10 10 0 0 1 8 3A9.5 9.5 0 1 0 21 15A10 10 0 0 1 17 16Z"
                    : "M7 12A5 5 0 1 1 17 12A5 5 0 1 1 7 12Z M12 1V3M12 21V23M1 12H3M21 12H23M4 4L6 6M18 18L20 20M4 20L6 18M18 6L20 4"
            }
        }
    }
    Shape {
        anchors.centerIn: parent
        width: 24
        height: 24
        scale: Math.min(parent.width, parent.height) / 24
        visible: !root.clearSky
        Stroke {
            strokeColor: root.kind ? root.ink : ShellTheme.onSurfaceMuted
            fillColor: root.partly ? ShellTheme.card : "transparent"
            PathSvg {
                path: !root.kind ? "M3 16H9 M14 16H21 M3 12A5 5 0 0 1 7 8 A6 6 0 0 1 18 9 A4 4 0 0 1 22 12"
                    : root.partly || root.kind === "cloudy" ? "M6 20A4.5 4.5 0 0 1 6 11A6 6 0 0 1 18 12A4 4 0 0 1 18 20Z"
                    : "M6 14A4.5 4.5 0 0 1 6 5.5A6.5 6.5 0 0 1 18 7A3.5 3.5 0 0 1 18 14Z"
            }
        }
        Stroke {
            strokeColor: root.kind === "storm" ? root.sun
                : root.kind === "fog" ? root.ink : root.rain
            PathSvg {
                path: {
                    switch (root.kind) {
                    case "rain": return "M7 18L5 22M13 18L11 22M19 18L17 22";
                    case "storm": return "M13 16L10 19H14L11 23";
                    case "snow": return "M5 18V18.5M9 22V22.5M13 18V18.5M17 22V22.5M20 18V18.5";
                    case "sleet": return "M7 18L5 22M12 19V20M19 18L17 22";
                    case "fog": return "M2 18H16M8 22H22";
                    default: return "";
                    }
                }
            }
        }
    }
}
