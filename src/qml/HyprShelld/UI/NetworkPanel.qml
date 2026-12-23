pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client

FocusScope {
    id: root

    required property var network
    property var wifi: null
    property bool settingsPage: false
    property bool showSavedNetworks: false
    onSettingsPageChanged: { if (!settingsPage) showSavedNetworks = false; }
    property var displaySettings: ({})
    signal settingsRequested()
    signal trafficRequested()
    signal sharingRequested(string section)
    signal credentialsRequested()
    signal firewallRequested()
    signal ipRequested()
    focus: true

    component PanelLabel: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        color: ShellTheme.onSurface
        elide: Text.ElideRight
    }
    component DetailRow: RowLayout {
        id: row
        required property string caption
        required property string value
        Layout.fillWidth: true
        visible: value.length > 0
        PanelLabel {
            Layout.fillWidth: false
            text: row.caption
            color: ShellTheme.onSurfaceMuted
        }
        PanelLabel {
            text: row.value
            horizontalAlignment: Text.AlignRight
        }
    }

    ColumnLayout {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: root.settingsPage ? SettingsMetrics.pageTop : 14
        anchors.bottomMargin: root.settingsPage ? SettingsMetrics.pageInset : 14
        width: Math.max(0, Math.min(root.width, root.settingsPage ? 1028 : root.width)
            - (root.settingsPage ? 2 * SettingsMetrics.pageInset : 28))
        spacing: root.settingsPage ? 8 : ControlMetrics.panelGap
        WifiChooser {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.showSavedNetworks
            enabled: visible
            settingsPage: root.settingsPage
            wifi: root.wifi
            summary: connectionSummary
        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: root.settingsPage && root.showSavedNetworks
            visible: active
            sourceComponent: SavedWifiNetworks {
                wifi: root.wifi
                onBackRequested: root.showSavedNetworks = false
            }
        }
        ShellButton {
            objectName: "openNetworkSettings"
            visible: !!root.wifi && !root.settingsPage
            text: qsTr("Network Settings")
            onClicked: root.settingsRequested()
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: childrenRect.height
            visible: root.settingsPage && !root.showSavedNetworks
            spacing: 8
            ShellButton {
                objectName: "openSavedNetworks"
                text: qsTr("Saved Wi-Fi networks")
                enabled: !!root.wifi && !root.wifi.busy
                onClicked: root.showSavedNetworks = true
            }
            ShellButton {
                objectName: "openNetworkIp"
                enabled: !root.wifi?.busy
                text: qsTr("IP and DNS settings")
                onClicked: root.ipRequested()
            }
            ShellButton {
                text: qsTr("Performance and usage")
                onClicked: root.trafficRequested()
            }
            ShellButton {
                text: qsTr("VPN")
                onClicked: root.sharingRequested("vpn")
            }
            ShellButton {
                text: qsTr("Wi-Fi hotspot")
                onClicked: root.sharingRequested("hotspot")
            }
            ShellButton {
                objectName: "openNetworkCredentials"
                text: qsTr("Saved share logins")
                Accessible.description: qsTr("Manage network share passwords. Wi-Fi profiles are under Saved Wi-Fi networks.")
                onClicked: root.credentialsRequested()
            }
            ShellButton {
                objectName: "openFirewallSettings"
                enabled: !root.wifi?.busy
                text: qsTr("Firewall")
                onClicked: root.firewallRequested()
            }
        }
    }

    Component {
        id: connectionSummary
        ColumnLayout {
            spacing: root.settingsPage ? 7 : ControlMetrics.panelGap

            PanelLabel {
                visible: root.settingsPage
                text: qsTr("Network")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            BarPanelHeading {
                visible: !root.settingsPage
                standalone: true
                text: qsTr("Network")
            }
            Pane {
                Layout.fillWidth: true
                padding: root.settingsPage ? 0 : ControlMetrics.panelGap
                background: BarPanelCard {
                    objectName: "networkSummaryCard"
                    visible: !root.settingsPage
                }
                contentItem: RowLayout {
                    spacing: 10
                    NetworkIcon {
                        id: glyph
                        kind: root.network?.kind ?? "unavailable"
                        strength: root.network?.strength ?? -1
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        PanelLabel {
                            objectName: "networkConnectionName"
                            text: glyph.connected ? root.network?.connectionName ?? "" : ""
                            visible: text.length > 0
                            font.weight: Font.DemiBold
                        }
                        PanelLabel {
                            text: glyph.statusText
                            color: ShellTheme.onSurfaceMuted
                        }
                    }
                }
            }
            Loader {
                Layout.fillWidth: true
                active: !root.settingsPage && root.enabled
                    && (root.displaySettings.showTraffic === true || root.displaySettings.showUsage === true)
                visible: active
                sourceComponent: NetworkTrafficPanel {
                    interfaceName: root.network?.interfaceName ?? ""
                    displaySettings: root.displaySettings
                    active: root.enabled && visible
                }
            }
            Loader {
                Layout.fillWidth: true
                active: !root.settingsPage && root.enabled && !!root.wifi
                visible: active
                sourceComponent: NetworkSharingQuick {
                    onSettingsRequested: section => root.sharingRequested(section)
                }
            }
            NetworkPortalClient {
                id: portal
                connection: root.enabled && root.network instanceof NetworkClient ? root.network : null
            }
            ShellButton {
                visible: portal.available
                text: portal.busy ? qsTr("Cancel sign-in") : qsTr("Sign in to network")
                onClicked: portal.busy ? portal.cancel() : portal.openSignIn()
            }
            PanelLabel { visible: portal.message.length > 0; text: portal.message }
            DetailRow {
                caption: qsTr("Interface")
                value: glyph.connected ? root.network?.interfaceName ?? "" : ""
            }
            DetailRow {
                caption: qsTr("Signal strength")
                value: glyph.kind === "wifi" && glyph.strength >= 0
                    ? qsTr("%1%").arg(Number(glyph.strength).toLocaleString(Qt.locale(), "f", 0)) : ""
            }
        }
    }
}
