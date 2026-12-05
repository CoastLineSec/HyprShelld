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
    readonly property int iconSize: 42
    readonly property int dockPadding: 8
    readonly property int edgeMargin: 8

    screen: modelData
    color: "transparent"
    aboveWindows: true
    surfaceFormat.opaque: false
    anchors { bottom: true; left: true; right: true }
    implicitHeight: dock.height + edgeMargin
    exclusiveZone: implicitHeight
    WlrLayershell.layer: WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:dock"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region {
        item: dock
        radius: dock.radius
    }

    Rectangle {
        id: dock

        anchors.horizontalCenter: parent.horizontalCenter
        width: root.iconSize + 2 * root.dockPadding
        height: width
        radius: Math.min(width / 2, ConfigClient.shellBorderRadius)
        color: ShellTheme.floating
        border.width: ConfigClient.shellBorderEnabled ? ConfigClient.shellBorderWidth : 0
        border.color: ShellTheme.shellBorder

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
                anchors.margins: Math.max(2, dock.border.width)
                radius: Math.max(0, dock.radius - anchors.margins)
                color: !button.canLaunch ? "transparent"
                    : button.down ? ShellTheme.surfacePressed
                    : button.hovered ? ShellTheme.surfaceHover : "transparent"
            }
            contentItem: Item {
                Image {
                    id: icon

                    anchors.centerIn: parent
                    width: root.iconSize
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
                    text: "⚙"
                    font.pixelSize: root.iconSize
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
