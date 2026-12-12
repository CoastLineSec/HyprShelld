pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var preference
    required property string pluginName
    spacing: 4

    Label {
        Layout.fillWidth: true
        text: {
            switch (root.preference.decision) {
            case "ask": return qsTr("Approximate location · Ask when used")
            case "deny": return qsTr("Approximate location · Denied")
            case "allow-while-using": return qsTr("Approximate location · Allowed while using this version")
            default: return root.preference.busy ? qsTr("Checking location permission…") : qsTr("Location permission unavailable")
            }
        }
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    Label {
        Layout.fillWidth: true
        visible: root.preference.failed && root.preference.decision.length > 0
        text: qsTr("Could not change this permission. Try again.")
        color: ShellTheme.errorContainerForeground
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
    }
    ShellButton {
        objectName: "locationPermissionAction"
        readonly property bool allowed: root.preference.decision === "allow-while-using"
        readonly property bool retry: root.preference.decision.length === 0
        visible: allowed || root.preference.decision === "deny" || root.preference.failed
        enabled: !root.preference.busy
        text: retry ? qsTr("Retry") : allowed ? qsTr("Revoke access") : qsTr("Ask next time")
        Accessible.name: retry ? qsTr("Retry reading the permission for %1").arg(root.pluginName)
            : allowed ? qsTr("Revoke location access for %1").arg(root.pluginName)
            : qsTr("Ask next time %1 requests location").arg(root.pluginName)
        onClicked: { if (retry) root.preference.refresh(); else root.preference.reset(); }
    }
}
