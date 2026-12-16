pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    required property var mail
    required property var preferences
    property bool lifecycleBlocked: false
    property string selectedProfileId: ""
    property string selectedFolderId: ""
    property string selectedMessageId: ""
    property int compactPage: 0
    readonly property bool compact: width < 900
    readonly property bool unsavedChanges: preferencesDialog.dirty
    property alias preferencesEditor: preferencesDialog
    readonly property var profiles: Array.isArray(mail.profiles) ? mail.profiles : []
    readonly property var folders: Array.isArray(mail.folders) ? mail.folders : []
    readonly property var messages: Array.isArray(mail.messages) ? mail.messages : []
    readonly property var selectedProfile: profileById(selectedProfileId)
    readonly property var selectedFolder: folderById(selectedFolderId)
    readonly property var selectedMessage: messageById(selectedMessageId)
    readonly property var visibleMessages: messages.filter(message =>
        message.profileId === selectedProfileId && message.folderId === selectedFolderId)
    signal closeRequested()

    function profileById(id) {
        const found = profiles.find(profile => profile.profileId === id);
        return found || ({});
    }

    function folderById(id) {
        const found = folders.find(folder => folder.folderId === id
            && folder.profileId === selectedProfileId);
        return found || ({});
    }

    function messageById(id) {
        const found = messages.find(message => message.messageId === id
            && message.profileId === selectedProfileId
            && message.folderId === selectedFolderId);
        return found || ({});
    }

    function firstFolder(profileId) {
        const inbox = folders.find(folder => folder.profileId === profileId && folder.role === "inbox");
        return inbox || folders.find(folder => folder.profileId === profileId) || ({});
    }

    function reconcileSelection() {
        if (profiles.length === 0) {
            selectedProfileId = "";
            selectedFolderId = "";
            selectedMessageId = "";
            compactPage = 0;
            return;
        }
        if (!profileById(selectedProfileId).profileId)
            selectedProfileId = profiles[0].profileId;
        if (!folderById(selectedFolderId).folderId)
            selectedFolderId = firstFolder(selectedProfileId).folderId || "";
        if (!messageById(selectedMessageId).messageId)
            selectedMessageId = "";
    }

    function selectProfile(profileId) {
        if (lifecycleBlocked || !profileById(profileId).profileId)
            return;
        selectedProfileId = profileId;
        selectedFolderId = firstFolder(profileId).folderId || "";
        selectedMessageId = "";
        if (compact)
            compactPage = 1;
        if (typeof mail.selectProfile === "function")
            mail.selectProfile(profileId);
    }

    function selectFolder(profileId, folderId) {
        if (lifecycleBlocked)
            return;
        if (profileId !== selectedProfileId)
            selectedProfileId = profileId;
        selectedFolderId = folderId;
        selectedMessageId = "";
        if (compact)
            compactPage = 1;
        if (typeof mail.selectFolder === "function")
            mail.selectFolder(profileId, folderId);
    }

    function selectMessage(messageId) {
        if (lifecycleBlocked || !messageById(messageId).messageId)
            return;
        selectedMessageId = messageId;
        if (compact)
            compactPage = 2;
        else if ((preferences.readingPane || "right") === "hidden")
            readingDialog.open();
        if (typeof mail.selectMessage === "function")
            mail.selectMessage(messageId);
    }

    function refresh() {
        if (!lifecycleBlocked && typeof mail.refresh === "function")
            mail.refresh();
    }

    function openAccounts() {
        if (!lifecycleBlocked && typeof mail.openOnlineAccounts === "function")
            mail.openOnlineAccounts();
    }

    function requestClose() {
        if (lifecycleBlocked || preferences.busy || mail.busy)
            return false;
        if (unsavedChanges) {
            closeDialog.open();
            return false;
        }
        return true;
    }

    onProfilesChanged: Qt.callLater(reconcileSelection)
    onFoldersChanged: Qt.callLater(reconcileSelection)
    onMessagesChanged: Qt.callLater(reconcileSelection)
    onCompactChanged: {
        if (!compact)
            compactPage = 1;
        else if (compactPage < 0 || compactPage > 2)
            compactPage = 0;
    }
    Component.onCompleted: reconcileSelection()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.compact ? 10 : 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            EmailButton {
                objectName: "emailCompactBack"
                visible: root.compact && root.compactPage > 0
                text: qsTr("Back")
                enabled: !root.lifecycleBlocked
                onClicked: root.compactPage = Math.max(0, root.compactPage - 1)
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Emaild")
                    color: ShellTheme.onBackground
                    font.pixelSize: root.compact ? 22 : 26
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.compact
                    text: qsTr("Mail that belongs with your desktop")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                }
            }

            Rectangle {
                implicitWidth: statusLabel.implicitWidth + 20
                implicitHeight: 32
                radius: 16
                color: root.mail.errorMessage ? ShellTheme.errorContainer
                    : root.mail.busy ? ShellTheme.warningContainer
                    : root.mail.ready ? ShellTheme.successContainer : ShellTheme.infoContainer
                border.color: root.mail.errorMessage ? ShellTheme.errorOutline
                    : root.mail.busy ? ShellTheme.warningOutline
                    : root.mail.ready ? ShellTheme.successOutline : ShellTheme.infoOutline
                Label {
                    id: statusLabel
                    anchors.centerIn: parent
                    text: root.mail.errorMessage ? qsTr("Needs attention")
                        : root.mail.busy ? qsTr("Working…")
                        : root.mail.ready ? qsTr("Ready") : qsTr("Offline")
                    color: root.mail.errorMessage ? ShellTheme.errorContainerForeground
                        : root.mail.busy ? ShellTheme.warningContainerForeground
                        : root.mail.ready ? ShellTheme.successContainerForeground
                        : ShellTheme.infoContainerForeground
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
            }

            EmailButton {
                objectName: "emailPreferencesButton"
                text: qsTr("Preferences")
                enabled: !root.lifecycleBlocked
                onClicked: preferencesDialog.showPreferences()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: statusCopy.implicitHeight + 24
            visible: !!root.mail.errorMessage || !!root.mail.notice
            radius: 14
            color: root.mail.errorMessage ? ShellTheme.errorContainer : ShellTheme.infoContainer
            border.color: root.mail.errorMessage ? ShellTheme.errorOutline : ShellTheme.infoOutline
            Label {
                id: statusCopy
                anchors.fill: parent
                anchors.margins: 12
                text: root.mail.errorMessage || root.mail.notice || ""
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: root.mail.errorMessage ? ShellTheme.errorContainerForeground : ShellTheme.infoContainerForeground
            }
        }

        Rectangle {
            objectName: "emailFoundationBanner"
            Layout.fillWidth: true
            implicitHeight: Math.max(foundationIcon.implicitHeight,
                                     foundationCopy.implicitHeight,
                                     foundationOpenAccounts.implicitHeight) + 26
            visible: root.profiles.length === 0
            radius: 16
            color: ShellTheme.infoContainer
            border.color: ShellTheme.infoOutline
            RowLayout {
                anchors.fill: parent
                anchors.margins: 13
                spacing: 12
                Rectangle {
                    id: foundationIcon
                    objectName: "emailFoundationIcon"
                    implicitWidth: 40
                    implicitHeight: 40
                    radius: 13
                    color: ShellTheme.primary
                    Label {
                        anchors.centerIn: parent
                        text: "@"
                        color: ShellTheme.primaryForeground
                        font.pixelSize: 18
                        font.weight: Font.Bold
                    }
                }
                Label {
                    id: foundationCopy
                    objectName: "emailFoundationCopy"
                    Layout.fillWidth: true
                    text: qsTr("Emaild is ready for an account. Existing Email connections stay private and inactive until you explicitly enable Emaild in Online Accounts.")
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: ShellTheme.infoContainerForeground
                }
                EmailButton {
                    id: foundationOpenAccounts
                    objectName: "emailFoundationOpenAccounts"
                    text: qsTr("Online Accounts")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.openAccounts()
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.compact ? root.compactPage : 0
            visible: root.compact

            EmailSidebar {
                objectName: "emailCompactSidebar"
                manageAccountsObjectName: "emailCompactManageAccounts"
                profiles: root.profiles
                folders: root.folders
                selectedProfileId: root.selectedProfileId
                selectedFolderId: root.selectedFolderId
                lifecycleBlocked: root.lifecycleBlocked
                onProfileSelected: profileId => root.selectProfile(profileId)
                onFolderSelected: (profileId, folderId) => root.selectFolder(profileId, folderId)
                onAccountsRequested: root.openAccounts()
            }
            EmailMessageList {
                objectName: "emailCompactMessages"
                messages: root.visibleMessages
                selectedMessageId: root.selectedMessageId
                folderName: root.selectedFolder.name || qsTr("Messages")
                density: root.preferences.density || "comfortable"
                lifecycleBlocked: root.lifecycleBlocked
                onMessageSelected: messageId => root.selectMessage(messageId)
                onRefreshRequested: root.refresh()
            }
            EmailReader {
                objectName: "emailCompactReader"
                message: root.selectedMessage
                lifecycleBlocked: root.lifecycleBlocked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.compact
            spacing: 12

            EmailSidebar {
                objectName: "emailWideSidebar"
                Layout.preferredWidth: root.width < 1060 ? 240 : 275
                Layout.fillHeight: true
                profiles: root.profiles
                folders: root.folders
                selectedProfileId: root.selectedProfileId
                selectedFolderId: root.selectedFolderId
                lifecycleBlocked: root.lifecycleBlocked
                onProfileSelected: profileId => root.selectProfile(profileId)
                onFolderSelected: (profileId, folderId) => root.selectFolder(profileId, folderId)
                onAccountsRequested: root.openAccounts()
            }

            EmailMessageList {
                objectName: "emailWideMessages"
                Layout.preferredWidth: Math.min(390, root.width * 0.38)
                Layout.fillWidth: (root.preferences.readingPane || "right") === "hidden"
                Layout.fillHeight: true
                messages: root.visibleMessages
                selectedMessageId: root.selectedMessageId
                folderName: root.selectedFolder.name || qsTr("Messages")
                density: root.preferences.density || "comfortable"
                lifecycleBlocked: root.lifecycleBlocked
                onMessageSelected: messageId => root.selectMessage(messageId)
                onRefreshRequested: root.refresh()
            }

            EmailReader {
                objectName: "emailWideReader"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: (root.preferences.readingPane || "right") !== "hidden"
                message: root.selectedMessage
                lifecycleBlocked: root.lifecycleBlocked
            }
        }
    }

    EmailPreferences {
        id: preferencesDialog
        preferences: root.preferences
        lifecycleBlocked: root.lifecycleBlocked
    }

    ShellDialog {
        id: readingDialog
        objectName: "emailReadingDialog"
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 32 : 760, 760)
        height: Math.min(parent ? parent.height - 32 : 700, 700)
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: 0
        background: Rectangle { color: ShellTheme.canvas; radius: 20; border.color: ShellTheme.outline }
        contentItem: EmailReader {
            objectName: "emailDialogReader"
            message: root.selectedMessage
            lifecycleBlocked: root.lifecycleBlocked
            showBackButton: true
            onBackRequested: readingDialog.close()
        }
    }

    ShellDialog {
        id: closeDialog
        objectName: "emailCloseDialog"
        anchors.centerIn: parent
        width: Math.min(380, parent.width - 24)
        title: qsTr("Keep Emaild open?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: root.closeRequested()
    }
}
