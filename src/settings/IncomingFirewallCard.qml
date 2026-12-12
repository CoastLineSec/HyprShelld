pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

ColumnLayout {
    id: root
    spacing: 8

    property var provider: service
    IncomingFirewallClient { id: service; passive: false; active: root.provider === service }
    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    Caption { text: qsTr("Incoming app connections"); font.pixelSize: 18; font.weight: Font.DemiBold }
    Caption {
        text: qsTr("Ask when a supported app opened from HyprShelld starts listening for TCP connections from other devices. Your choice applies to this network zone. Other apps follow your existing firewall rules.")
        color: ShellTheme.onSurfaceMuted
    }
    ShellSwitch {
        objectName: "incomingPermissionEnabled"
        text: qsTr("Manage incoming app connections")
        checked: !!root.provider.snapshot.enabled
        enabled: root.provider.available && !root.provider.busy
        onClicked: root.provider.setPreference("enabled", !root.provider.snapshot.enabled)
    }
    ShellSwitch {
        objectName: "incomingPermissionQuiet"
        visible: !!root.provider.snapshot.enabled
        text: qsTr("Review requests here without pop-ups")
        checked: !!root.provider.snapshot.quiet
        enabled: !root.provider.busy
        onClicked: root.provider.setPreference("quiet", !root.provider.snapshot.quiet)
    }
    Caption {
        visible: text.length > 0
        color: ShellTheme.onSurfaceMuted
        text: root.provider.error || root.provider.snapshot.error || (!root.provider.available ? qsTr("The incoming app permission service is unavailable.") : "")
    }
    Repeater {
        model: root.provider.snapshot.pending || []
        delegate: ColumnLayout {
            required property var modelData
            id: request
            Layout.fillWidth: true
            Caption { text: qsTr("%1 · %2").arg(request.modelData.name).arg(request.modelData.zone); font.weight: Font.DemiBold }
            Caption { text: qsTr("Waiting for access on TCP %1").arg(request.modelData.ports.join(", ")); color: ShellTheme.onSurfaceMuted }
            RowLayout {
                enabled: !root.provider.busy
                ShellButton { objectName: "incomingAllow-" + request.modelData.key; text: qsTr("Allow"); onClicked: root.provider.decide(request.modelData.key, "allow") }
                ShellButton { objectName: "incomingDeny-" + request.modelData.key; text: qsTr("Deny"); onClicked: root.provider.decide(request.modelData.key, "deny") }
            }
        }
    }
    Repeater {
        model: root.provider.snapshot.decisions || []
        delegate: RowLayout {
            required property var modelData
            id: rule
            Layout.fillWidth: true
            Caption {
                text: (rule.modelData.decision === "allow" ? qsTr("%1 · %2 · Allowed") : qsTr("%1 · %2 · Denied"))
                    .arg(rule.modelData.name).arg(rule.modelData.zone)
            }
            ShellButton {
                objectName: "incomingForget-" + rule.modelData.key
                text: qsTr("Forget")
                Accessible.name: qsTr("Forget the decision for %1 on %2").arg(rule.modelData.name).arg(rule.modelData.zone)
                enabled: !root.provider.busy
                onClicked: root.provider.decide(rule.modelData.key, "forget")
            }
        }
    }
    ShellButton {
        visible: !!root.provider.snapshot.enabled
        enabled: !root.provider.busy
        text: qsTr("Inspect other TCP listeners")
        onClicked: { root.inspected = true; root.provider.inspectListeners(); }
    }
    property bool inspected: false
    Caption {
        visible: !!root.provider.snapshot.enabled && root.inspected && !root.provider.busy
        text: root.provider.otherListeners.length
            ? qsTr("These ports belong to other apps or system services. Manage their incoming access with the zone service rules below.")
            : qsTr("No other network-facing TCP listeners found.")
        color: ShellTheme.onSurfaceMuted
    }
    Repeater {
        model: root.inspected && root.provider.snapshot.enabled ? root.provider.otherListeners : []
        delegate: Caption {
            required property var modelData
            text: qsTr("%1 · TCP %2 · IPv%3").arg(modelData.zone).arg(modelData.port).arg(modelData.family)
        }
    }
}
