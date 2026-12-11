pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Quickshell
import HyprShelld.UI

Item {
    id: root

    required property DockGeometry dockGeometry
    required property var app
    required property bool first
    required property bool last
    required property string edge
    required property bool vertical
    required property bool startsRunningGroup
    property bool held: false
    required property bool canActivate
    required property bool hovered
    required property bool showHints
    required property int cornerRadius
    required property int hoverMargin
    required property string hint
    signal activationRequested()
    signal menuRequested()

    readonly property real leadingInset: first ? dockGeometry.padding : dockGeometry.halfGap
    readonly property real trailingInset: last ? dockGeometry.padding : dockGeometry.halfGap
    readonly property real iconCenter: leadingInset + dockGeometry.iconSize / 2
    readonly property real slotLength: leadingInset + dockGeometry.iconSize + trailingInset
    width: vertical ? dockGeometry.bodySize : slotLength
    height: vertical ? slotLength : dockGeometry.bodySize

    AbstractButton {
        id: button
        anchors.fill: parent
        enabled: root.canActivate
        focusPolicy: Qt.NoFocus
        Accessible.name: root.app.label
        Accessible.description: root.hint
        Accessible.onPressAction: { if (enabled) clicked(); }
        onClicked: root.activationRequested()
        background: Rectangle {
            anchors.fill: parent
            anchors.margins: root.hoverMargin
            radius: Math.min(Math.max(0, root.cornerRadius - root.hoverMargin),
                ControlMetrics.radius(Math.min(width, height)))
            border.width: ControlMetrics.precise && root.hovered && button.enabled ? 1 : 0
            border.color: ShellTheme.primary
            color: !button.enabled && !root.held ? "transparent" : button.down || root.held ? ShellTheme.surfacePressed
                : root.hovered ? ShellTheme.surfaceHover : "transparent"
        }
        contentItem: Item {
            Item {
                x: root.vertical ? (parent.width - width) / 2 : root.leadingInset
                y: root.vertical ? root.leadingInset : (parent.height - height) / 2
                width: root.dockGeometry.iconSize
                height: width
                Image {
                    id: icon
                    anchors.fill: parent
                    sourceSize.width: width
                    sourceSize.height: height
                    source: root.app.iconName && !/[/:\\]/.test(root.app.iconName)
                        ? Quickshell.iconPath(root.app.iconName, true) : ""
                    opacity: button.enabled ? 1 : 0.5
                    fillMode: Image.PreserveAspectFit
                }
                Text {
                    anchors.fill: parent
                    visible: icon.status !== Image.Ready
                    text: root.app.fixed ? "⚙" : root.app.label.charAt(0).toUpperCase()
                    textFormat: Text.PlainText
                    clip: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: root.dockGeometry.iconSize
                    color: button.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                }
            }
        }
    }

    Rectangle {
        x: root.vertical ? (parent.width - width) / 2 : 0
        y: root.vertical ? 0 : (parent.height - height) / 2
        visible: root.startsRunningGroup
        width: root.vertical ? root.dockGeometry.iconSize * 0.55 : 1
        height: root.vertical ? 1 : root.dockGeometry.iconSize * 0.55
        color: ShellTheme.outline
    }
    Rectangle {
        x: root.vertical ? (root.edge === "left" ? 3 : parent.width - width - 3) : root.iconCenter - width / 2
        y: root.vertical ? root.iconCenter - height / 2 : (root.edge === "top" ? 3 : parent.height - height - 3)
        visible: root.app.windows.length > 0
        width: 4
        height: 4
        radius: 2
        color: root.app.windows.some(win => win?.activated) ? ShellTheme.primary : ShellTheme.onSurface
    }

    TapHandler {
        enabled: !root.app.fixed
        acceptedButtons: Qt.RightButton
        onTapped: root.menuRequested()
    }
    ToolTip {
        id: tip
        parent: root
        popupType: Popup.Window
        visible: root.showHints && root.hovered
        delay: 500
        text: root.hint
        x: root.vertical ? (root.edge === "left" ? root.width + 4 : -implicitWidth - 4) : root.iconCenter - implicitWidth / 2
        y: root.vertical ? root.iconCenter - implicitHeight / 2 : (root.edge === "top" ? root.height + 4 : -implicitHeight - 4)
        contentItem: Text {
            text: tip.text
            textFormat: Text.PlainText
            color: tip.palette.toolTipText
            font: tip.font
        }
    }
}
