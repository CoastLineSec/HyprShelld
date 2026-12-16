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
    property bool showDetails: false
    property bool showPreferences: false
    readonly property bool profileSupported: ipClient?.config?.profile !== undefined
    readonly property bool linkDomainsSupported: ipClient?.config?.linkDomains !== undefined
    readonly property var proposed: {
        const value = {ipv4: ipv4.values, ipv6: ipv6.values};
        if (profileSupported)
            value.profile = {name: profileName.text, metered: metered.currentIndex, priority: priority.value};
        if (linkDomainsSupported)
            value.linkDomains = linkDomains.text.trim().split(/[\s,]+/).filter(Boolean);
        return value;
    }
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
        profileName.text = current.profile?.name ?? "";
        metered.currentIndex = current.profile?.metered ?? 0;
        priority.value = current.profile?.priority ?? 0;
        linkDomains.text = (current.linkDomains ?? []).join(", ");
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
            autoDns: qsTr("network-provided DNS"), dns: qsTr("DNS servers"), domains: qsTr("DNS domains"), routes: qsTr("routes") };
        const changes = [];
        for (const family of ["ipv4", "ipv6"]) {
            for (const key of Object.keys(fields)) {
                if (JSON.stringify(before[family][key]) === JSON.stringify(after[family][key]))
                    continue;
                changes.push({name: qsTr("%1 %2").arg(family === "ipv4" ? qsTr("IPv4") : qsTr("IPv6")).arg(fields[key]),
                    before: show(before[family][key], key), after: show(after[family][key], key)});
            }
        }
        for (const [key,label] of [["name",qsTr("Profile name")],["priority",qsTr("Auto-connect priority")],["metered",qsTr("Metered connection")]]) {
            if (before.profile && after.profile && before.profile[key] !== after.profile[key]) {
                const format = value => key === "metered" ? metered.textAt(value) : String(value);
                changes.push({name: label, before: format(before.profile[key]), after: format(after.profile[key])});
            }
        }
        if (JSON.stringify(before.linkDomains) !== JSON.stringify(after.linkDomains))
            changes.push({name: qsTr("DNS domains"), before: show(before.linkDomains, ""), after: show(after.linkDomains, "")});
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
    SettingsScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: (scroll.availableWidth - width) / 2
            width: Math.max(0, Math.min(scroll.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
            spacing: SettingsMetrics.sectionGap

            ShellButton {
                objectName: "ipBack"
                Layout.topMargin: SettingsMetrics.pageTop
                text: qsTr("Back to Network")
                onClicked: root.networkRequested()
            }
            Heading {
                text: qsTr("IP and DNS settings")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
            }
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
            ShellButton {
                visible: Object.keys(root.ipClient.details ?? {}).length > 0
                text: root.showDetails ? qsTr("Hide connection details") : qsTr("Show connection details")
                onClicked: root.showDetails = !root.showDetails
            }
            Repeater {
                model: root.showDetails ? [
                    ["mac", qsTr("Hardware address")], ["driver", qsTr("Driver")], ["mtu", qsTr("MTU")],
                    ["speedMbps", qsTr("Link speed (Mbit/s)")], ["addresses", qsTr("Active addresses")],
                    ["gateways", qsTr("Active gateways")], ["domains", qsTr("Active DNS domains")], ["routes", qsTr("Active routes")]
                ] : []
                delegate: Caption {
                    required property var modelData
                    readonly property var fact: root.ipClient.details?.[modelData[0]]
                    readonly property string valueText: Array.isArray(fact) ? fact.join(", ") : fact ? String(fact) : ""
                    visible: valueText.length > 0
                    text: qsTr("%1 · %2").arg(modelData[1]).arg(valueText)
                }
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
                ShellButton {
                    visible: root.profileSupported
                    text: root.showPreferences ? qsTr("Hide profile preferences") : qsTr("Edit profile preferences")
                    onClicked: root.showPreferences = !root.showPreferences
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.profileSupported && root.showPreferences
                    Caption { text: qsTr("Profile name") }
                    ShellTextField {
                        id: profileName
                        objectName: "profileName"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("Profile name")
                        selectByMouse: true
                    }
                    Caption { text: qsTr("Metered connection") }
                    ShellComboBox {
                        id: metered
                        objectName: "profileMetered"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("Metered connection")
                        model: [qsTr("Detect automatically"), qsTr("Metered"), qsTr("Unmetered")]
                    }
                    Caption { text: qsTr("Auto-connect priority") }
                    ShellSpinBox {
                        id: priority
                        objectName: "profilePriority"
                        Accessible.name: qsTr("Auto-connect priority")
                        from: -999
                        to: 999
                        editable: true
                    }
                    Caption { text: qsTr("Higher priority profiles connect first. Profile preferences are saved when you choose Keep settings."); color: ShellTheme.onSurfaceMuted }
                }
                Caption { visible: root.linkDomainsSupported; text: qsTr("DNS search and routing domains for this link") }
                ShellTextField {
                    id: linkDomains
                    objectName: "ipLinkDomains"
                    Layout.fillWidth: true
                    visible: root.linkDomainsSupported
                    Accessible.name: qsTr("DNS search and routing domains for this link")
                    placeholderText: "example.org, ~internal.example.org"
                    selectByMouse: true
                }
                Caption {
                    visible: root.linkDomainsSupported
                    text: qsTr("Use ~ for routing-only domains. systemd-resolved applies these domains to this link.")
                    color: ShellTheme.onSurfaceMuted
                }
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
