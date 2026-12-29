pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import "SettingsLaunch.js" as SettingsLaunch
import HyprShelld.Client
import HyprShelld.UI

Scope {
    id: root
    required property bool desktopVisible
    readonly property int occupiedWidth: prompt.item?.visible ? prompt.item.width : 0
    readonly property int occupiedHeight: prompt.item?.visible ? prompt.item.height : 0
    readonly property string outputName: prompt.item?.screen?.name ?? ""
    IncomingFirewallClient { id: firewallService; passive: true; active: root.desktopVisible }
    IncomingFirewallRequests { id: requests; provider: firewallService; desktopVisible: root.desktopVisible }

    LazyLoader {
        id: prompt
        active: requests.canPresent && requests.presented.length > 0 && Quickshell.screens.length > 0
        PanelWindow {
            id: panel
            readonly property var row: requests.presented[0] || ({})
            readonly property bool multiple: requests.presented.length > 1
            screen: Quickshell.screens.find(s => s.name === Hyprland.focusedMonitor?.name) ?? Quickshell.screens[0]
            anchors { top: true; right: true }
            margins { top: 12; right: 12 }
            exclusionMode: ExclusionMode.Normal
            exclusiveZone: 0
            implicitWidth: Math.min(410, Math.max(220, (screen?.width ?? 430) - 24))
            implicitHeight: content.implicitHeight + 28
            color: "transparent"
            WlrLayershell.namespace: "hyprshelld:incoming-firewall"
            WlrLayershell.layer: WlrLayer.Overlay
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.OnDemand
            Rectangle {
                anchors.fill: parent
                radius: 14
                color: ShellTheme.floating
                border.color: ShellTheme.outline
                ColumnLayout {
                    id: content
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
                    Label {
                        Layout.fillWidth: true
                        text: panel.multiple ? qsTr("Apps are waiting for network access")
                            : qsTr("Allow incoming connections to %1?").arg(panel.row.name || "")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        text: requests.actionError || (panel.multiple ? qsTr("Review %1 app requests in Firewall settings.").arg(requests.presented.length)
                            : qsTr("Other devices on the %1 network could connect to this app.").arg(panel.row.zone || ""))
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }
                    RowLayout {
                        enabled: !firewallService.busy
                        ShellButton { text: qsTr("Later"); onClicked: requests.dismiss() }
                        ShellButton { visible: !panel.multiple && !requests.actionError; text: qsTr("Deny"); onClicked: requests.resolve("deny") }
                        ShellButton { visible: !panel.multiple && !requests.actionError; text: qsTr("Allow"); onClicked: requests.resolve("allow") }
                        ShellButton {
                            visible: panel.multiple || !!requests.actionError
                            text: qsTr("Review")
                            onClicked: {
                                Quickshell.execDetached(SettingsLaunch.command("settings.network.firewall", "firewall"));
                                requests.dismiss();
                            }
                        }
                    }
                }
            }
        }
    }
}
