pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

PanelWindow { // qmllint disable uncreatable-type
    id: root

    property var modelData
    readonly property bool connectedFrameEnabled: Quickshell.env("HYPRSHELLD_CONNECTED_FRAME") === "1"
    readonly property int edgeMargin: root.connectedFrameEnabled ? FrameGeometry.railThickness : 8

    screen: modelData
    color: "transparent"
    aboveWindows: true
    surfaceFormat.opaque: false
    anchors { bottom: true; left: true; right: true }
    implicitHeight: dock.height + edgeMargin
    exclusionMode: root.connectedFrameEnabled ? ExclusionMode.Ignore : ExclusionMode.Auto
    WlrLayershell.layer: WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:dock"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region {
        item: dock
        topLeftRadius: dock.radius
        topRightRadius: dock.radius
        bottomLeftRadius: root.connectedFrameEnabled ? 0 : dock.radius
        bottomRightRadius: root.connectedFrameEnabled ? 0 : dock.radius
    }

    Rectangle {
        id: dock

        anchors.horizontalCenter: parent.horizontalCenter
        width: FrameGeometry.dockBodySize
        height: width
        radius: root.connectedFrameEnabled ? FrameGeometry.dockCrestRadius
            : Math.min(width / 2, ConfigClient.shellBorderRadius)
        color: root.connectedFrameEnabled ? "transparent" : ShellTheme.floating
        border.width: !root.connectedFrameEnabled && ConfigClient.shellBorderEnabled
            ? ConfigClient.shellBorderWidth : 0
        border.color: ShellTheme.shellBorder

        // The frame paints the island and its join. Overlap the aperture slightly
        // so fractional scaling and layer remapping cannot expose the desktop.
        Rectangle {
            visible: root.connectedFrameEnabled
            anchors.centerIn: parent
            width: FrameGeometry.dockCutoutSize + 4
            height: width
            radius: 2
            color: FrameGeometry.surfaceColor
        }

        HoverHandler { id: dockHover }

        AbstractButton {
            id: button

            anchors.fill: parent
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            readonly property bool canLaunch: DockSettingsLauncher.available && !DockSettingsLauncher.busy
            readonly property string hint: !DockSettingsLauncher.available
                ? qsTr("Settings launcher unavailable")
                : DockSettingsLauncher.errorText || qsTr("HyprShelld Settings")
            enabled: canLaunch
            Accessible.name: qsTr("HyprShelld Settings")
            Accessible.description: hint
            Accessible.onPressAction: DockSettingsLauncher.openSettings()
            onClicked: DockSettingsLauncher.openSettings()

            background: Rectangle {
                anchors.fill: parent
                anchors.margins: root.connectedFrameEnabled
                    ? (FrameGeometry.dockBodySize - FrameGeometry.dockCutoutSize) / 2
                    : Math.max(2, dock.border.width)
                radius: Math.max(0, dock.radius - anchors.margins)
                color: !button.canLaunch ? "transparent"
                    : button.down ? ShellTheme.surfacePressed
                    : button.hovered ? ShellTheme.surfaceHover : "transparent"
            }
            contentItem: Item {
                Image {
                    id: icon

                    anchors.centerIn: parent
                    width: FrameGeometry.dockIconSize
                    height: width
                    sourceSize.width: width
                    sourceSize.height: height
                    source: Quickshell.iconPath("preferences-system", true)
                    opacity: button.canLaunch ? 1 : 0.5
                    fillMode: Image.PreserveAspectFit
                }
                Text {
                    anchors.centerIn: parent
                    visible: icon.status !== Image.Ready
                    width: root.connectedFrameEnabled ? FrameGeometry.dockIconSize : implicitWidth
                    height: root.connectedFrameEnabled ? FrameGeometry.dockIconSize : implicitHeight
                    clip: root.connectedFrameEnabled
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "⚙"
                    font.pixelSize: FrameGeometry.dockIconSize
                    color: button.canLaunch ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                }
            }
        }
        ToolTip {
            parent: dock
            popupType: Popup.Window
            visible: dockHover.hovered
            delay: 500
            text: button.hint
            y: -implicitHeight - 4
        }
    }
}
