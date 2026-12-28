pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import HyprShelld.UI

Item {
    id: icon
    required property string name
    property color ink: ShellTheme.accentText
    property bool link: false
    property string emblem: ""
    readonly property bool document: (name === "file" || name === "text") && height >= 40
    implicitWidth: 20
    implicitHeight: 20
    Accessible.ignored: true
    // The software shape renderer can paint outside a scrolling viewport.
    layer.enabled: GraphicsInfo.api === GraphicsInfo.Software && Screen.devicePixelRatio <= 1

    Shape {
        visible: icon.name !== "folder" && !icon.document
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: Math.min(icon.width, icon.height) / 24
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: icon.ink
            strokeWidth: ControlMetrics.highContrast ? 2.2 : 1.65
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            fillColor: "transparent"
            PathSvg {
                path: {
                    switch (icon.name) {
                    case "trash": return "M3 6H21 M9 6V3H15V6 M5 6L6 21H18L19 6 M10 10V17 M14 10V17";
                    case "home": return "M3 11L12 3L21 11V21H3Z M9 21V13H15V21";
                    case "desktop": return "M2 4H22V17H2Z M8 21H16 M12 21V17";
                    case "downloads": return "M3 15V20H21V15 M12 3V15 M7 10L12 15L17 10";
                    case "image":
                    case "pictures": return "M2 4H22V20H2Z M2 17L8 11L14 17L17 14L22 19 M15 9a1 1 0 1 0 2 0a1 1 0 1 0 -2 0";
                    case "audio":
                    case "music": return "M9 17V6L20 3V15 M9 17a3.5 3 0 1 1 -7 0a3.5 3 0 1 1 7 0 M20 15a3.5 3 0 1 1 -7 0a3.5 3 0 1 1 7 0";
                    case "video":
                    case "videos": return "M2 5H22V19H2Z M10 9L15 12L10 15Z";
                    case "drive": return "M2 14L5 5H19L22 14V20H2Z M2 14H22 M6 17H7 M10 17H11";
                    case "archive": return "M2 4H22V9H2Z M4 9V20H20V9 M10 13H14";
                    case "back": return "M15 5L8 12L15 19";
                    case "forward": return "M9 5L16 12L9 19";
                    case "up": return "M5 11L12 4L19 11 M12 4V20";
                    case "sidebar": return "M2 4H22V20H2Z M9 4V20";
                    case "grid": return "M3 3H10V10H3Z M14 3H21V10H14Z M3 14H10V21H3Z M14 14H21V21H14Z";
                    case "list": return "M3 5H5 M3 12H5 M3 19H5 M9 5H21 M9 12H21 M9 19H21";
                    case "transfers": return "M7 3V20 M2 15L7 20L12 15 M17 21V4 M12 9L17 4L22 9";
                    case "new": return "M2 18V6Q2 4 4 4H9L12 7H20Q22 7 22 9V18Q22 20 20 20H4Q2 20 2 18Z M12 10V17 M8.5 13.5H15.5";
                    case "more": return "M4 12a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M11 12a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M18 12a1 1 0 1 0 2 0a1 1 0 1 0 -2 0";
                    case "close": return "M6 6L18 18 M6 18L18 6";
                    case "pdf": return "M5 2H14L19 7V22H5Z M14 2V7H19 M8 17Q13 7 11 11T16 17H8";
                    default: return "M5 2H14L19 7V22H5Z M14 2V7H19 M8 12H16 M8 16H13";
                    }
                }
            }
        }
    }

    Loader {
        anchors.centerIn: parent
        active: icon.name === "folder"
        sourceComponent: Shape {
            width: 78
            height: 60
            scale: Math.min(icon.width / 78, icon.height / 60)
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: -1
                fillGradient: LinearGradient {
                    x1: 0; y1: 0; x2: 10; y2: 33
                    GradientStop { position: 0; color: ShellTheme.isLight ? "#50f3b3" : "#5ff8cb" }
                    GradientStop { position: 1; color: ShellTheme.isLight ? "#04b782" : "#09bd9c" }
                }
                PathSvg { path: "M0 50V8Q0 1 8 1H24C32 1 32 10 40 10H70Q78 10 78 18V50Q78 59 70 59H8Q0 59 0 50Z" }
            }
            ShapePath {
                strokeWidth: -1
                fillColor: "#008565"
                PathSvg { path: "M0 49L7 25Q10 17 18 17H78V47H0Z" }
            }
            ShapePath {
                strokeWidth: -1
                fillColor: "#f1fff9"
                PathSvg { path: "M4 42L11 25Q13 20 20 20H74V42H4Z" }
            }
            ShapePath {
                strokeWidth: ControlMetrics.highContrast ? 1 : -1
                strokeColor: icon.ink
                fillGradient: LinearGradient {
                    x1: 20; y1: 22; x2: 24; y2: 59
                    GradientStop { position: 0; color: ShellTheme.isLight ? "#4af2b0" : "#5bf7c9" }
                    GradientStop { position: 1; color: ShellTheme.isLight ? "#00a36e" : "#03b99c" }
                }
                PathSvg { path: "M0 49L10 27Q13 22 20 22H78V50Q78 59 70 59H8Q0 59 0 49Z" }
            }
            ShellGlyph {
                visible: !!icon.emblem
                name: icon.emblem
                size: 21
                color: "#006c56"
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 10
                anchors.horizontalCenterOffset: 2
            }
        }
    }

    Loader {
        anchors.centerIn: parent
        active: icon.document
        sourceComponent: Rectangle {
            width: 48
            height: 60
            scale: Math.min(icon.width / 48, icon.height / 60)
            radius: 5
            color: "#f2f5f8"
            border.color: "#ced7dc"
            Column {
                x: 7
                y: 10
                spacing: 5
                Rectangle { width: 20; height: 4; radius: 2; color: "#f6ae21" }
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        required property int index
                        width: index === 3 ? 20 : 34
                        height: 2
                        radius: 1
                        color: "#a5b3c3"
                    }
                }
            }
        }
    }

    Rectangle {
        visible: icon.link
        width: Math.max(12, icon.width * 0.42)
        height: width
        anchors.bottom: parent.bottom
        color: ShellTheme.card
        radius: width / 3
        border.color: ShellTheme.outlineStrong
        Shape {
            anchors.fill: parent
            ShapePath {
                strokeWidth: 1.6
                strokeColor: ShellTheme.onSurface
                fillColor: "transparent"
                startX: 3; startY: 9
                PathLine { x: 9; y: 3 }
                PathLine { x: 4; y: 3 }
                PathMove { x: 9; y: 3 }
                PathLine { x: 9; y: 8 }
            }
        }
    }
}
