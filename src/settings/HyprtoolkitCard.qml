pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

// Normal sessions follow Appearance silently. Only surface a personal file
// or a synchronization problem that the user can resolve.
Frame {
    id: root

    required property var client
    readonly property var dialogState: client.status
    readonly property bool matching: dialogState.enabled === true
    readonly property bool personal: dialogState.personal === true
    readonly property string preview: dialogState.preview ?? ""
    readonly property string issue: client.errorText || dialogState.error || ""
    readonly property bool editable: !client.busy && !!dialogState.token
    readonly property bool pending: !!preview && !!dialogState.token && !dialogState.current
    property string reviewedToken: ""
    readonly property bool reviewing: !!reviewedToken && reviewedToken === dialogState.token

    objectName: "hyprtoolkitCard"
    visible: personal || !!issue || pending
    padding: 16
    background: Rectangle {
        color: ShellTheme.card
        border.color: root.issue ? ShellTheme.warningOutline : ShellTheme.outline
        radius: ControlMetrics.menuRadius
    }
    contentItem: ColumnLayout {
        spacing: 10

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.personal ? qsTr("Personal Hyprtoolkit settings") : qsTr("Hyprland dialogs")
            color: ShellTheme.onSurface
            font.pixelSize: 16
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Label {
            objectName: "hyprtoolkitStatus"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: root.issue ? ShellTheme.error : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: root.issue || (root.personal && !root.matching
                  ? qsTr("Your existing hyprtoolkit.conf is unchanged. Review the saved shell appearance before applying it to the share picker, authentication prompts and other Hyprtoolkit apps.")
                  : root.pending ? qsTr("Hyprland dialogs are waiting for the saved appearance.")
                  : qsTr("Hyprland dialogs follow Appearance. You can restore your personal settings at any time."))
        }
        Label {
            objectName: "hyprtoolkitPreview"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.reviewing && root.personal && !root.matching
            wrapMode: Text.WrapAnywhere
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            text: qsTr("HyprShelld will append a removable section to hypr/hyprtoolkit.conf and update it when your appearance changes. Your original lines stay in the file.\n\n%1").arg(root.preview.trim())
        }
        Flow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ShellButton {
                objectName: "hyprtoolkitDetails"
                text: root.reviewing ? qsTr("Hide changes") : qsTr("Review changes")
                visible: root.personal && !root.matching
                enabled: root.editable && !!root.preview
                onClicked: root.reviewedToken = root.reviewing ? "" : root.dialogState.token
            }
            ShellButton {
                objectName: "hyprtoolkitAdopt"
                text: qsTr("Use shell appearance")
                visible: root.personal && !root.matching && root.reviewing
                enabled: root.editable && !!root.preview
                onClicked: root.client.setEnabled(true)
            }
            ShellButton {
                objectName: "hyprtoolkitRestore"
                text: qsTr("Restore personal settings")
                visible: root.personal && root.matching
                enabled: root.editable
                onClicked: root.client.setEnabled(false)
            }
            ShellButton {
                objectName: "hyprtoolkitRetry"
                text: qsTr("Apply again")
                visible: root.pending && (!root.personal || root.matching)
                enabled: root.editable
                onClicked: root.client.setEnabled(true)
            }
            ShellButton {
                objectName: "hyprtoolkitRefresh"
                text: qsTr("Refresh")
                visible: !!root.issue || root.pending
                enabled: !root.client.busy
                onClicked: root.client.refresh()
            }
        }
    }
}
