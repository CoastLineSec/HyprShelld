pragma ComponentBehavior: Bound

import QtQuick
import "FrameOutlinePath.js" as Outline

Item {
    id: root

    property string barEdge: "top"
    property string dockEdge: "bottom"
    property bool dockAttached: false
    required property int barHeight
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property bool hasDock: false
    property DockGeometry dockGeometry: FrameGeometry.defaultDock
    property int dockWidth: dockGeometry.bodySize
    readonly property var opening: Outline.openingMetrics(width, height, barHeight, railThickness, innerRadius,
        hasDock ? FrameGeometry.relativeEdge(barEdge, dockEdge) : "", dockAttached, dockWidth, dockGeometry.bodySize,
        FrameGeometry.dockShoulderRadius)
    property BarWidgetPopout popout: null
    property string attachment: "right"
    property bool requestedOpen: false
    property bool reducedMotion: false
    property string appName: ""
    property string summary: ""
    property string body: ""
    property string actionToken: ""
    property string dismissToken: actionToken
    property list<string> actionLabels: []
    signal actionRequested(string token, int index)
    signal dismissRequested(string token)
    readonly property bool actionable: !!actionToken && actionLabels.length > 0
    readonly property bool showActions: actionable && upright.planeItem.height >= 76 && upright.planeItem.width >= 210
    readonly property bool dismissOnly: !actionable && !!dismissToken && upright.planeItem.width >= 44
        && upright.planeItem.height >= 36
    // Only the row of controls is interactive. The rest of the banner remains click-through.
    readonly property rect actionRect: (showActions || dismissOnly) && requestedOpen && progress === 1
        ? Qt.rect(choices.x, choices.y, choices.width, choices.height) : Qt.rect(0, 0, 0, 0)
    readonly property int noticeWidth: actionable ? FrameGeometry.notificationCenterWidth : FrameGeometry.widgetPanelWidth
    readonly property int noticeHeight: actionable ? 126 : FrameGeometry.widgetPanelHeight
    readonly property int preferredPanelWidth: motion.stacked ? popout.alongExtent
        : FrameGeometry.vertical(barEdge) ? noticeHeight : noticeWidth
    readonly property int preferredPanelHeight: FrameGeometry.vertical(barEdge) ? noticeWidth : noticeHeight
    readonly property real progress: motion.progress
    readonly property bool belowOtherSlot: motion.widgetVisible && root.popout.attachment !== attachment
        && Outline.needsSecondRow(opening, innerRadius, root.popout.anchorX,
            root.popout.attachment, attachment, root.popout.alongExtent)
    readonly property rect panelRect: Qt.rect(panel.x, panel.y, panel.width, panel.height)

    QtObject {
        id: motion
        property real progress: 0
        property bool ready: false
        readonly property rect area: Outline.cornerArea(root.opening, root.preferredPanelWidth, root.innerRadius)
        readonly property bool widgetVisible: !!root.popout?.connectedFrame && root.popout.panelRect.height > 0
        readonly property bool stacked: widgetVisible && root.popout.attachment === root.attachment
        readonly property int panelWidth: {
            const available = Outline.cornerWidth(area.width, root.preferredPanelWidth, root.innerRadius);
            if (!widgetVisible || stacked || root.belowOtherSlot)
                return available;
            // Preserve both shoulders and the centered widget's hit area.
            const widget = root.popout.panelRect;
            const gap = root.attachment === "left" ? widget.left - area.left : area.right - widget.right;
            return Math.max(0, Math.min(available, Math.floor(gap - root.popout.shoulderRadius - 16)));
        }
        readonly property int offset: stacked || root.belowOtherSlot ? root.popout.panelRect.height : 0
    }

    NumberAnimation {
        id: travel
        target: motion
        property: "progress"
        easing.type: Easing.InOutCubic
    }

    function updateMotion() {
        if (!motion.ready)
            return;
        travel.stop();
        const goal = requestedOpen ? 1 : 0;
        if (reducedMotion || progress === goal) {
            motion.progress = goal;
            return;
        }
        travel.from = progress;
        travel.to = goal;
        travel.duration = Math.max(1, Math.round(240 * Math.abs(goal - progress)));
        travel.start();
    }

    Component.onCompleted: {
        motion.ready = true;
        updateMotion();
    }
    onRequestedOpenChanged: updateMotion()
    onReducedMotionChanged: updateMotion()

    Item {
        id: panel
        objectName: "frameNotificationBody"
        x: root.attachment === "left" ? motion.area.left : motion.area.right - width
        y: motion.area.top + motion.offset
        width: motion.panelWidth
        height: width > 0 ? Math.round(Math.min(root.preferredPanelHeight,
            Math.max(0, motion.area.height - motion.offset)) * motion.progress) : 0
        visible: height > 0
        clip: true

        EdgePlane {
            id: upright
            anchors.fill: parent
            edge: root.barEdge
            inverse: true
        }

        Image {
            id: appMark
            parent: upright.planeItem
            source: ShellTheme.notificationIcon(root.appName)
            visible: status === Image.Ready && parent.width >= 240
            opacity: details.opacity
            x: 12
            y: details.y
            width: 34
            height: width
            mipmap: true
        }
        Column {
            parent: upright.planeItem
            readonly property int textHeight: parent.height - (root.showActions ? 40 : 0)
            y: Math.max(0, Math.round((textHeight - height) / 2))
            id: details
            x: appMark.visible ? 56 : 12
            width: Math.max(0, parent.width - 12 - x - (root.dismissOnly ? 32 : 0))
            spacing: 2
            opacity: Math.max(0, (motion.progress - 0.45) / 0.55)

            Text {
                width: parent.width
                text: root.appName
                visible: text.length > 0 && details.textHeight >= 64
                color: ShellTheme.onSurfaceMuted
                font.family: ShellTheme.fontFamily
                font.pixelSize: 11
                elide: Text.ElideRight
                textFormat: Text.PlainText
                maximumLineCount: 1
            }
            Text {
                width: parent.width
                text: root.summary
                visible: text.length > 0
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.weight: Font.DemiBold
                font.pixelSize: 14
                elide: Text.ElideRight
                textFormat: Text.PlainText
                maximumLineCount: 1
            }
            Text {
                width: parent.width
                text: root.body
                visible: text.length > 0 && details.textHeight >= 39
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 13
                wrapMode: Text.Wrap
                maximumLineCount: details.textHeight >= 58 ? 2 : 1
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        NotificationActions {
            id: choices

            parent: upright.planeItem
            x: root.dismissOnly ? parent.width - width - 8 : 12
            y: root.dismissOnly ? 6 : parent.height - height - 10
            width: root.dismissOnly ? 28 : Math.max(0, parent.width - 24)
            withDismiss: true
            token: root.dismissOnly ? root.dismissToken : root.actionToken
            labels: root.actionLabels
            visible: root.showActions || root.dismissOnly
            enabled: visible && root.requestedOpen && root.progress === 1
            opacity: details.opacity
            onInvoked: (token, index) => root.actionRequested(token, index)
            onDismissed: token => root.dismissRequested(token)
        }
    }
}
