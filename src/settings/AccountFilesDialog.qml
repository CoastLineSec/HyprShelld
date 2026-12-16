pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsDialog {
    id: root
    objectName: "onlineAccountsFilesDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(620, Math.max(300, parent ? parent.width - 32 : 620))
    height: Math.min(610, Math.max(340, parent ? parent.height - 32 : 610))
    modal: true
    closePolicy: Popup.CloseOnEscape
    font.family: ShellTheme.fontFamily

    property bool controlsEnabled: false
    property bool mirrorLayout: false
    property string accountId: ""
    property string provider: "custom"
    property string providerLabel: qsTr("Custom server")
    property string accountServer: ""
    readonly property bool nextcloud: provider === "nextcloud"
    readonly property bool fixedRoot: provider === "fastmail" || provider === "mailbox"
    signal connectRequested(string accountId, string provider, string server,
                            string loginName, string appPassword)

    title: accountId.length > 0 ? qsTr("Connect %1 files").arg(providerLabel)
        : qsTr("Add %1 files").arg(providerLabel)

    function preset(value) {
        if (value === "fastmail") return "https://myfiles.fastmail.com/";
        if (value === "mailbox") return "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/";
        return "";
    }
    function openFor(targetAccountId, targetProvider, label, server, connection, defaultLogin) {
        accountId = targetAccountId || "";
        provider = targetProvider || "custom";
        providerLabel = label || qsTr("Custom server");
        accountServer = server || "";
        rootField.text = connection && connection.root ? connection.root : preset(provider);
        if (fixedRoot) rootField.cursorPosition = 0;
        loginField.text = connection && connection.loginName ? connection.loginName : (defaultLogin || "");
        passwordField.text = "";
        open();
    }
    function clearSecrets() { passwordField.text = ""; }
    function revealFocused(item) {
        Qt.callLater(() => {
            if (!root.opened || !item.activeFocus) return;
            const flick = scroll.contentItem;
            const y = item.mapToItem(flick.contentItem, 0, 0).y;
            const top = flick.contentY;
            const maximum = Math.max(0, flick.contentHeight - flick.height);
            if (y < top) flick.contentY = Math.max(0, y - 12);
            else if (y + item.height > top + flick.height)
                flick.contentY = Math.min(maximum, y + item.height - flick.height + 12);
        });
    }
    onClosed: clearSecrets()
    onOpened: Qt.callLater(() => {
        if (!opened) return;
        if (fixedRoot) rootField.cursorPosition = 0;
        if (nextcloud) connectButton.forceActiveFocus();
        else if (!fixedRoot) rootField.forceActiveFocus();
        else loginField.forceActiveFocus();
    })

    contentItem: SettingsScrollView {
        id: scroll
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                AccountProviderIcon { provider: root.provider; Layout.preferredWidth: 38; Layout.preferredHeight: 38 }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 2
                    Label { Layout.fillWidth: true; text: root.providerLabel; font.weight: Font.DemiBold; color: ShellTheme.onSurface; wrapMode: Text.Wrap }
                    Label {
                        Layout.fillWidth: true
                        text: root.nextcloud ? qsTr("Use this account's retained Nextcloud authorization") : qsTr("WebDAV files connection")
                        color: ShellTheme.onSurfaceMuted; wrapMode: Text.Wrap
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: root.nextcloud
                text: qsTr("HyprShelld will derive the Files collection from %1 and the retained Nextcloud login. The existing Calendar connection, if any, remains independent.").arg(root.accountServer)
                color: ShellTheme.onSurface
                wrapMode: Text.WrapAnywhere
            }
            Label { Layout.fillWidth: true; visible: !root.nextcloud; text: qsTr("HTTPS WebDAV collection address"); color: ShellTheme.onSurface }
            ShellTextField {
                id: rootField
                objectName: "onlineAccountsWebDavRoot"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: !root.nextcloud
                readOnly: root.fixedRoot
                maximumLength: 4096
                placeholderText: "https://files.example.com/dav/"
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                Accessible.name: qsTr("WebDAV HTTPS collection address")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            Label { Layout.fillWidth: true; visible: !root.nextcloud; text: qsTr("Username or account email"); color: ShellTheme.onSurface }
            ShellTextField {
                id: loginField
                objectName: "onlineAccountsWebDavLogin"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: !root.nextcloud
                maximumLength: 1024
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("WebDAV username")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            Label { Layout.fillWidth: true; visible: !root.nextcloud; text: qsTr("App password"); color: ShellTheme.onSurface }
            ShellTextField {
                id: passwordField
                objectName: "onlineAccountsWebDavPassword"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: !root.nextcloud
                maximumLength: 4096
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("WebDAV app password")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: disclosure.implicitHeight + 24
                radius: 12
                color: ShellTheme.primaryContainer
                Label {
                    id: disclosure
                    anchors.fill: parent; anchors.margins: 12
                    text: qsTr("HyprShelld authenticates to the exact HTTPS collection and reads only its root metadata, advertised WebDAV capabilities, display name and quota when supplied. It does not list, download, upload, move or delete files. A Files app, mount, offline copy and Searchd indexing all remain off and require separate choices.")
                    color: ShellTheme.primaryContainerForeground
                    wrapMode: Text.Wrap
                }
            }
            Label {
                Layout.fillWidth: true
                visible: root.provider === "synology"
                text: qsTr("Use the direct or VPN-accessible HTTPS WebDAV address configured on your NAS. QuickConnect is not a WebDAV address, and DSM two-factor protection may not cover WebDAV protocol access.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
        }
    }

    footer: SettingsDialog.Actions {
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true
        ShellButton {
            text: qsTr("Cancel")
            implicitHeight: 44
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        ShellButton {
            id: connectButton
            objectName: "onlineAccountsFilesConnect"
            text: root.accountId.length > 0 ? qsTr("Connect files") : qsTr("Add files account")
            implicitHeight: 44
            highlighted: true
            enabled: root.controlsEnabled && (root.nextcloud
                ? root.accountId.length > 0 && root.accountServer.length > 0
                : rootField.text.trim().length > 0 && loginField.text.trim().length > 0 && passwordField.text.length > 0)
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        onRejected: root.reject()
        onAccepted: {
            if (!root.controlsEnabled) return;
            root.connectRequested(root.accountId, root.provider,
                root.nextcloud || root.fixedRoot ? "" : rootField.text.trim(),
                root.nextcloud ? "" : loginField.text.trim(),
                root.nextcloud ? "" : passwordField.text);
            root.clearSecrets();
            root.close();
        }
    }
}
