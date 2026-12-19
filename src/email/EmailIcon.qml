pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import HyprShelld.UI

Item {
    id: icon

    property string name: "mail"
    property color color: ShellTheme.onSurfaceMuted
    implicitWidth: 18
    implicitHeight: 18
    Accessible.ignored: true
    // Software layers help with scroll clipping at 1x but crop the top of
    // each glyph on scaled displays. Let Qt draw the paths directly there.
    layer.enabled: GraphicsInfo.api === GraphicsInfo.Software && Screen.devicePixelRatio <= 1

    Shape {
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: Math.min(icon.width, icon.height) / 24
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: icon.name === "starred" ? icon.color : "transparent"
            strokeColor: icon.color
            strokeWidth: ControlMetrics.highContrast ? 2.3 : 1.8
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: {
                    switch (icon.name) {
                    case "star":
                    case "starred": return "M12 2L15 8.6L22 9.5L16.8 14.4L18.1 21.5L12 18L5.9 21.5L7.2 14.4L2 9.5L9 8.6Z";
                    case "read": return "M2 9L12 2L22 9V19Q22 21 20 21H4Q2 21 2 19Z M2 9L12 15L22 9";
                    case "mail": return "M5 4.5H19Q22 4.5 22 7.5V16.5Q22 19.5 19 19.5H5Q2 19.5 2 16.5V7.5Q2 4.5 5 4.5Z M3 6L12 13L21 6";
                    case "inbox": return "M2 13L6 4H18L22 13V20H2Z M2 13H8L10 16H14L16 13H22";
                    case "smart": return "M3 10A7 7 0 1 1 17 10A7 7 0 1 1 3 10 M15 15L21 21 M7 10H13 M7 7H11";
                    case "reply": return "M9 4L3 10L9 16 M3 10H12Q21 10 21 20";
                    case "replyAll": return "M8 4L2 10L8 16 M14 4L8 10L14 16 M8 10H14Q22 10 22 20";
                    case "forward": return "M15 4L21 10L15 16 M21 10H12Q3 10 3 20";
                    case "snoozed": return "M21.5 12A9.5 9.5 0 1 1 2.5 12A9.5 9.5 0 1 1 21.5 12 M12 6.5V12L16 14.5";
                    case "outbox": return "M3 11V20H21V11 M3 13H8L10 16H14L16 13H21 M12 11V3 M7 8L12 3L17 8";
                    case "sent": return "M3 10L21 3L14 21L11 13Z M11 13L21 3";
                    case "drafts": return "M3 21L4 16L17 3L21 7L8 20Z M14 6L18 10";
                    case "archive": return "M3 4H21V8H3Z M5 8V20H19V8 M10 12H14";
                    case "junk": return "M12 3L22 20H2Z M12 9V13 M12 16V16.5";
                    case "trash": return "M4 6H20 M9 6V3H15V6 M6 6L7 21H17L18 6 M10 10V17 M14 10V17";
                    case "document": return "M5 2H14L19 7V22H5Z M14 2V7H19 M9 12H15 M9 16H13";
                    case "image": return "M3 4H21V20H3Z M3 17L8 12L12 16L16 11L21 17 M10 9A1.5 1.5 0 1 1 7 9A1.5 1.5 0 1 1 10 9";
                    case "attachment": return "M20 10L10 20A5 5 0 0 1 3 13L13 3A3.5 3.5 0 0 1 18 8L8 18A2 2 0 0 1 5 15L14 6";
                    default: return "M2 5H9L12 8H22V19H2Z";
                    }
                }
            }
        }
    }
}
