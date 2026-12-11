pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var service
    required property bool preferencesBusy
    readonly property string status: service.status
    readonly property bool pending: service.busy || status === "loading" || status === "sharing"
    readonly property bool canRetry: service.enabled && (status === "different" || status === "failed")
    readonly property bool showRefresh: canRetry || status === "read-only" || status === "unavailable"
        || status === "disconnected" || service.errorText.length > 0

    objectName: "timeFormatSharingRow"
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: 6

    RowLayout {
        Layout.fillWidth: true
        spacing: 16
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 2
            Label {
                id: title
                objectName: "timeFormatSharingTitle"
                Layout.fillWidth: true
                text: qsTr("Share time format with compatible apps")
                color: ShellTheme.onSurface
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            Label {
                id: description
                objectName: "timeFormatSharingDescription"
                Layout.fillWidth: true
                text: root.service.enabled
                    ? qsTr("Only your 12-hour or 24-hour choice is shared. Turning this off leaves the apps’ current format in place.")
                    : qsTr("Share your 12-hour or 24-hour choice. Regional settings stay unchanged.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }
        ShellSwitch {
            objectName: "timeFormatSharingSwitch"
            implicitHeight: 44
            checked: root.service.enabled
            enabled: !root.pending && !root.preferencesBusy && root.status !== "disconnected"
                && (root.service.enabled || root.status === "off")
            Accessible.name: title.text
            Accessible.description: (description.text + " " + (errorLabel.text || statusLabel.text)).trim()
            onClicked: {
                root.service.setEnabled(checked);
                checked = Qt.binding(() => root.service.enabled);
            }
        }
    }

    Label {
        id: statusLabel
        objectName: "timeFormatSharingStatus"
        Layout.fillWidth: true
        text: {
            switch (root.status) {
            case "loading": return qsTr("Checking app support…");
            case "sharing": return qsTr("Sharing your hour format…");
            case "different": return qsTr("The app setting differs from HyprShelld. Share again to replace it.");
            case "failed": return qsTr("Couldn’t confirm the app setting. Your HyprShelld format is saved.");
            case "unavailable": return qsTr("The GNOME clock format setting is unavailable. You can still choose a format for HyprShelld.");
            case "read-only": return qsTr("The app clock format is read-only. You can still choose a format for HyprShelld.");
            case "disconnected": return qsTr("Reconnect or update the settings service to manage sharing.");
            default: return "";
            }
        }
        visible: text.length > 0 && !errorLabel.visible
        color: root.status === "failed" ? ShellTheme.error : ShellTheme.onSurfaceMuted
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }

    Label {
        id: errorLabel
        objectName: "timeFormatSharingError"
        Layout.fillWidth: true
        text: root.service.errorText
        textFormat: Text.PlainText
        visible: text.length > 0
        color: ShellTheme.error
        font.pixelSize: 13
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
    }

    GridLayout {
        Layout.fillWidth: true
        visible: root.showRefresh
        columns: root.width < retry.implicitWidth + refresh.implicitWidth + columnSpacing ? 1 : 2
        columnSpacing: 8
        rowSpacing: 6
        ShellButton {
            id: retry
            objectName: "timeFormatSharingRetry"
            text: qsTr("Share again")
            implicitHeight: 40
            visible: root.canRetry
            enabled: !root.pending && !root.preferencesBusy
            Accessible.description: qsTr("Replace the app setting with the hour format saved in HyprShelld.")
            onClicked: root.service.retry()
        }
        ShellButton {
            id: refresh
            objectName: "timeFormatSharingRefresh"
            text: qsTr("Refresh")
            implicitHeight: 40
            enabled: !root.pending
            Accessible.description: qsTr("Check the app clock format without changing it.")
            onClicked: root.service.refresh()
        }
    }
}
