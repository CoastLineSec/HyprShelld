pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property var firewall
    signal networkRequested()

    objectName: "firewallSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    readonly property bool ready: firewall.state === "ready"
    readonly property bool editable: ready && !firewall.busy && !!zone
    readonly property bool hasZoneDetails: ready || (firewall.state === "locked" && firewall.zones.length > 0)
    readonly property var zone: firewall.zones.find(entry => entry.name === firewall.selectedZone)
    readonly property var zoneChoices: firewall.zones.map(entry => ({
        name: entry.name, label: entry.name === firewall.defaultZone
            ? qsTr("%1 (default)").arg(zoneName(entry.name))
            : entry.active ? qsTr("%1 (in use)").arg(zoneName(entry.name)) : zoneName(entry.name)
    }))
    readonly property var exceptions: Array.from(new Set([
        ...firewall.runtimeServices, ...(ready ? firewall.permanentServices : [])
    ])).sort()
    readonly property var addable: firewall.availableServices.filter(name => !exceptions.includes(name))
    readonly property var serviceChoices: addable.filter(name =>
        !serviceFilter.visible || name.toLowerCase().includes(serviceFilter.text.trim().toLowerCase()))
    property string serviceToAdd: ""
    property string proposedDefault: ""
    readonly property string editZone: firewall.selectedZone
    onEditZoneChanged: {
        serviceToAdd = "";
        proposedDefault = "";
    }
    onEditableChanged: { if (!editable) proposedDefault = ""; }
    onServiceChoicesChanged: {
        if (!serviceChoices.includes(serviceToAdd))
            serviceToAdd = "";
    }

    function zoneName(name: string): string {
        return name === "hyprshelld" ? qsTr("HyprShelld Desktop") : name;
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component Heading: Caption {
        font.pixelSize: SettingsMetrics.headingSize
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
            width: Math.max(0, Math.min(scroll.availableWidth, 1028) - 2 * SettingsMetrics.pageInset)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap

            ShellButton {
                Layout.topMargin: SettingsMetrics.pageTop
                objectName: "firewallBack"
                text: qsTr("Back to Network")
                onClicked: root.networkRequested()
            }
            RowLayout {
                Layout.fillWidth: true
                Heading {
                    text: qsTr("Firewall")
                    color: ShellTheme.onBackground
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                }
                ShellButton {
                    objectName: "firewallRefresh"
                    text: qsTr("Refresh")
                    enabled: !root.firewall.busy
                    onClicked: root.firewall.refresh()
                }
            }
            Caption {
                objectName: "firewallProviderState"
                visible: !root.ready
                color: ShellTheme.onSurfaceMuted
                text: {
                    switch (root.firewall.state) {
                    case "loading": return qsTr("Reading firewall settings…");
                    case "locked": return qsTr("Unlock to view all saved rules and make changes.");
                    case "error": return qsTr("Couldn’t read the firewall configuration.");
                    default: return qsTr("To manage firewall rules here, install firewalld and start its system service.");
                    }
                }
            }
            ShellButton {
                objectName: "firewallUnlock"
                visible: root.firewall.state === "locked"
                enabled: !root.firewall.busy
                text: qsTr("Unlock firewall settings")
                onClicked: root.firewall.unlock()
            }
            Caption {
                objectName: "firewallError"
                visible: text.length > 0
                text: root.firewall.errorMessage
                color: ShellTheme.error
            }
            IncomingFirewallCard { Layout.fillWidth: true }
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.hasZoneDetails
                spacing: 8

                Heading { text: qsTr("Network zone") }
                ShellComboBox {
                    objectName: "firewallZones"
                    Layout.fillWidth: true
                    enabled: !root.firewall.busy
                    model: root.zoneChoices
                    textRole: "label"
                    currentIndex: root.zoneChoices.findIndex(entry => entry.name === root.editZone)
                    Accessible.name: qsTr("View firewall zone")
                    onActivated: index => root.firewall.selectedZone = root.zoneChoices[index].name
                }
                Caption {
                    objectName: "firewallBindings"
                    color: ShellTheme.onSurfaceMuted
                    text: {
                        if (!root.zone) return "";
                        const bindings = [];
                        if (root.zone.interfaces.length)
                            bindings.push(qsTr("Interfaces: %1").arg(root.zone.interfaces.join(", ")));
                        if (root.zone.sources.length)
                            bindings.push(qsTr("Sources: %1").arg(root.zone.sources.join(", ")));
                        if (root.editZone === root.firewall.defaultZone)
                            bindings.push(qsTr("Applies to connections without an assigned zone."));
                        else if (!root.zone.active)
                            bindings.push(qsTr("No active connections assigned."));
                        return bindings.join("\n");
                    }
                }
                Caption {
                    visible: root.editZone === "hyprshelld"
                    color: ShellTheme.onSurfaceMuted
                    text: qsTr("HyprShelld Desktop starts with outgoing connections, replies and DHCPv6 client traffic allowed. Its current service rules appear below.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.ready && !!root.zone && root.editZone !== root.firewall.defaultZone
                        && !root.proposedDefault
                    Caption {
                        text: qsTr("The default applies to every connection on this computer without an assigned zone.")
                        color: ShellTheme.onSurfaceMuted
                    }
                    ShellButton {
                        objectName: "firewallUseDefault"
                        text: qsTr("Use as default")
                        enabled: root.editable
                        onClicked: root.proposedDefault = root.editZone
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.editable && root.proposedDefault.length > 0
                        && root.proposedDefault !== root.firewall.defaultZone
                    Caption {
                        text: qsTr("Use %1 for all connections without an assigned zone? firewalld reloads its rules. Temporary exceptions can be lost, including remote access.")
                            .arg(root.zoneName(root.proposedDefault))
                    }
                    RowLayout {
                        ShellButton {
                            objectName: "firewallApplyDefault"
                            text: qsTr("Apply default")
                            onClicked: {
                                const zone = root.proposedDefault;
                                root.proposedDefault = "";
                                root.firewall.setDefaultZone(zone);
                            }
                        }
                        ShellButton {
                            objectName: "firewallCancelDefault"
                            text: qsTr("Cancel")
                            onClicked: root.proposedDefault = ""
                        }
                    }
                }

                Heading {
                    Layout.topMargin: 14
                    visible: root.ready || root.firewall.runtimeKnown
                    text: qsTr("Incoming services")
                }
                Caption {
                    visible: root.ready || root.firewall.runtimeKnown
                    text: qsTr("Saved rules apply after reload or restart. Existing time limits still apply to current exceptions. Ports and other rules can also allow traffic.")
                    color: ShellTheme.onSurfaceMuted
                }
                Caption {
                    visible: (root.ready || root.firewall.runtimeKnown) && root.exceptions.length === 0
                    text: root.ready ? qsTr("No named service exceptions.") : qsTr("No current named service exceptions.")
                }
                Repeater {
                    model: root.ready || root.firewall.runtimeKnown ? root.exceptions : []
                    delegate: RowLayout {
                        id: serviceRow
                        required property string modelData
                        readonly property bool live: root.firewall.runtimeServices.includes(modelData)
                        readonly property bool saved: root.firewall.permanentServices.includes(modelData)
                        Layout.fillWidth: true

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 1
                            Caption { text: serviceRow.modelData; font.weight: Font.DemiBold }
                            Caption {
                                objectName: "firewallStatus-" + serviceRow.modelData
                                color: ShellTheme.onSurfaceMuted
                                text: !root.ready ? qsTr("Allowed now")
                                    : serviceRow.live && serviceRow.saved ? qsTr("Allowed now · Saved")
                                    : serviceRow.live ? qsTr("Allowed now · Temporary") : qsTr("Saved · Currently inactive")
                            }
                        }
                        ShellButton {
                            objectName: "firewallKeep-" + serviceRow.modelData
                            visible: root.ready && (!serviceRow.live || !serviceRow.saved)
                            text: serviceRow.live ? qsTr("Save rule") : qsTr("Allow now")
                            Accessible.name: serviceRow.live ? qsTr("Save the rule for %1").arg(serviceRow.modelData)
                                : qsTr("Allow %1 now").arg(serviceRow.modelData)
                            enabled: root.editable
                            onClicked: root.firewall.setServiceAllowed(root.editZone, serviceRow.modelData, true)
                        }
                        ShellButton {
                            objectName: "firewallRemove-" + serviceRow.modelData
                            visible: root.ready
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove %1 from %2").arg(serviceRow.modelData).arg(root.zoneName(root.editZone))
                            enabled: root.editable
                            onClicked: root.firewall.setServiceAllowed(root.editZone, serviceRow.modelData, false)
                        }
                    }
                }
                SettingsSearchField {
                    id: serviceFilter
                    objectName: "firewallServiceFilter"
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    visible: root.ready && root.firewall.availableServices.length > 12
                    enabled: root.editable
                    placeholderText: qsTr("Filter services by name…")
                    Accessible.name: qsTr("Filter services by name")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    Layout.bottomMargin: 20
                    visible: root.ready
                    ShellComboBox {
                        objectName: "firewallServices"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: root.editable && root.serviceChoices.length > 0
                        model: root.serviceChoices
                        textRole: "modelData"
                        currentIndex: root.serviceChoices.indexOf(root.serviceToAdd)
                        displayText: currentIndex >= 0 ? root.serviceToAdd : root.serviceChoices.length > 0
                            ? qsTr("Choose a service…") : qsTr("No matching services")
                        Accessible.name: qsTr("Service to allow")
                        onActivated: index => root.serviceToAdd = root.serviceChoices[index]
                    }
                    ShellButton {
                        objectName: "firewallAllow"
                        text: qsTr("Allow service")
                        Accessible.description: qsTr("Allow this service now and after restart.")
                        enabled: root.editable && root.addable.includes(root.serviceToAdd)
                        onClicked: root.firewall.setServiceAllowed(root.editZone, root.serviceToAdd, true)
                    }
                }
            }
        }
    }
}
