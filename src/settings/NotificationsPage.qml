pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import HyprShelld.Client

Page {
    id: root

    required property bool historyEnabled
    required property bool historySupported
    required property bool serviceAvailable
    required property bool busy
    property string errorText: ""
    property real contentTopMargin: SettingsMetrics.pageTop
    signal historyRequested(bool enabled)
    signal lockPrivacyRequested()

    NotificationReceiverInfo { id: receiver }
    objectName: "notificationsPage"
    background: Rectangle { color: ShellTheme.canvas }
    SettingsScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        contentWidth: availableWidth
        ColumnLayout {
            width: Math.min(scroll.availableWidth, 1028)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap
            Label {
                Layout.topMargin: root.contentTopMargin
                Layout.leftMargin: SettingsMetrics.pageInset
                text: qsTr("Notifications")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            Pane {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10
                    Label {
                        objectName: "notificationReceiver"
                        Layout.fillWidth: true
                        text: receiver.provider === NotificationReceiverInfo.Shell
                            ? qsTr("Application notifications are received by HyprShelld.")
                            : receiver.provider === NotificationReceiverInfo.Other
                                ? qsTr("Another program is receiving application notifications.")
                                : qsTr("No notification receiver is running. A registered program may start on demand.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                    ShellSwitchDelegate {
                        id: historySwitch
                        objectName: "notificationHistorySwitch"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 44
                        leftPadding: 0
                        rightPadding: 0
                        text: qsTr("Session history")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        checked: root.historyEnabled
                        enabled: root.serviceAvailable && root.historySupported && !root.busy
                        onClicked: {
                            root.historyRequested(checked);
                            checked = Qt.binding(() => root.historyEnabled);
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Keep the last 50 expired notifications in memory. Temporary and dismissed notifications are skipped. Turning history off clears it.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                    ShellButton {
                        objectName: "notificationLockPrivacy"
                        text: qsTr("Lock screen privacy…")
                        Accessible.description: qsTr("Choose whether notifications are hidden when the screen is locked.")
                        onClicked: root.lockPrivacyRequested()
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !root.historySupported || !root.serviceAvailable
                        text: root.serviceAvailable ? qsTr("Update the configuration service to change session history.")
                            : qsTr("Reconnect the configuration service to change session history.")
                        color: ShellTheme.warning
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: root.errorText.length > 0
                        text: root.errorText
                        textFormat: Text.PlainText
                        color: ShellTheme.warning
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
