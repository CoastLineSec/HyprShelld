pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    property var notice: null
    property bool reducedMotion: !ControlMetrics.motionEnabled
    property bool fromLeft: false
    property var displayed: null
    readonly property alias dismissButton: close.dismissButton
    signal actionRequested(string token, int index)
    signal dismissRequested(string token)

    // Use the bell's physical edge. A centered or missing bell uses the
    // default corner, even if this display has no bar.
    function corner(edge: string, start: list<var>, center: list<var>, end: list<var>): string {
        const bell = entry => entry.componentId === "io.github.coastlinesec.hyprshelld.notifications";
        if (edge === "left" || edge === "right")
            return start.some(bell) || center.some(bell) || end.some(bell) ? edge : "right";
        return start.some(bell) ? "left" : "right";
    }

    // The compositor can request the input region before a Repeater
    // creates its delegates. Use their shared layout, including the gaps.
    function actionRect(index: int): rect {
        if (!enabled || !choices.visible || index >= choices.labels.length)
            return Qt.rect(0, 0, 0, 0);
        return Qt.rect(choices.x + index * (choices.actionWidth + choices.spacing),
            choices.y, choices.actionWidth, choices.height);
    }

    implicitWidth: 364
    // Keep the lower outline inside the layer buffer at quarter scales.
    implicitHeight: 4 * Math.ceil((details.y + details.implicitHeight + 15
        + (choices.visible ? choices.height + 12 : 0)) / 4)
    visible: progress > 0
    enabled: !!notice && progress === 1
    property real progress: notice ? 1 : 0
    Behavior on progress {
        enabled: !root.reducedMotion
        NumberAnimation {
            duration: ControlMetrics.popupDuration
            easing.type: root.notice ? Easing.OutCubic : Easing.InCubic
        }
    }
    onNoticeChanged: {
        if (notice || progress === 0)
            displayed = notice;
    }
    onProgressChanged: { if (progress === 0 && !notice) displayed = null; }

    Rectangle {
        id: panel
        x: (root.fromLeft ? -1 : 1) * (width + 16) * (1 - root.progress)
        width: parent.width
        height: parent.height
        opacity: Math.min(1, root.progress * 2)
        radius: ControlMetrics.menuRadius
        color: ShellTheme.floating
        border.width: ControlMetrics.highContrast ? 2 : 1
        border.color: root.displayed?.critical ? ShellTheme.errorOutline : ShellTheme.outline
    }

    Image {
        id: icon
        source: ShellTheme.notificationIcon(root.displayed?.appName ?? "")
        visible: status === Image.Ready && root.width >= 260
        x: panel.x + 15
        y: 16
        width: 36
        height: 36
        mipmap: true
    }
    Column {
        id: details
        readonly property int inset: icon.visible ? 63 : 16
        x: panel.x + inset
        y: 14
        width: Math.max(0, root.width - inset - 15)
        spacing: 4
        Text {
            text: root.displayed?.appName || qsTr("Notification")
            width: Math.max(0, parent.width - 30)
            textFormat: Text.PlainText
            color: root.displayed?.critical ? ShellTheme.error : ShellTheme.onSurfaceMuted
            font { family: ShellTheme.fontFamily; pixelSize: 12; weight: Font.Medium }
            maximumLineCount: 1
            elide: Text.ElideRight
        }
        Text {
            objectName: "cardSummary"
            text: root.displayed?.summary ?? ""
            visible: text.length > 0
            width: Math.max(0, parent.width - 20)
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font { family: ShellTheme.fontFamily; pixelSize: 15; weight: Font.DemiBold }
            maximumLineCount: 1
            elide: Text.ElideRight
        }
        Text {
            objectName: "cardBody"
            text: root.displayed?.body ?? ""
            visible: text.length > 0
            width: parent.width
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font { family: ShellTheme.fontFamily; pixelSize: 13 }
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
    }
    NotificationActions {
        id: close
        x: panel.x + root.width - width - 8
        y: 7
        width: 28
        token: root.displayed?.version ?? ""
        labels: []
        withDismiss: true
        onDismissed: token => root.dismissRequested(token)
    }
    NotificationActions {
        id: choices
        x: panel.x + 14
        y: root.height - height - 13
        width: Math.max(0, root.width - 28)
        token: root.displayed?.token ?? ""
        labels: root.displayed?.actions ?? []
        banner: true
        onInvoked: (token, index) => root.actionRequested(token, index)
    }
}
