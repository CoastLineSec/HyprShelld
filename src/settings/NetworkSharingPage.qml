pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

Page {
    id: root
    objectName: "networkSharingPage"
    signal backRequested()
    property string section: "hotspot"
    property var sharingClient: nativeClient
    readonly property var providerState: sharingClient.snapshot
    readonly property var adapters: providerState.adapters ?? []
    readonly property var hotspots: providerState.hotspots ?? []
    property string selectedAdapter: ""
    property string selectedUp: ""
    readonly property var adapter: adapters.find(a => a.name === selectedAdapter) ?? adapters[0] ?? ({})
    readonly property var uplinks: (providerState.uplinks ?? []).filter(n => n !== adapter.name)
    readonly property string uplink: uplinks.includes(selectedUp) ? selectedUp : uplinks[0] ?? ""
    property string removeId: ""
    property bool reviewingStart: false
    readonly property string selectedTarget: JSON.stringify([adapter.name, adapter.index, adapter.provider, uplink])
    onSelectedTargetChanged: reviewingStart = false
    property url chosenFile
    background: Rectangle { color: ShellTheme.canvas }
    NetworkSharingClient { id: nativeClient; active: root.visible && root.sharingClient === nativeClient }
    onSectionChanged: { reviewingStart = false; removeId = ""; pass.clear(); }
    onVisibleChanged: { if (!visible) pass.clear(); }
    component Caption: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
    }
    SettingsScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: Math.max(0, Math.min(scroll.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap
            ShellButton {
                Layout.topMargin: SettingsMetrics.pageTop
                text: qsTr("Back to Network")
                onClicked: root.backRequested()
            }
            Caption {
                text: qsTr("Hotspot and VPN")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            RowLayout {
                ShellButton { text: qsTr("Hotspot"); highlighted: root.section === "hotspot"; onClicked: root.section = "hotspot" }
                ShellButton { text: qsTr("VPN"); highlighted: root.section === "vpn"; onClicked: root.section = "vpn" }
            }
            Caption { visible: text.length > 0; text: root.sharingClient.error; color: ShellTheme.error }
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === "hotspot"
                Repeater {
                    model: root.hotspots
                    delegate: ColumnLayout {
                        id: hotspotEntry
                        required property var modelData
                        Layout.fillWidth: true
                        Caption { text: qsTr("%1 is sharing %2 through %3").arg(hotspotEntry.modelData.name).arg(hotspotEntry.modelData.uplink).arg(hotspotEntry.modelData.interface) }
                        ShellButton {
                            text: qsTr("Stop hotspot"); enabled: hotspotEntry.modelData.owned && !root.sharingClient.busy
                            onClicked: root.sharingClient.stopHotspot(hotspotEntry.modelData.id)
                        }
                    }
                }
                ColumnLayout {
                    visible: root.hotspots.length === 0
                    Layout.fillWidth: true
                    Caption { text: root.adapters.length ? qsTr("Wi-Fi adapter") : qsTr("An available Wi-Fi adapter with access point support is required.") }
                    ShellComboBox {
                        visible: root.adapters.length > 0; model: root.adapters; textRole: "name"
                        currentIndex: root.adapters.findIndex(a => a.name === root.adapter.name)
                        Accessible.name: qsTr("Wi-Fi adapter for hotspot")
                        onActivated: index => { root.selectedAdapter = root.adapters[index].name; root.reviewingStart = false; }
                    }
                    Caption { text: root.uplinks.length ? qsTr("Internet connection to share") : qsTr("Connect a separate uplink before sharing this radio.") }
                    ShellComboBox {
                        visible: root.uplinks.length > 0; model: root.uplinks
                        currentIndex: root.uplinks.indexOf(root.uplink)
                        Accessible.name: qsTr("Internet connection to share")
                        onActivated: index => { root.selectedUp = root.uplinks[index]; root.reviewingStart = false; }
                    }
                    ShellTextField {
                        id: ssid; objectName: "sharingSsid"; Layout.fillWidth: true; placeholderText: qsTr("Hotspot name")
                        Accessible.name: placeholderText; onTextEdited: root.reviewingStart = false
                    }
                    ShellTextField {
                        id: pass; objectName: "sharingPassword"; Layout.fillWidth: true; echoMode: TextInput.Password
                        placeholderText: qsTr("Password (8–63 printable ASCII characters)"); Accessible.name: qsTr("Hotspot password")
                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                        onTextEdited: root.reviewingStart = false
                    }
                    Caption {
                        visible: root.reviewingStart
                        text: qsTr("Starting the hotspot disconnects any Wi-Fi connection on %1. Clients will share the IPv4 uplink %2.").arg(root.adapter.name ?? "").arg(root.uplink)
                    }
                    RowLayout {
                        ShellButton {
                            objectName: "sharingStart"
                            text: root.reviewingStart ? qsTr("Start sharing") : qsTr("Review hotspot")
                            enabled: !!root.adapter.name && !!root.uplink && ssid.text.length > 0 && pass.text.length >= 8 && !root.sharingClient.busy
                            onClicked: {
                                if (!root.reviewingStart) { root.reviewingStart = true; return; }
                                root.sharingClient.startHotspot(root.adapter, root.uplink, ssid.text, pass.text)
                                pass.clear(); root.reviewingStart = false
                            }
                        }
                        ShellButton { visible: root.reviewingStart; text: qsTr("Cancel"); onClicked: root.reviewingStart = false }
                    }
                }
            }
            ColumnLayout {
                visible: root.section === "vpn"
                Layout.fillWidth: true
                Caption { text: qsTr("Saved tunnels"); font.bold: true }
                Caption { visible: (root.providerState.tunnels ?? []).length === 0; text: qsTr("No saved VPN connections.") }
                Repeater {
                    model: root.providerState.tunnels ?? []
                    delegate: ColumnLayout {
                        id: entry
                        required property var modelData
                        Layout.fillWidth: true
                        Caption { text: entry.modelData.name + " · " + entry.modelData.provider + (entry.modelData.active ? qsTr(" · Connected") : "") }
                        RowLayout {
                            ShellButton {
                                objectName: "tunnelToggle_" + entry.modelData.id
                                text: entry.modelData.active ? qsTr("Disconnect") : qsTr("Connect")
                                enabled: !root.sharingClient.busy; onClicked: root.sharingClient.tunnelAction(entry.modelData.id, entry.modelData.active ? "down" : "up")
                                Accessible.name: text + " " + entry.modelData.name
                            }
                            ShellButton {
                                visible: !entry.modelData.active
                                objectName: "tunnelRemove_" + entry.modelData.id
                                text: root.removeId === entry.modelData.id ? qsTr("Confirm removal") : qsTr("Remove…")
                                enabled: !root.sharingClient.busy
                                onClicked: {
                                    if (root.removeId === entry.modelData.id) { root.sharingClient.tunnelAction(root.removeId, "forget"); root.removeId = ""; }
                                    else root.removeId = entry.modelData.id
                                }
                            }
                            ShellButton { visible: root.removeId === entry.modelData.id; text: qsTr("Cancel"); onClicked: root.removeId = "" }
                        }
                    }
                }
                Caption { text: qsTr("Import a WireGuard configuration"); font.bold: true }
                Caption {
                    text: root.providerState.nm ? qsTr("NetworkManager will manage the imported profile.")
                                        : root.providerState.native ? qsTr("systemd-networkd will manage the imported profile.")
                                                            : qsTr("A supported network provider is required to import a profile.")
                }
                ShellButton { text: qsTr("Choose configuration file…"); onClicked: picker.open() }
                Caption { visible: !!root.chosenFile.toString(); text: root.chosenFile.toString().split("/").pop() ?? "" }
                ShellTextField { id: label; Layout.fillWidth: true; placeholderText: qsTr("Tunnel name"); Accessible.name: placeholderText }
                ShellButton {
                    text: qsTr("Import WireGuard")
                    enabled: !!root.chosenFile.toString() && !!label.text.trim() && (root.providerState.nm || root.providerState.native) && !root.sharingClient.busy
                    onClicked: root.sharingClient.importWireGuard(root.providerState.nm ? "nm" : "native", label.text, root.chosenFile)
                }
            }
        }
    }
    FileDialog {
        id: picker; title: qsTr("Select WireGuard configuration"); nameFilters: [qsTr("WireGuard configuration (*.conf)"), qsTr("All files (*)")]
        onAccepted: {
            root.chosenFile = selectedFile
            if (!label.text) label.text = decodeURIComponent(selectedFile.toString().split("/").pop()).replace(/\.conf$/i, "")
        }
    }
}
