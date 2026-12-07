pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import "FrameOutlinePath.js" as Outline

Shape {
    id: root

    property string barEdge: "top"
    property string dockEdge: "bottom"
    readonly property real along: FrameGeometry.vertical(barEdge) ? height : width
    readonly property real inward: FrameGeometry.vertical(barEdge) ? width : height
    readonly property bool oppositeDock: hasDock && FrameGeometry.relativeEdge(barEdge, dockEdge) === "bottom"
    required property int barHeight
    required property bool hasDock
    property DockGeometry dockGeometry: FrameGeometry.defaultDock
    property int dockWidth: dockGeometry.bodySize
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property BarWidgetPopout popout: null
    property FrameNotificationBanner banner: null

    readonly property string widgetSide: popout?.cornerAttached ? popout.attachment : "center"
    readonly property rect widgetRect: popout?.connectedFrame ? popout.panelRect : Qt.rect(0, 0, 0, 0)
    readonly property rect bannerRect: banner?.panelRect ?? Qt.rect(0, 0, 0, 0)
    readonly property var opening: Outline.openingMetrics(along, inward, barHeight, railThickness, innerRadius,
        oppositeDock ? dockWidth : 0, oppositeDock ? root.dockGeometry.bodySize : 0, FrameGeometry.dockShoulderRadius)
    readonly property var leftPanel: Outline.cornerPanel(widgetRect, widgetSide, bannerRect,
        banner?.attachment, "left", opening)
    readonly property var rightPanel: Outline.cornerPanel(widgetRect, widgetSide, bannerRect,
        banner?.attachment, "right", opening)
    readonly property var widgetContour: Outline.widgetContour(widgetRect, widgetSide,
        popout?.shoulderRadius ?? 0, popout?.bottomRadius ?? 0,
        widgetSide === "left" ? leftPanel : widgetSide === "right" ? rightPanel : null,
        bannerRect.height > 0 && banner?.attachment === widgetSide,
        banner?.belowOtherSlot && bannerRect.height > 0 ? bannerRect : null)

    ShapePath {
        fillColor: FrameGeometry.surfaceColor
        fillRule: ShapePath.OddEvenFill
        strokeWidth: -1
        PathSvg {
            path: Outline.onEdge(Outline.path(root.along, root.inward, root.barHeight,
                root.railThickness, root.innerRadius,
                root.oppositeDock ? root.dockWidth : 0, root.oppositeDock ? root.dockGeometry.bodySize : 0,
                FrameGeometry.dockShoulderRadius, FrameGeometry.dockCrestRadius, root.dockGeometry.cutoutSize,
                root.widgetSide === "center" ? root.widgetRect : null,
                root.popout?.shoulderRadius ?? 0, root.popout?.bottomRadius ?? 0, root.leftPanel, root.rightPanel,
                root.widgetRect, root.banner?.belowOtherSlot ? root.bannerRect : null), root.barEdge, root.width, root.height)
        }
    }

    ShapePath {
        fillColor: FrameGeometry.surfaceColor
        fillRule: ShapePath.OddEvenFill
        strokeWidth: -1
        PathSvg {
            path: root.hasDock && !root.oppositeDock && root.barEdge !== root.dockEdge
                ? Outline.dockJoin(root.width, root.height, root.dockEdge, root.railThickness,
                    root.dockWidth, root.dockGeometry.bodySize, FrameGeometry.dockShoulderRadius,
                    FrameGeometry.dockCrestRadius, root.dockGeometry.cutoutSize) : ""
        }
    }
}
