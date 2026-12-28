pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root

    required property var profiles
    required property var folders
    property var smartMailboxes: []
    property string activeSmartMailbox: ""
    property string smartMailboxError: ""
    property bool smartReady: false
    property string selectedProfileId: ""
    property string selectedFolderId: ""
    property bool localDrafts: false
    property bool localOutbox: false
    property string manageAccountsObjectName: "emailManageAccounts"
    property bool lifecycleBlocked: false
    signal profileSelected(string profileId)
    signal folderSelected(string profileId, string folderId)
    signal localDraftsRequested()
    signal localOutboxRequested()
    signal accountsRequested()
    signal smartSelected(string id)
    signal editSmartRequested(var mailbox)
    signal reloadSmartRequested()

    readonly property color accent: ShellTheme.appAccent("Emaild")
    color: ShellTheme.sidebar
    Rectangle { width: 1; height: parent.height; anchors.right: parent.right; color: ShellTheme.divider }
    clip: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 11
        spacing: 3

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: 32
            Label {
                Layout.fillWidth: true
                text: qsTr("Mailboxes")
                Layout.leftMargin: 11
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 13
                font.weight: Font.Medium
                Accessible.role: Accessible.Heading
            }
            ShellAction {
                objectName: root.manageAccountsObjectName
                glyph: "users"
                hint: qsTr("Manage Online Accounts")
                enabled: !root.lifecycleBlocked
                onClicked: root.accountsRequested()
            }
        }

        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            revealFocus: true
            stableGutter: false

            ColumnLayout {
                width: scroll.availableWidth
                spacing: ControlMetrics.panelGap
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    visible: combined.count > 0
                    Repeater {
                        id: combined
                        model: root.profiles.filter(profile => profile.unified)
                        ShellItemDelegate {
                            id: master
                            required property var modelData
                            readonly property bool selected: !root.activeSmartMailbox && root.selectedProfileId === modelData.profileId
                            objectName: "emailProfile-" + modelData.profileId
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: ControlMetrics.precise ? 31 : 35
                            horizontalPadding: 10
                            enabled: !root.lifecycleBlocked
                            Accessible.name: modelData.accountName
                            Accessible.selected: selected
                            onClicked: root.profileSelected(modelData.profileId)
                            background: EmailHighlight {
                                selected: master.selected
                                hovered: master.hovered
                                pressed: master.down
                                focused: master.visualFocus
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                EmailIcon {
                                    name: master.modelData.role || "inbox"
                                    color: root.accent
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: master.modelData.accountName
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.weight: master.selected ? Font.DemiBold : Font.Medium
                                    color: ShellTheme.onSurface
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 3
                    visible: smart.count > 0 || !!root.smartMailboxError
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Smart Mailboxes")
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurfaceMuted
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!text
                        text: root.smartMailboxError
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.error
                    }
                    EmailButton {
                        objectName: "emailReloadSmartMailboxes"
                        visible: !!root.smartMailboxError
                        enabled: root.smartReady
                        text: qsTr("Reload")
                        Accessible.name: qsTr("Reload Smart Mailboxes")
                        onClicked: root.reloadSmartRequested()
                    }
                    Repeater {
                        id: smart
                        model: root.smartMailboxes
                        RowLayout {
                            id: entry
                            required property var modelData
                            readonly property bool selected: root.activeSmartMailbox === modelData.id
                            Layout.fillWidth: true
                            spacing: 4
                            enabled: root.smartReady
                            ShellItemDelegate {
                                id: mailbox
                                objectName: "emailSmartMailbox-" + entry.modelData.id
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                implicitHeight: ControlMetrics.precise ? 31 : 35
                                horizontalPadding: 10
                                Accessible.name: entry.modelData.name
                                Accessible.selected: entry.selected
                                onClicked: root.smartSelected(entry.modelData.id)
                                background: EmailHighlight {
                                    selected: entry.selected
                                    hovered: mailbox.hovered
                                    pressed: mailbox.down
                                    focused: mailbox.visualFocus
                                }
                                contentItem: RowLayout {
                                    spacing: 10
                                    EmailIcon {
                                        name: "smart"
                                        color: root.accent
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: entry.modelData.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.weight: entry.selected ? Font.DemiBold : Font.Medium
                                        color: ShellTheme.onSurface
                                    }
                                }
                            }
                            EmailButton {
                                id: edit
                                objectName: "emailEditSmartMailbox-" + entry.modelData.id
                                implicitWidth: 34
                                implicitHeight: 34
                                padding: 9
                                horizontalPadding: 9
                                Accessible.name: qsTr("Edit Smart Mailbox %1").arg(entry.modelData.name)
                                ToolTip.text: qsTr("Edit Smart Mailbox")
                                ToolTip.visible: hovered
                                contentItem: EmailIcon {
                                    name: "drafts"
                                    color: edit.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                                }
                                onClicked: root.editSmartRequested(entry.modelData)
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    visible: combined.count > 0
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Accounts")
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurfaceMuted
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        text: accounts.count
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                    }
                }
                Repeater {
                    id: accounts
                    model: root.profiles.filter(profile => !profile.unified)
                    ColumnLayout {
                        id: group
                        required property var modelData
                        readonly property bool selected: root.selectedProfileId === modelData.profileId
                        readonly property string name: modelData.accountName || qsTr("Mail account")
                        readonly property string detail: modelData.identity || modelData.statusText || ""
                        readonly property var entries: {
                            if (!selected)
                                return [];
                            const folders = root.folders.filter(folder => folder.profileId === modelData.profileId);
                            const inbox = folders.findIndex(folder => folder.role === "inbox");
                            if (inbox > 0)
                                folders.unshift(folders.splice(inbox, 1)[0]);
                            // A server's Drafts folder never owns the local composer.
                            if (modelData.draftScope)
                                folders.splice(inbox >= 0 ? 1 : 0, 0, {
                                    local: true, role: "drafts", name: qsTr("Local drafts")
                                }, {
                                    local: true, role: "outbox", name: qsTr("Outbox")
                                });
                            return folders;
                        }
                        Layout.fillWidth: true
                        spacing: 5

                        ShellItemDelegate {
                            id: profileButton
                            objectName: "emailProfile-" + group.modelData.profileId
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: root.profiles.length > 1 || !group.selected || !group.entries.length || root.width >= 260
                            implicitHeight: Math.max(52, account.implicitHeight + 12)
                            enabled: !root.lifecycleBlocked
                            horizontalPadding: 9
                            verticalPadding: 8
                            Accessible.name: [group.name, group.detail, group.modelData.unread
                                ? qsTr("%1 unread").arg(group.modelData.unread) : ""].filter(Boolean).join(" · ")
                            Accessible.selected: group.selected
                            onClicked: root.profileSelected(group.modelData.profileId)

                            background: EmailHighlight {
                                selected: group.selected
                                hovered: profileButton.hovered
                                pressed: profileButton.down
                                focused: profileButton.visualFocus
                            }
                            contentItem: RowLayout {
                                id: account
                                spacing: 9
                                EmailAvatar {
                                    name: group.name
                                    colorSlot: group.modelData.colorSlot || ""
                                    accent: group.modelData.color || ShellTheme.primary
                                    implicitWidth: root.width < 240 ? 30 : 36
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 3
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: group.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        color: ShellTheme.onSurface
                                        font.pixelSize: 14
                                        font.weight: Font.DemiBold
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        visible: !!text
                                        text: group.detail
                                        textFormat: Text.PlainText
                                        maximumLineCount: group.modelData.identity ? 1 : 3
                                        wrapMode: Text.Wrap
                                        elide: Text.ElideRight
                                        color: group.selected || ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                                        font.pixelSize: 12
                                    }
                                }
                                Label {
                                    visible: Number(group.modelData.unread || 0) > 0
                                    text: group.modelData.unread || 0
                                    color: root.accent
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: accounts.count === 1 ? 0 : 5
                            visible: group.entries.length > 0
                            spacing: ControlMetrics.precise ? 1 : 3

                            Repeater {
                                model: group.entries
                                ShellItemDelegate {
                                    id: folderButton
                                    required property var modelData
                                    required property int index
                                    readonly property bool firstFolder: modelData.role === "folder"
                                        && index === group.entries.findIndex(item => item.role === "folder")
                                    Layout.topMargin: firstFolder ? 34 : 0
                                    Label {
                                        visible: folderButton.firstFolder
                                        x: 11
                                        y: -26
                                        text: qsTr("Folders")
                                        font.pixelSize: 13
                                        color: ShellTheme.onSurfaceMuted
                                        Accessible.role: Accessible.Heading
                                    }
                                    readonly property bool outbox: !!modelData.local && modelData.role === "outbox"
                                    readonly property bool selected: outbox ? root.localOutbox : modelData.local ? root.localDrafts
                                        : root.selectedFolderId === modelData.folderId
                                    readonly property bool showUnread: modelData.unreadKnown !== false && Number(modelData.unread || 0) > 0
                                    objectName: outbox ? "emailLocalOutbox" : modelData.local ? "emailLocalDrafts" : "emailFolder-" + modelData.folderId
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    implicitHeight: ControlMetrics.precise ? 31 : 35
                                    enabled: !root.lifecycleBlocked && modelData.selectable !== false
                                    horizontalPadding: 10
                                    Accessible.name: [modelData.name, modelData.includedInInbox && modelData.canIncludeInInbox
                                        ? qsTr("Included in All Inboxes") : "", showUnread ? qsTr("%1 unread").arg(modelData.unread)
                                        : ""].filter(Boolean).join(" · ")
                                    Accessible.selected: selected
                                    onClicked: {
                                        if (outbox)
                                            root.localOutboxRequested();
                                        else if (modelData.local)
                                            root.localDraftsRequested();
                                        else
                                            root.folderSelected(modelData.profileId, modelData.folderId);
                                    }
                                    background: EmailHighlight {
                                        selected: folderButton.selected
                                        hovered: folderButton.hovered
                                        pressed: folderButton.down
                                        focused: folderButton.visualFocus
                                    }
                                    contentItem: RowLayout {
                                        spacing: 10
                                        EmailIcon {
                                            name: folderButton.modelData.includedInInbox ? "inbox" : folderButton.modelData.role || "folder"
                                            color: folderButton.selected ? root.accent : ShellTheme.onSurfaceMuted
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            text: folderButton.modelData.name
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            font.weight: folderButton.selected ? Font.DemiBold : Font.Normal
                                            color: !folderButton.enabled ? ShellTheme.onSurfaceDisabled : folderButton.selected ? root.accent : ShellTheme.onSurface
                                        }
                                        Label {
                                            visible: folderButton.showUnread
                                            text: folderButton.modelData.unread || 0
                                            color: folderButton.selected ? root.accent : ShellTheme.onSurface
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

    }
}
