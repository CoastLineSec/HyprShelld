pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var service
    required property var manual
    required property TimeFormatter displayFormatter
    required property bool zoneBusy
    readonly property string status: service.status
    readonly property bool compact: width < 420

    objectName: "clockSyncCard"
    implicitWidth: 560
    padding: compact ? Math.min(14, SettingsMetrics.sectionPadding) : SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    contentItem: ColumnLayout {
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 4
                Label {
                    id: title
                    Layout.fillWidth: true
                    text: qsTr("Set time automatically")
                    font.pixelSize: SettingsMetrics.headingSize
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Use network time for everyone on this computer. Your time zone stays the same.")
                    font.pixelSize: 13
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
            }
            ShellSwitch {
                objectName: "clockSyncSwitch"
                implicitHeight: 44
                checked: root.service.automatic
                enabled: root.service.canChange && !root.service.busy && !root.manual.editing && !root.manual.busy
                Accessible.name: title.text
                Accessible.description: statusLabel.text
                onClicked: {
                    root.service.setAutomatic(checked);
                    checked = Qt.binding(() => root.service.automatic);
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 9
            Rectangle {
                implicitHeight: 9
                implicitWidth: 9
                radius: 5
                color: {
                    if (root.service.busy || root.status === "loading") return ShellTheme.info;
                    switch (root.status) {
                    case "synchronized": return ShellTheme.success;
                    case "waiting": return ShellTheme.primary;
                    case "error": return ShellTheme.error;
                    case "unavailable": return ShellTheme.warning;
                    default: return ShellTheme.onSurfaceMuted;
                    }
                }
            }
            Label {
                id: statusLabel
                objectName: "clockSyncStatus"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                font.pixelSize: 14
                font.weight: Font.Medium
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                text: {
                    if (root.service.busy) return qsTr("Waiting for the system…");
                    switch (root.status) {
                    case "loading": return qsTr("Checking status…");
                    case "off": return qsTr("Off");
                    case "waiting": return qsTr("Waiting for synchronization");
                    case "synchronized": return qsTr("Synchronized");
                    case "error": return qsTr("Couldn’t read status");
                    default: return qsTr("Unavailable");
                    }
                }
            }
            ShellButton {
                id: refresh
                objectName: "clockSyncRefresh"
                text: qsTr("Refresh status")
                implicitHeight: 38
                horizontalPadding: 14
                enabled: !root.service.busy && !root.manual.busy && root.status !== "loading"
                Accessible.description: qsTr("Check whether the system clock is synchronized.")
                onClicked: root.service.refresh()
                contentItem: Label {
                    text: refresh.text
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: refresh.enabled ? SettingsMetrics.focusColor : ShellTheme.onSurfaceDisabled
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: ControlMetrics.radius(height)
                    color: ShellTheme.overlay(ShellTheme.primary, refresh.down ? 0.20 : refresh.hovered ? 0.14 : 0.08, ShellTheme.card)
                    border.color: SettingsMetrics.focusColor
                    border.width: refresh.visualFocus ? SettingsMetrics.focusWidth
                        : SettingsMetrics.highContrast || (ControlMetrics.precise && refresh.hovered) ? 1 : 0
                }
            }
        }

        Label {
            objectName: "clockSyncRestriction"
            Layout.fillWidth: true
            text: root.service.restrictionText
            visible: text.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.pixelSize: 13
            color: ShellTheme.onSurfaceMuted
        }
        Label {
            objectName: "clockSyncError"
            Layout.fillWidth: true
            text: root.service.errorText
            visible: text.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.error
            Accessible.role: Accessible.AlertMessage
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        ManualClockEditor {
            controller: root.manual
            formatter: root.displayFormatter
            available: root.service.manualAllowed
            enabled: !root.zoneBusy
        }
    }
}
