pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var client
    readonly property var dialogState: client.status
    readonly property bool matching: dialogState.enabled === true
    readonly property string preview: dialogState.preview ?? ""
    readonly property string issue: client.errorText || dialogState.error || ""
    readonly property bool available: !!dialogState.token
    readonly property bool canChange: !client.busy && available && (matching || preview.length > 0)
    readonly property bool needsUpdate: matching && !dialogState.current && !!preview && available
    property bool details: false

    function colorFor(key: string, fallback: color): color {
        const row = preview.split("\n").find(line => line.startsWith(key + " = rgb("));
        return row ? "#" + row.slice(-7, -1) : fallback;
    }

    objectName: "hyprtoolkitCard"
    padding: 18
    background: Rectangle {
        color: ShellTheme.card
        border.color: ShellTheme.outline
        radius: 16
    }
    contentItem: ColumnLayout {
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Match Hyprland dialogs")
                color: ShellTheme.onSurface
                font.pixelSize: 17
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            ShellSwitch {
                objectName: "matchHyprlandDialogs"
                Accessible.name: qsTr("Match Hyprland dialogs")
                enabled: root.canChange
                checked: root.matching
                onClicked: {
                    root.client.setEnabled(checked);
                    checked = Qt.binding(() => root.matching);
                }
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("Use the saved colors, corner style, font and icons in the share picker, authentication prompts and other Hyprtoolkit apps. Turn off to restore your settings.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: example.implicitHeight + 24
            visible: !!root.preview
            color: root.colorFor("background", ShellTheme.canvas)
            radius: ControlMetrics.menuRadius
            Accessible.ignored: true
            RowLayout {
                id: example
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Dialog preview")
                    color: root.colorFor("text", ShellTheme.onSurface)
                    elide: Text.ElideRight
                }
                Rectangle {
                    implicitWidth: sampleLabel.implicitWidth + 24
                    implicitHeight: sampleLabel.implicitHeight + 14
                    radius: ControlMetrics.fieldRadius
                    color: root.colorFor("accent", ShellTheme.primary)
                    Label {
                        id: sampleLabel
                        anchors.centerIn: parent
                        text: qsTr("Share")
                        color: root.dialogState.buttonText ?? ShellTheme.onSurface
                    }
                }
            }
        }
        Label {
            objectName: "hyprtoolkitStatus"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: root.issue ? ShellTheme.error : ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: root.issue || (root.client.busy ? qsTr("Checking dialog settings…")
                  : !root.available ? qsTr("Dialog settings are unavailable. Refresh when the configuration service is running.")
                  : !root.preview ? qsTr("Waiting for saved shell colors. Existing dialog settings are preserved.")
                  : root.needsUpdate ? qsTr("The saved theme differs from the current file.")
                  : root.matching ? qsTr("Following the shell. Already open apps may need a new session after the first change.")
                  : qsTr("Off. Your Hyprtoolkit appearance is unchanged."))
        }
        Flow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ShellButton {
                objectName: "hyprtoolkitDetails"
                text: root.details ? qsTr("Hide changes") : qsTr("Preview changes")
                enabled: !!root.preview
                onClicked: root.details = !root.details
            }
            ShellButton {
                objectName: "hyprtoolkitRefresh"
                text: qsTr("Refresh")
                enabled: !root.client.busy
                onClicked: root.client.refresh()
            }
            ShellButton {
                objectName: "hyprtoolkitRetry"
                text: qsTr("Apply again")
                visible: root.needsUpdate
                enabled: root.canChange
                onClicked: root.client.setEnabled(true)
            }
        }
        Label {
            objectName: "hyprtoolkitPreview"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.details && !!root.preview
            wrapMode: Text.WrapAnywhere
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            text: qsTr("HyprShelld adds a removable section to hypr/hyprtoolkit.conf in your configuration directory. Other lines are kept.\n\n%1").arg(root.preview.trim())
        }
    }
}
