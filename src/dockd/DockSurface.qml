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
    readonly property bool connectedFrameEnabled: ConfigClient.connectedFrameEnabled
    readonly property int edgeMargin: root.connectedFrameEnabled ? ConfigClient.frameRailThickness : 8

    readonly property list<string> desktopIds: [DockSettingsLauncher.settingsDesktopId,
                                                ...ConfigClient.dockPinnedDesktopIds]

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
        width: FrameGeometry.dockWidth(root.desktopIds.length - 1)
        height: FrameGeometry.dockBodySize
        radius: root.connectedFrameEnabled ? FrameGeometry.dockCrestRadius
            : Math.min(height / 2, ConfigClient.shellBorderRadius)
        color: root.connectedFrameEnabled ? "transparent" : ShellTheme.floating
        border.width: !root.connectedFrameEnabled && ConfigClient.shellBorderEnabled
            ? ConfigClient.shellBorderWidth : 0
        border.color: ShellTheme.shellBorder

        // The frame paints the island and its join. Overlap the aperture slightly
        // so fractional scaling and layer remapping cannot expose the desktop.
        Rectangle {
            visible: root.connectedFrameEnabled
            anchors.centerIn: parent
            height: FrameGeometry.dockCutoutSize + 4
            width: height + dock.width - dock.height
            radius: 2
            color: FrameGeometry.surfaceColor
        }

        Row {
            anchors.fill: parent
            Repeater {
                model: root.desktopIds

                Item {
                    id: slot
                    required property int index
                    required property string modelData
                    readonly property bool settings: index === 0
                    readonly property int leadingInset: index === 0 ? FrameGeometry.dockPadding / 2 : 0
                    readonly property int trailingInset: index === root.desktopIds.length - 1 ? FrameGeometry.dockPadding / 2 : 0
                    // Quickshell omits the .desktop suffix. Searchd resolves the ID for activation.
                    readonly property DesktopEntry entry: settings ? null : DesktopEntries.applications.values.find(
                        desktopEntry => desktopEntry.id + ".desktop" === slot.modelData) ?? null
                    readonly property string label: settings ? qsTr("HyprShelld Settings") : entry?.name || modelData
                    readonly property string iconName: settings ? "preferences-system" : entry?.icon || ""
                    readonly property string hint: !DockSettingsLauncher.available ? qsTr("Application launcher unavailable")
                        : DockSettingsLauncher.errorDesktopId === modelData ? DockSettingsLauncher.errorText : label
                    width: FrameGeometry.dockItemStep + leadingInset + trailingInset
                    height: dock.height

                    HoverHandler { id: hover }

                    AbstractButton {
                        id: button
                        anchors.fill: parent
                        enabled: DockSettingsLauncher.available && !DockSettingsLauncher.busy
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        Accessible.name: slot.label
                        Accessible.description: slot.hint
                        Accessible.onPressAction: { if (enabled) clicked(); }
                        onClicked: {
                            if (slot.settings)
                                DockSettingsLauncher.openSettings();
                            else
                                DockSettingsLauncher.openPinnedApplication(slot.modelData);
                        }
                        background: Rectangle {
                            anchors.fill: parent
                            anchors.margins: root.connectedFrameEnabled
                                ? (FrameGeometry.dockBodySize - FrameGeometry.dockCutoutSize) / 2
                                : Math.max(2, dock.border.width)
                            radius: Math.max(0, dock.radius - anchors.margins)
                            color: !button.enabled ? "transparent" : button.down ? ShellTheme.surfacePressed
                                : button.hovered ? ShellTheme.surfaceHover : "transparent"
                        }
                        contentItem: Item {
                            Item {
                                anchors.centerIn: parent
                                anchors.horizontalCenterOffset: (slot.leadingInset - slot.trailingInset) / 2
                                width: FrameGeometry.dockIconSize
                                height: width
                                Image {
                                    id: icon
                                    anchors.fill: parent
                                    sourceSize.width: width
                                    sourceSize.height: height
                                    source: slot.iconName && !/[/:\\]/.test(slot.iconName)
                                        ? Quickshell.iconPath(slot.iconName, true) : ""
                                    opacity: button.enabled ? 1 : 0.5
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    anchors.fill: parent
                                    visible: icon.status !== Image.Ready
                                    text: slot.settings ? "⚙" : slot.label.charAt(0).toUpperCase()
                                    textFormat: Text.PlainText
                                    clip: true
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font.pixelSize: FrameGeometry.dockIconSize
                                    color: button.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                                }
                            }
                        }
                    }
                    ToolTip {
                        id: tip
                        parent: slot
                        popupType: Popup.Window
                        visible: hover.hovered
                        delay: 500
                        text: slot.hint
                        y: -implicitHeight - 4
                        contentItem: Text {
                            text: tip.text
                            textFormat: Text.PlainText
                            color: tip.palette.toolTipText
                            font: tip.font
                        }
                    }
                }
            }
        }
    }
}
