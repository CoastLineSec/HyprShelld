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
    readonly property bool contrast: ControlMetrics.highContrast
    readonly property color sun: contrast ? ink : Qt.hsla(ShellTheme.warning.hslHue, 1, 0.52, 1)
    readonly property color rain: contrast ? ink : ShellTheme.appAccent("Weather")
    readonly property color cloud: contrast ? ink : Qt.hsla(rain.hslHue, 0.95, 0.56, 1)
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
        x: parent.width * (root.partly ? 0.34 : 0.5) - 12
        y: parent.height * (root.partly ? 0.39 : 0.5) - 12
        scale: Math.min(parent.width, parent.height) / 24 * (root.partly ? 0.62 : 0.89)
        Stroke {
            strokeWidth: 0
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                y1: 2; y2: 22
                GradientStop { position: 0; color: root.contrast ? root.ink : root.night
                    ? ShellTheme.appAccent("Calculator") : Qt.hsla(root.sun.hslHue + 0.05, 1, 0.65, 1) }
                GradientStop { position: 1; color: root.night ? root.ink : root.sun }
            }
            PathSvg {
                path: root.night
                    ? "M17 16A10 10 0 0 1 8 3A9.5 9.5 0 1 0 21 15A10 10 0 0 1 17 16Z"
                    : "M1 12A11 11 0 1 1 23 12A11 11 0 1 1 1 12Z"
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
            strokeColor: !root.kind ? ShellTheme.onSurfaceMuted : root.contrast ? ShellTheme.canvas : "transparent"
            fillGradient: LinearGradient {
                y1: root.partly ? 7 : 0; y2: root.partly ? 21 : 15
                GradientStop { position: 0; color: !root.kind ? "transparent" : root.contrast ? root.ink
                    : Qt.hsla(root.rain.hslHue, 0.92, 0.74, 1) }
                GradientStop { position: 1; color: !root.kind ? "transparent" : root.cloud }
            }
            PathSvg {
                path: !root.kind ? "M3 16H9 M14 16H21 M3 12A5 5 0 0 1 7 8 A6 6 0 0 1 18 9 A4 4 0 0 1 22 12"
                    : root.partly ? "M8 21A4.2 4.2 0 0 1 8 12.6A5.6 5.6 0 0 1 19 13A4 4 0 0 1 19 21Z"
                    : root.kind === "cloudy" ? "M6 20A4.5 4.5 0 0 1 6 11A6 6 0 0 1 18 12A4 4 0 0 1 18 20Z"
                    : "M6 14A4.5 4.5 0 0 1 6 5.5A6.5 6.5 0 0 1 18 7A3.5 3.5 0 0 1 18 14Z"
            }
        }
        Stroke {
            strokeColor: root.kind === "storm" ? root.sun
                : root.kind === "fog" ? root.ink : root.cloud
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
