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
    property bool settingsPage: false
    property string enterpriseId: ""
    readonly property var enterpriseRow: nearby.find(row => row.id === enterpriseId && row.security === "enterprise") ?? null
    property bool showHidden: false
    readonly property bool canScan: !!adapter && adapter.powered !== false && adapter.canScan !== false
    property string passwordNetworkId: ""
    readonly property var passwordNetwork: passwordNetworkId
        ? nearby.find(row => row.id === passwordNetworkId && row.security === "personal" && !row.saved && !row.connected) ?? null : null
    readonly property bool editing: !!passwordNetwork || showHidden || !!enterpriseRow
    readonly property bool busy: wifi?.busy ?? false
    property bool operationStartedHere: false

    function networkName(row): string {
        return row?.name?.trim() || qsTr("Unnamed network");
    }

    function scan() {
        if (enabled && wifi?.active && canScan && !wifi.busy)
            wifi.scan(adapterId);
    }

    // Backend discovery can deliver its first adapter before the view is ready.
    Timer { id: initialScan; interval: 0; onTriggered: root.scan() }
    onCanScanChanged: {
        if (canScan) initialScan.restart();
        else {
            passwordNetworkId = "";
            showHidden = false;
            enterpriseId = "";
        }
    }
    onAdapterIdChanged: {
        enterpriseId = "";
        showHidden = false;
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
            showHidden = false;
            enterpriseId = "";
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
        } else if (row.security === "enterprise" && !row.saved) {
            enterpriseId = row.id;
            list.positionViewAtBeginning();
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
        objectName: "wifiNetworkList"
        // Keep the gutter stable when an expanded form changes the scroll range.
        readonly property real rowWidth: Math.max(0, width - (root.settingsPage || !root.wifi ? 0 : scroll.implicitWidth + 2))
        anchors.fill: parent
        clip: true
        spacing: 3
        boundsBehavior: Flickable.StopAtBounds
        model: root.editing || !root.canScan ? [] : root.nearby
        ScrollBar.vertical: ShellScrollBar { id: scroll }

        header: ColumnLayout {
            id: header
            width: list.rowWidth
            spacing: 7

            // The list anchors its first Wi-Fi row when a delayed status or a
            // style change enlarges the summary. Keep the panel title in view
            // only when the user was already at the beginning.
            property real previousHeight: 0
            onHeightChanged: {
                const growth = height - previousHeight;
                previousHeight = height;
                if (!root.settingsPage && growth > 0 && !list.moving && list.contentY <= list.originY + growth + 0.5)
                    Qt.callLater(list.positionViewAtBeginning);
            }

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
                visible: !root.editing
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !!root.wifi && !root.editing
                Caption {
                    text: qsTr("Wi-Fi networks")
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                ShellButton {
                    objectName: "wifiScan"
                    text: qsTr("Scan")
                    enabled: root.canScan && !root.wifi?.busy
                    onClicked: root.scan()
                }
            }
            Repeater {
                model: root.editing ? [] : root.wifi?.radios ?? []
                delegate: RowLayout {
                    id: radio
                    required property var modelData
                    Layout.fillWidth: true
                    Caption {
                        Layout.minimumWidth: 0
                        text: [radio.modelData.name, radio.modelData.state].filter(value => !!value).join(" · ")
                    }
                    ShellSwitch {
                        objectName: "wifiRadio-" + radio.modelData.id
                        Accessible.name: qsTr("%1 power").arg(radio.modelData.name)
                        checked: radio.modelData.enabled
                        enabled: !!radio.modelData.canToggle && !root.busy
                        onClicked: {
                            const next = checked;
                            checked = Qt.binding(() => radio.modelData.enabled);
                            root.wifi.setRadioEnabled(radio.modelData.id, next);
                        }
                    }
                }
            }
            ShellComboBox {
                objectName: "wifiAdapter"
                Layout.fillWidth: true
                visible: root.adapters.length > 1 && !root.editing
                enabled: !root.wifi?.busy
                Accessible.name: qsTr("Wi-Fi adapter")
                model: root.adapters
                textRole: "name"
                currentIndex: root.adapters.findIndex(row => row.id === root.adapterId)
                onActivated: index => root.preferredAdapter = root.adapters[index].id
            }
            Caption {
                visible: !!root.adapter?.state && !root.editing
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
                visible: !!root.wifi && !root.editing && !root.nearby.length
                    && !root.wifi.busy && !root.wifi.error && !root.wifi.status
                text: (root.wifi?.radios ?? []).length && (root.wifi?.radios ?? []).every(radio => !radio.enabled)
                    ? qsTr("Wi-Fi is off.") : root.adapter ? qsTr("No nearby networks found.") : qsTr("No Wi-Fi adapter available.")
                color: ShellTheme.onSurfaceMuted
            }

            Loader {
                Layout.fillWidth: true
                active: root.showHidden
                visible: active
                sourceComponent: HiddenWifiForm {
                    adapterName: root.adapter?.name ?? ""
                    detectSecurity: root.adapter?.hiddenSecurityMode === "auto"
                    onCancelled: root.showHidden = false
                    onSubmitted: (ssid, security, password) => {
                        if (!root.enabled || !root.canScan || root.busy) return;
                        root.wifi.joinHidden(root.adapterId, ssid, security, password);
                        root.operationStartedHere = root.busy;
                        root.showHidden = false;
                    }
                }
            }
            Loader {
                Layout.fillWidth: true
                active: !!root.enterpriseRow
                visible: active
                sourceComponent: EnterpriseWifiForm {
                    networkName: root.networkName(root.enterpriseRow)
                    nativeProvider: root.adapterId.startsWith("iwd:")
                    saved: !!root.enterpriseRow?.saved
                    filePicker: root.settingsPage
                    onCancelled: root.enterpriseId = ""
                    onSubmitted: form => {
                        if (!root.enterpriseRow || !root.enabled || root.busy) return;
                        root.wifi.joinEnterprise(root.adapterId, root.enterpriseId, form);
                        root.operationStartedHere = root.wifi.busy;
                        if (root.operationStartedHere) root.enterpriseId = "";
                    }
                }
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

        footer: ColumnLayout {
            width: list.rowWidth
            spacing: 6
            ShellButton {
                objectName: "openHiddenNetwork"
                visible: root.canScan && !root.editing
                enabled: !root.busy
                text: qsTr("Join hidden network…")
                onClicked: {
                    root.showHidden = true;
                    list.positionViewAtBeginning();
                }
            }
            Caption {
                visible: !root.editing && (root.wifi?.wired ?? []).length > 0
                text: qsTr("Wired connections")
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Repeater {
                model: root.editing ? [] : root.wifi?.wired ?? []
                delegate: RowLayout {
                    id: wired
                    required property var modelData
                    readonly property bool disconnecting: modelData.connected || modelData.canDisconnect === true
                    Layout.fillWidth: true
                    Caption {
                        Layout.minimumWidth: 0
                        text: [wired.modelData.name, wired.modelData.state].filter(value => !!value).join(" · ")
                    }
                    ShellButton {
                        objectName: "wiredConnection-" + wired.modelData.id
                        text: wired.disconnecting ? qsTr("Disconnect") : qsTr("Connect")
                        enabled: !root.busy && (wired.disconnecting
                            ? wired.modelData.canDisconnect !== false : !!wired.modelData.canConnect)
                        Accessible.name: wired.disconnecting ? qsTr("Disconnect %1").arg(wired.modelData.name)
                            : qsTr("Connect %1").arg(wired.modelData.name)
                        onClicked: root.wifi.setWiredConnected(wired.modelData.id, !wired.disconnecting)
                    }
                }
            }
        }

        delegate: ShellItemDelegate {
            id: entry
            required property var modelData
            objectName: "wifiNetworkRow"
            width: list.rowWidth
            enabled: !root.wifi.busy && (modelData.connected || modelData.security === "open"
                || modelData.security === "personal" || modelData.security === "enterprise"
                || (modelData.saved && modelData.security === "provisioned"))
            selectedOption: modelData.connected
            readonly property string securityLabel: {
                if (modelData.connected) return qsTr("Connected · Disconnect");
                if (modelData.saved && modelData.security !== "unsupported") return qsTr("Saved · Connect");
                switch (modelData.security) {
                case "open": return qsTr("Open");
                case "personal": return qsTr("Password protected");
                case "provisioned": return qsTr("Administrator profile required");
                case "enterprise": return qsTr("Set up enterprise Wi-Fi");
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
                ShellButton {
                    visible: entry.modelData.security === "enterprise" && entry.modelData.saved
                        && !entry.modelData.connected && root.adapterId.startsWith("iwd:")
                    text: qsTr("Sign in…")
                    onClicked: { root.enterpriseId = entry.modelData.id; list.positionViewAtBeginning(); }
                }
            }
            onClicked: root.select(modelData)
        }
    }
}
