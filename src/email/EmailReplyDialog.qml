pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var mail
    required property var profiles
    required property bool lifecycleBlocked
    property string operation: ""
    property string sourceScope: ""
    property string messageId: ""
    property string scope: ""
    property string identityId: ""
    property string identityAddress: ""
    property var fileIds: []
    property bool saving: false
    property string failure: ""
    readonly property bool forward: operation === "forward"
    readonly property var accounts: profiles.filter(profile => profile.draftScope && profile.syncEligible && !profile.unified)
    readonly property var account: accounts.find(profile => profile.draftScope === scope)
    readonly property bool current: mail.available && !lifecycleBlocked && !!mail.reading?.replyReady
        && mail.reading.messageId === messageId && mail.reading.sourceScope === sourceScope
        && accounts.some(profile => profile.draftScope === sourceScope)
    readonly property var files: forward && current ? Array.from(mail.reading.attachments || []) : []
    readonly property var copies: Array.from(mail.receivedStore?.items || [])
    readonly property var transfer: mail.transfer || ({})
    readonly property bool downloading: saving && transfer.state === "downloading"
    signal created(string profileId, var draft)

    objectName: "emailReplyDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent ? parent.width - 28 : 480)
    height: Math.min(implicitHeight, parent ? parent.height - 28 : 600)
    modal: true
    focus: true
    closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: forward ? qsTr("Forward") : operation === "replyAll" ? qsTr("Reply All") : qsTr("Reply")
    onOpened: from.forceActiveFocus(Qt.TabFocusReason)
    onAccountChanged: {
        if (visible && !saving && account?.suggestedIdentityId && !identityId && current)
            selectAccount(account);
    }
    onClosed: {
        fileIds = [];
        sourceScope = "";
        messageId = "";
        scope = "";
        identityId = "";
        identityAddress = "";
    }

    function selectAccount(profile) {
        scope = profile?.draftScope || "";
        const matched = !forward && scope === sourceScope ? mail.reading.replyIdentityId : "";
        identityId = matched || profile?.suggestedIdentityId || "";
        identityAddress = Array.from(profile?.identities || []).find(item => item.id === identityId)?.address || "";
        failure = "";
    }

    function show(action: string) {
        operation = action;
        sourceScope = mail.reading.sourceScope;
        messageId = mail.reading.messageId;
        selectAccount(accounts.find(profile => profile.draftScope === sourceScope));
        open();
    }

    Connections {
        target: root.mail
        function onDraftFinished(operation, scope, result, error) {
            if (!root.saving || operation !== root.operation || scope !== root.scope)
                return;
            root.saving = false;
            if (error || !root.current || !root.account) {
                if (!error)
                    root.mail.attachmentStore.clear();
                root.failure = error || qsTr("Account access changed. Check local drafts before trying again.");
                return;
            }
            // Only this first editor session starts above the quote. Reopening
            // reads the persisted checkpoint and uses normal recovery behavior.
            root.created(root.account.profileId, Object.assign({}, result, {fresh: operation}));
            root.close();
        }
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: sender.visible ? qsTr("Account") : qsTr("From")
                Layout.preferredWidth: 64
                color: ShellTheme.onSurface
                font.weight: Font.Medium
            }
            ShellComboBox {
                id: from
                objectName: "emailReplyFrom"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: root.accounts
                textRole: "accountName"
                valueRole: "draftScope"
                currentValue: root.scope
                displayText: root.account?.accountName || qsTr("Choose account")
                enabled: !root.saving && root.current
                Accessible.name: qsTr("From account")
                onModelChanged: if (popup?.visible) popup.close()
                onActivated: index => root.selectAccount(root.accounts[index])
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            visible: sender.identities.length > 0 || !!root.identityId
            Label {
                text: qsTr("From")
                Layout.preferredWidth: 64
                color: ShellTheme.onSurface
                font.weight: Font.Medium
            }
            EmailIdentityBox {
                id: sender
                objectName: "emailReplyIdentity"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                profile: root.account
                identityId: root.identityId
                savedAddress: root.identityAddress
                enabled: !root.saving && root.current && identities.length > 0
                onChosen: (id, address) => {
                    root.identityId = id;
                    root.identityAddress = address;
                    root.failure = "";
                }
            }
        }

        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(details.implicitHeight, 350)
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: details
                width: scroll.availableWidth
                spacing: 8
                Detail {
                    text: sender.verificationHelp ? sender.verificationHelp
                        : !sender.identities.length && ["ready", "unavailable"].includes(root.account?.identityState)
                        ? qsTr("No verified address is available. The draft will be saved locally under this account.")
                        : qsTr("Your draft will be saved locally under this account.")
                }
                Detail {
                    visible: root.operation === "replyAll"
                    text: sender.identities.length ? qsTr("Review To and Cc before sharing. Bcc stays empty.")
                        : qsTr("Check To and Cc for your own aliases. Bcc stays empty.")
                }
                Detail {
                    visible: root.current && !root.mail.reading?.plainText
                    text: qsTr("No message text is available to quote.")
                }
                Detail {
                    visible: root.files.length > 0
                    text: qsTr("Include attachments")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    topPadding: 6
                }
                Repeater {
                    model: root.files
                    delegate: ShellCheckBox {
                        id: file
                        required property var modelData
                        required property int index
                        readonly property var copy: root.copies.find(item => item.id === modelData.id)
                        objectName: "emailForwardFile-" + index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 38
                        enabled: !root.saving && !!modelData.downloadable
                        checked: root.fileIds.includes(modelData.id)
                        text: modelData.name
                        Accessible.name: text
                        Accessible.description: size.text
                        onToggled: {
                            root.fileIds = checked ? root.fileIds.concat(modelData.id)
                                : root.fileIds.filter(id => id !== modelData.id);
                            root.failure = "";
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            Item { implicitWidth: file.indicator.width + file.spacing }
                            Label {
                                objectName: "emailForwardName-" + file.index
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: file.text
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                color: file.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                            }
                            Label {
                                id: size
                                text: !file.modelData.downloadable ? qsTr("Unavailable")
                                    : file.modelData.encodedSize && !file.copy
                                        ? qsTr("%1 encoded").arg(Qt.locale().formattedDataSize(file.modelData.size || 0, 1))
                                        : Qt.locale().formattedDataSize(file.copy ? file.copy.size : file.modelData.size || 0, 1)
                                font.pixelSize: 12
                                color: ShellTheme.onSurfaceMuted
                            }
                        }
                    }
                }
                Detail {
                    visible: root.files.length > 0
                    text: qsTr("Only selected files are copied. Emaild downloads them as needed.")
                }
                Detail {
                    visible: root.forward && !!root.mail.reading?.moreAttachments
                    text: qsTr("Some attachments are unavailable.")
                }
            }
        }

        Detail {
            id: feedback
            objectName: "emailReplyStatus"
            visible: !!text
            text: root.downloading ? qsTr("Downloading %1 of %2").arg(root.transfer.index).arg(root.transfer.total)
                : root.failure || (!root.current ? qsTr("The message is no longer available.")
                    : !root.account ? qsTr("Choose an active account.")
                    : sender.missing ? qsTr("This From address is unavailable. Select another address or sync the account.") : "")
            color: root.downloading ? ShellTheme.accentText : ShellTheme.error
        }
        ProgressBar {
            objectName: "emailReplyProgress"
            Layout.fillWidth: true
            visible: root.downloading
            indeterminate: root.downloading && root.transfer.progress < 0
            value: root.downloading ? Math.max(0, root.transfer.progress) / 100 : 0
            palette.dark: ShellTheme.primary
            palette.midlight: ShellTheme.outline
            Accessible.name: feedback.text
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailReplyCancel"
                text: root.downloading ? qsTr("Stop download") : qsTr("Cancel")
                enabled: !root.saving || root.downloading
                onClicked: root.downloading ? root.mail.cancelAttachment() : root.close()
            }
            EmailButton {
                objectName: "emailReplyCreate"
                text: root.saving ? qsTr("Preparing…") : qsTr("Create draft")
                enabled: root.current && !!root.account && !root.mail.busy && !root.saving && !sender.missing
                    && (!sender.identities.length || !!root.identityId)
                highlighted: true
                onClicked: {
                    root.failure = "";
                    root.saving = true;
                    const values = {messageId: root.messageId, fileIds: root.fileIds};
                    if (root.identityId)
                        values.identityId = root.identityId;
                    root.mail.requestDraft(root.operation, root.scope, values);
                }
            }
        }
    }
}
