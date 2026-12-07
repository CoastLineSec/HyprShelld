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

    readonly property int leadingInset: first ? dockGeometry.padding / 2 : 0
    readonly property int trailingInset: last ? dockGeometry.padding / 2 : 0
    width: dockGeometry.itemStep + leadingInset + trailingInset
    height: dockGeometry.bodySize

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
            radius: Math.max(0, root.cornerRadius - root.hoverMargin)
            color: !button.enabled && !root.held ? "transparent" : button.down || root.held ? ShellTheme.surfacePressed
                : root.hovered ? ShellTheme.surfaceHover : "transparent"
        }
        contentItem: Item {
            Item {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: (root.leadingInset - root.trailingInset) / 2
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
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        visible: root.startsRunningGroup
        width: 1
        height: root.dockGeometry.iconSize * 0.55
        color: ShellTheme.outline
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: (root.leadingInset - root.trailingInset) / 2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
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
        y: -implicitHeight - 4
        contentItem: Text {
            text: tip.text
            textFormat: Text.PlainText
            color: tip.palette.toolTipText
            font: tip.font
        }
    }
}
