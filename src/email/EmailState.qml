pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: root
    required property var profile
    required property bool ready
    required property bool busy
    required property string errorMessage
    required property string notice
    property bool lifecycleBlocked: false
    property bool showAccountsButton: true
    readonly property bool hasProfile: !!profile.profileId
    readonly property bool setup: !hasProfile && ready
    readonly property bool waiting: !ready && busy
    property bool canSearch: false
    signal searchRequested()
    signal accountsRequested()

    contentWidth: availableWidth
    stableGutter: true
    revealFocus: true
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    Item {
        width: root.availableWidth
        height: Math.max(root.availableHeight, panel.height)
        ShellSectionBackground {
            id: panel
            objectName: "emailFoundationBanner"
            width: Math.min(parent.width, 528)
            height: contents.implicitHeight + inset * 2
            anchors.centerIn: parent
            readonly property int inset: root.availableHeight < 460 ? 20 : ControlMetrics.precise ? 26 : 36
            radius: ControlMetrics.menuRadius + (ControlMetrics.fluid ? 8 : 0)

            ColumnLayout {
                id: contents
                anchors.fill: parent
                anchors.margins: panel.inset
                spacing: ControlMetrics.panelGap + 6

                Rectangle {
                    objectName: "emailFoundationIcon"
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: root.availableHeight < 460 ? 54 : 72
                    implicitHeight: implicitWidth
                    radius: ControlMetrics.fluid ? height / 2 : ControlMetrics.menuRadius + 4
                    color: root.errorMessage ? ShellTheme.errorContainer : ShellTheme.primaryContainer
                    EmailIcon {
                        anchors.centerIn: parent
                        width: parent.width * 0.55
                        height: width
                        name: root.errorMessage ? "junk" : "mail"
                        color: root.errorMessage ? ShellTheme.errorContainerForeground : ShellTheme.primaryContainerForeground
                    }
                }

                Label {
                    objectName: "emailStateHeading"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: root.hasProfile ? root.profile.accountName || qsTr("Mail account")
                        : root.waiting ? qsTr("Checking accounts…")
                        : root.setup ? qsTr("Set up Emaild") : qsTr("Can’t load accounts")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    font.pixelSize: ControlMetrics.precise ? 21 : 25
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Label {
                    objectName: "emailProfileStatus"
                    Layout.fillWidth: true
                    visible: root.hasProfile && text.length > 0
                    text: root.profile.statusText || root.profile.identity || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: ShellTheme.accentText
                    font.weight: Font.Medium
                }
                Label {
                    objectName: "emailFoundationCopy"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.errorMessage || (root.waiting ? ""
                        : !root.ready ? root.notice || qsTr("Reload status to check the local email service.")
                        : root.hasProfile ? root.notice || (root.profile.syncing ? ""
                            : root.profile.syncEligible
                            ? root.profile.unified
                                ? qsTr("Choose Sync all to check this mailbox across your accounts.")
                                : qsTr("Choose Sync inbox to load your folders and the latest Inbox headers.")
                            : qsTr("There are no downloaded messages for this account."))
                        : root.notice || qsTr("Connect Email in Online Accounts, then choose Enable in Emaild for the account you want to use."))
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: root.errorMessage ? ShellTheme.error : ShellTheme.onSurface
                    font.pixelSize: 14
                    lineHeight: 1.2
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.setup || root.hasProfile || (!root.ready && !root.waiting && !!root.errorMessage)
                    text: !root.ready ? qsTr("Choose Reload status to try again.")
                        : root.hasProfile ? qsTr("Manage access and background permissions in Online Accounts.")
                        : qsTr("Write local drafts, sync mail and send with Gmail, Microsoft, Fastmail, Proton Mail Bridge or encrypted SMTP.")
                    textFormat: Text.PlainText
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                }
                EmailButton {
                    objectName: "emailSearchWithoutFolder"
                    Layout.alignment: Qt.AlignHCenter
                    visible: root.canSearch
                    enabled: !root.lifecycleBlocked && !root.busy
                    text: qsTr("Search synced mail…")
                    Accessible.description: qsTr("Ctrl+F")
                    onClicked: root.searchRequested()
                }
                EmailButton {
                    objectName: "emailFoundationOpenAccounts"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    visible: root.showAccountsButton && (root.setup || root.hasProfile)
                    highlighted: true
                    text: qsTr("Open Online Accounts")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.accountsRequested()
                }
            }
        }
    }
}
