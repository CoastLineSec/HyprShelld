pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var wifi
    required property Component summary
    property string preferredAdapter: ""
    readonly property var adapters: wifi?.adapters ?? []
    readonly property var adapter: adapters.find(row => row.id === preferredAdapter)
        ?? adapters.find(row => row.connected) ?? adapters[0] ?? null
    readonly property string adapterId: adapter?.id ?? ""
    readonly property var nearby: (wifi?.networks ?? []).filter(row => row.adapter === adapterId)
        .sort((a, b) => Number(b.connected) - Number(a.connected))
    property string passwordNetworkId: ""
    readonly property var passwordNetwork: passwordNetworkId
        ? nearby.find(row => row.id === passwordNetworkId && row.security === "personal" && !row.saved && !row.connected) ?? null : null
    readonly property bool busy: wifi?.busy ?? false
    property bool operationStartedHere: false

    function networkName(row): string {
        return row?.name?.trim() || qsTr("Unnamed network");
    }

    function scan() {
        if (enabled && wifi?.active && adapterId && !wifi.busy)
            wifi.scan(adapterId);
    }

    // Backend discovery can deliver its first adapter before the view is ready.
    Timer { id: initialScan; interval: 0; onTriggered: root.scan() }
    onAdapterIdChanged: {
        passwordNetworkId = "";
        initialScan.restart();
    }
    onNearbyChanged: {
        if (passwordNetworkId && !nearby.some(row => row.id === passwordNetworkId && row.security === "personal"
                && !row.saved && !row.connected))
            passwordNetworkId = "";
    }
    onEnabledChanged: {
        if (!enabled) {
            passwordNetworkId = "";
            if (operationStartedHere && wifi?.busy)
                wifi.cancel();
            operationStartedHere = false;
        }
    }
    Component.onDestruction: {
        if (operationStartedHere && wifi?.busy)
            wifi.cancel();
    }
    onBusyChanged: { if (!busy) operationStartedHere = false; }

    function select(row) {
        if (!enabled || !wifi?.active || wifi.busy || !row || row.adapter !== adapterId)
            return;
        if (row.connected) {
            wifi.disconnectWifi(adapterId);
            operationStartedHere = wifi.busy;
        } else if (row.security === "personal" && !row.saved) {
            passwordNetworkId = row.id;
            list.positionViewAtBeginning();
        } else if (row.security === "open" || (row.saved && row.security !== "unsupported")) {
            wifi.join(adapterId, row.id, "");
            operationStartedHere = wifi.busy;
        }
    }

    component Caption: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        spacing: 3
        boundsBehavior: Flickable.StopAtBounds
        model: root.passwordNetwork ? [] : root.nearby
        ScrollBar.vertical: ScrollBar {}

        header: ColumnLayout {
            id: header
            width: list.width
            spacing: 7

            function submit() {
                const row = root.passwordNetwork;
                if (!row || !root.enabled || !root.wifi.active || root.wifi.busy || !password.text.length)
                    return;
                root.wifi.join(root.adapterId, row.id, password.text);
                root.operationStartedHere = root.wifi.busy;
                password.clear();
                root.passwordNetworkId = "";
            }

            Loader {
                Layout.fillWidth: true
                sourceComponent: root.summary
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !!root.wifi && !root.passwordNetwork
                Caption {
                    text: qsTr("Wi-Fi networks")
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                ShellButton {
                    objectName: "wifiScan"
                    text: qsTr("Scan")
                    enabled: !!root.adapter && !root.wifi?.busy
                    onClicked: root.scan()
                }
            }
            ShellComboBox {
                objectName: "wifiAdapter"
                Layout.fillWidth: true
                visible: root.adapters.length > 1 && !root.passwordNetwork
                enabled: !root.wifi?.busy
                Accessible.name: qsTr("Wi-Fi adapter")
                model: root.adapters
                textRole: "name"
                currentIndex: root.adapters.findIndex(row => row.id === root.adapterId)
                onActivated: index => root.preferredAdapter = root.adapters[index].id
            }
            Caption {
                visible: !!root.adapter?.state && !root.passwordNetwork
                color: ShellTheme.onSurfaceMuted
                text: root.adapter ? qsTr("%1 · %2").arg(root.adapter.name).arg(root.adapter.state) : ""
            }
            Caption {
                objectName: "wifiOperationStatus"
                visible: text.length > 0
                text: root.wifi?.status ?? ""
            }
            Caption {
                objectName: "wifiError"
                visible: text.length > 0
                color: ShellTheme.error
                text: root.wifi?.error ?? ""
            }
            ShellButton {
                visible: root.operationStartedHere && !!root.wifi?.busy
                objectName: "wifiCancelOperation"
                text: qsTr("Cancel")
                onClicked: root.wifi.cancel()
            }
            Caption {
                visible: !!root.wifi && !root.passwordNetwork && !root.nearby.length
                    && !root.wifi.busy && !root.wifi.error && !root.wifi.status
                text: root.adapter ? qsTr("No nearby networks found.") : qsTr("No Wi-Fi adapter available.")
                color: ShellTheme.onSurfaceMuted
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !!root.passwordNetwork
                Caption {
                    text: qsTr("Password for %1").arg(root.networkName(root.passwordNetwork))
                    font.weight: Font.DemiBold
                }
                ShellTextField {
                    id: password
                    objectName: "wifiPassword"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Wi-Fi password")
                    onAccepted: header.submit()
                    Keys.onEscapePressed: event => {
                        root.passwordNetworkId = "";
                        event.accepted = true;
                    }
                    onVisibleChanged: {
                        if (visible)
                            Qt.callLater(() => { if (visible) forceActiveFocus(); });
                        else
                            clear();
                    }
                }
                RowLayout {
                    ShellButton {
                        objectName: "wifiConfirmJoin"
                        text: qsTr("Connect")
                        highlighted: true
                        enabled: password.text.length > 0 && !root.wifi?.busy
                        onClicked: header.submit()
                    }
                    ShellButton {
                        objectName: "wifiCancelPassword"
                        text: qsTr("Cancel")
                        onClicked: root.passwordNetworkId = ""
                    }
                }
            }
        }

        delegate: ShellItemDelegate {
            id: entry
            required property var modelData
            objectName: "wifiNetworkRow"
            width: ListView.view.width
            enabled: !root.wifi.busy && (modelData.connected || modelData.security === "open"
                || modelData.security === "personal" || (modelData.security === "enterprise" && modelData.saved))
            selectedOption: modelData.connected
            readonly property string securityLabel: {
                if (modelData.connected) return qsTr("Connected · Disconnect");
                if (modelData.saved && modelData.security !== "unsupported") return qsTr("Saved · Connect");
                switch (modelData.security) {
                case "open": return qsTr("Open");
                case "personal": return qsTr("Password protected");
                case "enterprise": return qsTr("Enterprise setup required");
                default: return qsTr("Unsupported security");
                }
            }
            Accessible.name: qsTr("%1 · %2").arg(root.networkName(modelData)).arg(securityLabel)
            contentItem: RowLayout {
                spacing: 10
                NetworkIcon {
                    kind: "wifi"
                    strength: entry.modelData.strength ?? -1
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Caption {
                        text: root.networkName(entry.modelData)
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                    }
                    Caption {
                        text: entry.securityLabel
                        font.pixelSize: 12
                        color: ShellTheme.onSurfaceMuted
                    }
                }
            }
            onClicked: root.select(modelData)
        }
    }
}
