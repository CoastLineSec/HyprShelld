pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var request
    required property string instanceId
    required property string planDigest
    required property bool foreground
    readonly property bool prompting: request.status === "prompt"

    onInstanceIdChanged: request?.close()
    onPlanDigestChanged: request?.close()
    onForegroundChanged: { if (!foreground) request?.close(); }
    onPromptingChanged: {
        if (prompting && foreground)
            deny.forceActiveFocus(Qt.OtherFocusReason);
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: root.prompting ? qsTr("HyprShelld permission") : qsTr("Approximate location")
            textFormat: Text.PlainText
            font.family: ShellTheme.fontFamily
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }

        Label {
            Layout.fillWidth: true
            visible: root.prompting
            text: qsTr("Share your approximate location with %1?")
                .arg(root.request.componentName || root.request.componentId)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: ShellTheme.onSurface
        }

        Label {
            Layout.fillWidth: true
            visible: root.prompting
            text: qsTr("Third-party plugin · %1 · v%2").arg(root.request.componentId).arg(root.request.version)
            font.pixelSize: 12
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: ShellTheme.onSurfaceMuted
            Accessible.name: text
        }

        Label {
            Layout.fillWidth: true
            readonly property string status: root.request.status
            text: {
                switch (status) {
                case "idle": return qsTr("Share a city or region with this widget.")
                case "waiting": return qsTr("Waiting for the location service…")
                case "prompt": return qsTr("The widget receives a city or region while it is open.")
                case "area": return root.request.area
                case "denied": return qsTr("Access is denied. You can change this in Settings → Components.")
                case "busy": return qsTr("Another location request is open.")
                case "expired": return qsTr("The request expired. You can ask again.")
                default: return qsTr("Approximate location is unavailable.")
                }
            }
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StaticText
        }

        Item { Layout.fillHeight: true }

        ShellButton {
            Layout.fillWidth: true
            visible: !root.prompting && root.request.status !== "denied"
            enabled: root.foreground && root.request.status !== "waiting"
            objectName: "locationRequest"
            text: qsTr("Use my approximate location")
            onClicked: root.request.begin(root.instanceId, root.planDigest)
        }

        ShellButton {
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationAllowOnce"
            text: qsTr("Allow once")
            onClicked: root.request.respond("once")
        }
        ShellButton {
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationRemember"
            text: qsTr("Allow while using this version")
            onClicked: root.request.respond("allow-while-using")
        }
        ShellButton {
            id: deny
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationDeny"
            text: qsTr("Don’t allow")
            onClicked: root.request.respond("deny")
        }
    }
}
