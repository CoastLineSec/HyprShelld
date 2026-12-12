pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property var ipClient
    required property var wifi
    signal networkRequested()

    objectName: "networkIpSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    readonly property var choices: [
        ...(wifi?.wired ?? []).map(row => ({id: row.id, name: row.name, connected: row.connected,
            label: qsTr("Ethernet · %1").arg(row.name)})),
        ...(wifi?.adapters ?? []).map(row => ({id: row.id, name: row.name, connected: row.connected,
            label: qsTr("Wi-Fi · %1").arg(row.name)}))
    ]
    property string selectedId: ""
    readonly property int selectedIndex: choices.findIndex(row => row.id === selectedId)
    readonly property string phase: ipClient?.phase ?? "idle"
    readonly property bool trial: phase === "pending"
    readonly property bool working: ["loading", "applying", "keeping", "reverting"].includes(phase)
    readonly property bool editable: phase === "ready" && selectedIndex >= 0 && original !== null
    property int familyIndex: 0
    property bool reviewing: false
    property var original: null
    readonly property var proposed: ({ipv4: ipv4.values, ipv6: ipv6.values})
    readonly property var changes: changesSince(original, proposed)
    readonly property string validation: editable && changes.length > 0 ? ipClient.validate(proposed) : ""

    function choose(index: int) {
        const item = choices[index];
        if (!item || trial || working)
            return;
        selectedId = item.id;
        original = null;
        reviewing = false;
        ipClient.load(item.id, item.name);
    }
    function initialSelection() {
        if (!selectedId && choices.length && phase === "idle") {
            const connected = choices.findIndex(row => row.connected);
            choose(connected < 0 ? 0 : connected);
        }
    }
    function readProfile() {
        const current = ipClient.config;
        if (!current?.ipv4 || !current?.ipv6)
            return;
        ipv4.load(current.ipv4);
        ipv6.load(current.ipv6);
        original = JSON.parse(JSON.stringify(proposed));
        reviewing = false;
    }
    function show(value, key: string): string {
        if (key === "method")
            return value === "auto" ? qsTr("Automatic") : value === "manual" ? qsTr("Manual") : qsTr("Disabled");
        if (key === "autoDns")
            return value ? qsTr("On") : qsTr("Off");
        if (Array.isArray(value))
            return value.length ? value.join(", ") : qsTr("None");
        return value || qsTr("None");
    }
    function changesSince(before, after) {
        if (!before)
            return [];
        const fields = { method: qsTr("address assignment"), addresses: qsTr("addresses"), gateway: qsTr("gateway"),
            autoDns: qsTr("network-provided DNS"), dns: qsTr("DNS servers"), routes: qsTr("routes") };
        const changes = [];
        for (const family of ["ipv4", "ipv6"]) {
            for (const key of Object.keys(fields)) {
                if (JSON.stringify(before[family][key]) === JSON.stringify(after[family][key]))
                    continue;
                changes.push({name: qsTr("%1 %2").arg(family === "ipv4" ? qsTr("IPv4") : qsTr("IPv6")).arg(fields[key]),
                    before: show(before[family][key], key), after: show(after[family][key], key)});
            }
        }
        return changes;
    }

    Component.onCompleted: Qt.callLater(initialSelection)
    onChoicesChanged: Qt.callLater(initialSelection)
    onPhaseChanged: {
        if (phase === "ready")
            readProfile();
        else if (phase !== "applying")
            reviewing = false;
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component Heading: Caption {
        font.pixelSize: 20
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: (scroll.availableWidth - width) / 2
            width: Math.max(0, Math.min(scroll.availableWidth, 820) - 48)
            spacing: 10

            ShellButton {
                objectName: "ipBack"
                Layout.topMargin: 20
                text: qsTr("Back to Network")
                onClicked: root.networkRequested()
            }
            Heading { font.pixelSize: 28; text: qsTr("IP and DNS settings") }
            Caption { text: qsTr("Connection") }
            ShellComboBox {
                objectName: "ipConnection"
                Layout.fillWidth: true
                enabled: !root.trial && !root.working && (!root.editable || root.changes.length === 0)
                Accessible.name: qsTr("Connection to configure")
                model: root.choices
                textRole: "label"
                currentIndex: root.selectedIndex
                onActivated: index => root.choose(index)
            }
            Caption {
                visible: !root.choices.length || (!!root.selectedId && root.selectedIndex < 0)
                text: root.selectedId ? qsTr("The selected interface is no longer available.") : qsTr("No Wi-Fi or Ethernet interface is available.")
                color: ShellTheme.onSurfaceMuted
            }
            Caption {
                visible: text.length > 0
                text: root.ipClient.description
                font.weight: Font.DemiBold
            }
            Caption {
                visible: text.length > 0
                text: root.ipClient.scope
                color: ShellTheme.onSurfaceMuted
            }
            Caption {
                objectName: "ipEffectiveDns"
                visible: (root.ipClient.effectiveDns ?? []).length > 0
                text: qsTr("DNS currently in use: %1").arg((root.ipClient.effectiveDns ?? []).join(", "))
                color: ShellTheme.onSurfaceMuted
            }
            Caption {
                objectName: "ipStatus"
                visible: text.length > 0
                text: {
                    switch (root.phase) {
                    case "loading": return qsTr("Reading this connection…");
                    case "applying": return qsTr("Applying temporary settings…");
                    case "pending": return qsTr("Keep these settings? The previous configuration will be restored automatically in %n second(s).", "", root.ipClient.secondsRemaining);
                    case "keeping": return qsTr("Saving the configuration…");
                    case "reverting": return qsTr("Restoring the previous configuration…");
                    case "kept": return qsTr("The new settings have been saved.");
                    case "reverted": return qsTr("The previous configuration has been restored.");
                    case "expired": return qsTr("The confirmation period expired.");
                    default: return "";
                    }
                }
            }
            Caption {
                objectName: "ipError"
                visible: text.length > 0
                text: root.ipClient.error
                color: ShellTheme.error
            }
            RowLayout {
                visible: root.trial
                ShellButton {
                    objectName: "ipKeep"
                    text: qsTr("Keep settings")
                    highlighted: true
                    onClicked: root.ipClient.keep()
                }
                ShellButton {
                    objectName: "ipRevert"
                    text: qsTr("Revert now")
                    onClicked: root.ipClient.revert()
                }
            }
            ShellButton {
                objectName: "ipReload"
                visible: !root.trial && !root.working && (!root.editable || root.changes.length === 0) && root.selectedIndex >= 0
                text: qsTr("Reload settings")
                onClicked: root.choose(root.selectedIndex)
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.editable && !root.reviewing
                spacing: 10
                ShellChoice {
                    objectName: "ipFamily"
                    Layout.fillWidth: true
                    model: [qsTr("IPv4"), qsTr("IPv6")]
                    Accessible.name: qsTr("Address family")
                    currentIndex: root.familyIndex
                    onActivated: index => root.familyIndex = index
                }
                NetworkIpFamily {
                    id: ipv4
                    Layout.fillWidth: true
                    family: "ipv4"
                    visible: root.familyIndex === 0
                }
                NetworkIpFamily {
                    id: ipv6
                    Layout.fillWidth: true
                    family: "ipv6"
                    visible: root.familyIndex === 1
                }
                Caption {
                    objectName: "ipValidation"
                    color: ShellTheme.error
                    visible: text.length > 0
                    text: root.validation
                }
                RowLayout {
                    ShellButton {
                        objectName: "ipReview"
                        text: qsTr("Review changes")
                        enabled: root.changes.length > 0 && !root.validation
                        onClicked: root.reviewing = true
                    }
                    ShellButton {
                        objectName: "ipDiscard"
                        visible: root.changes.length > 0
                        text: qsTr("Discard edits")
                        onClicked: root.readProfile()
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.editable && root.reviewing
                Heading { text: qsTr("Review changes") }
                Repeater {
                    model: root.reviewing ? root.changes : []
                    delegate: ColumnLayout {
                        id: entry
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 2
                        Caption { text: entry.modelData.name; font.weight: Font.DemiBold }
                        Caption { text: qsTr("Current: %1").arg(entry.modelData.before); color: ShellTheme.onSurfaceMuted }
                        Caption { text: qsTr("Proposed: %1").arg(entry.modelData.after) }
                    }
                }
                Caption {
                    text: qsTr("Try the new configuration, then check your connection. The previous settings return automatically unless you choose Keep settings.")
                }
                RowLayout {
                    ShellButton {
                        objectName: "ipApply"
                        highlighted: true
                        text: qsTr("Try these settings")
                        enabled: root.editable && root.changes.length > 0 && !root.validation
                        onClicked: root.ipClient.apply(root.proposed)
                    }
                    ShellButton {
                        objectName: "ipEditAgain"
                        text: qsTr("Back to editing")
                        onClicked: root.reviewing = false
                    }
                }
            }
            Item { Layout.preferredHeight: 14 }
        }
    }
}
