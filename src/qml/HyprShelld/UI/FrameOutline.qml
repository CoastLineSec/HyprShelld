pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import "FrameOutlinePath.js" as Outline

Shape {
    id: root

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
    readonly property var opening: Outline.openingMetrics(width, height, barHeight, railThickness, innerRadius,
        hasDock ? dockWidth : 0, hasDock ? root.dockGeometry.bodySize : 0, FrameGeometry.dockShoulderRadius)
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
            path: Outline.path(root.width, root.height, root.barHeight,
                root.railThickness, root.innerRadius,
                root.hasDock ? root.dockWidth : 0, root.hasDock ? root.dockGeometry.bodySize : 0,
                FrameGeometry.dockShoulderRadius, FrameGeometry.dockCrestRadius, root.dockGeometry.cutoutSize,
                root.widgetSide === "center" ? root.widgetRect : null,
                root.popout?.shoulderRadius ?? 0, root.popout?.bottomRadius ?? 0, root.leftPanel, root.rightPanel,
                root.widgetRect, root.banner?.belowOtherSlot ? root.bannerRect : null)
        }
    }
}
