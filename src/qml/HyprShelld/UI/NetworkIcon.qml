pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Shape {
    id: root

    required property string kind
    property int strength: -1
    readonly property bool connected: kind === "wifi" || kind === "ethernet" || kind === "other"
    readonly property color ink: connected ? ShellTheme.primary : ShellTheme.onSurfaceMuted
    readonly property string statusText: {
        switch (kind) {
        case "wifi": return qsTr("Wi-Fi");
        case "ethernet": return qsTr("Ethernet");
        case "other": return qsTr("Connected");
        case "disconnected": return qsTr("Disconnected");
        default: return qsTr("Network status unavailable");
        }
    }

    implicitWidth: 24
    implicitHeight: 24
    Accessible.ignored: true

    component Stroke: ShapePath {
        strokeColor: root.ink
        strokeWidth: 2
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
    }

    Stroke {
        PathSvg {
            objectName: "networkGlyphPath"
            path: {
                switch (root.kind) {
                case "wifi":
                    // An outlined fan identifies Wi-Fi when the provider has no signal reading.
                    return root.strength < 0 ? "M2 8 Q12 0.5 22 8 L12 20 Z"
                        : "M11.7 19 H12.3 M8.5 15 Q12 12 15.5 15";
                case "ethernet": return "M6 3 H18 V12 L15 15 V18 H9 V15 L6 12 Z M9 7 V10 M12 7 V10 M15 7 V10 M12 18 V22";
                case "other": return "M7.5 14.5 L6 16 A3 3 0 0 0 10 20 L14 16 A3 3 0 0 0 14 12 M16.5 9.5 L18 8 A3 3 0 0 0 14 4 L10 8 A3 3 0 0 0 10 12";
                case "disconnected": return "M3 3 L21 21 M8 7 Q15 4 21 10 M4 10 Q5 9 6 9 M6 13 Q8 11 10 11 M9 16 Q12 13 15 16 M11.7 19 H12.3";
                default: return "M12 2 A10 10 0 1 1 11.99 2 M9 9 A3 3 0 1 1 14 11 Q12 12 12 14 M12 17 V17.2";
                }
            }
        }
    }
    Stroke {
        strokeColor: root.strength >= 35 ? root.ink : ShellTheme.outlineStrong
        PathSvg { path: root.kind === "wifi" && root.strength >= 0 ? "M5.5 11.5 Q12 6.5 18.5 11.5" : "" }
    }
    Stroke {
        strokeColor: root.strength >= 70 ? root.ink : ShellTheme.outlineStrong
        PathSvg { path: root.kind === "wifi" && root.strength >= 0 ? "M2 8 Q12 0.5 22 8" : "" }
    }
}
