pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsScrollView {
    id: root
    objectName: "screenSharingPage"
    required property var portal
    readonly property bool idle: portal.active && !portal.checking && !portal.busy
    readonly property bool canTest: idle && portal.connected
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    component Heading: Caption {
        color: ShellTheme.onSurface
        font.pixelSize: SettingsMetrics.headingSize
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    component Card: Pane {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: SettingsMetrics.sectionPadding
        background: SettingsSectionBackground {}
    }
    component StatusRow: RowLayout {
        id: row
        required property string label
        required property bool available
        property string positive: qsTr("Available")
        property string negative: qsTr("Unavailable")
        Layout.fillWidth: true
        spacing: 12
        Caption {
            text: row.label
            color: ShellTheme.onSurface
        }
        Caption {
            objectName: row.objectName + "Value"
            text: !root.portal.active ? qsTr("Paused")
                : root.portal.checking ? qsTr("Checking…")
                : row.available ? row.positive : row.negative
            color: root.portal.active && !root.portal.checking && row.available
                ? ShellTheme.success : ShellTheme.onSurfaceMuted
            horizontalAlignment: Text.AlignRight
            font.weight: Font.Medium
        }
    }

    ColumnLayout {
        id: column
        width: Math.max(0, Math.min(root.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
        x: (root.availableWidth - width) / 2
        spacing: SettingsMetrics.sectionGap

        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: SettingsMetrics.pageTop
            columns: column.width < 360 ? 1 : 2
            Heading {
                text: qsTr("Screen sharing")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
            }
            ShellButton {
                objectName: "refreshScreenPortal"
                text: qsTr("Refresh")
                enabled: root.idle
                onClicked: root.portal.refresh()
            }
        }
        Card {
            contentItem: ColumnLayout {
                spacing: 10
                StatusRow {
                    objectName: "desktopPortal"
                    label: qsTr("Desktop portal")
                    available: root.portal.connected
                    positive: qsTr("Connected")
                    negative: qsTr("Disconnected")
                }
                StatusRow {
                    objectName: "sharingPortal"
                    label: qsTr("Screen sharing")
                    available: root.portal.connected && root.portal.sharingAvailable
                }
                StatusRow {
                    objectName: "capturePortal"
                    label: qsTr("Interactive capture")
                    available: root.portal.connected && root.portal.captureAvailable
                }
                StatusRow {
                    objectName: "fileChooserPortal"
                    label: qsTr("File chooser")
                    available: root.portal.connected && root.portal.fileChooserAvailable
                }
                StatusRow {
                    objectName: "hyprlandPortal"
                    label: qsTr("Hyprland backend")
                    available: root.portal.hyprlandRunning
                    positive: qsTr("Detected")
                    negative: qsTr("Not detected")
                }
                Caption {
                    visible: root.portal.active && !root.portal.checking
                    text: root.portal.connected
                        ? qsTr("Your session chooses a provider for each request. It may use another provider even when Hyprland’s backend is running.")
                        : qsTr("Check that xdg-desktop-portal is installed in your desktop session, then refresh.")
                }
            }
        }
        Heading { text: qsTr("Test the portal") }
        Card {
            Layout.bottomMargin: 24
            contentItem: ColumnLayout {
                spacing: 14
                GridLayout {
                    Layout.fillWidth: true
                    columns: column.width < 480 ? 1 : 2
                    columnSpacing: 20
                    rowSpacing: 8
                    Caption {
                        id: sharingHint
                        text: qsTr("Choose a source to share. HyprShelld ends the session immediately without recording.")
                    }
                    ShellButton {
                        objectName: "testScreenSharing"
                        text: qsTr("Test sharing")
                        Accessible.description: sharingHint.text
                        enabled: root.canTest && root.portal.sharingAvailable
                        onClicked: root.portal.testSharing()
                    }
                    Caption {
                        id: captureHint
                        objectName: "screenCaptureHint"
                        text: qsTr("HyprShelld asks for an interactive screenshot. Some providers may save the entire display immediately. Hide sensitive content first. A later capture may replace the temporary file.")
                    }
                    ShellButton {
                        objectName: "testScreenCapture"
                        text: qsTr("Test capture")
                        Accessible.description: captureHint.text
                        enabled: root.canTest && root.portal.captureAvailable
                        onClicked: root.portal.testCapture()
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.portal.active && (root.portal.busy || result.text.length > 0)
                    Caption {
                        id: result
                        objectName: "screenPortalResult"
                        text: root.portal.active ? root.portal.status : ""
                        color: ShellTheme.onSurface
                    }
                    ShellButton {
                        objectName: "cancelScreenTest"
                        text: qsTr("Cancel")
                        visible: root.portal.busy
                        onClicked: root.portal.cancel()
                    }
                }
                ShellTextArea {
                    objectName: "screenCapturePath"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: text.length > 0
                    text: root.portal.active ? root.portal.capturePath : ""
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    readOnly: true
                    selectByMouse: true
                    Accessible.name: qsTr("Screenshot location")
                }
            }
        }
    }
}
