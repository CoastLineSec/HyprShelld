pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var mail
    required property var profiles
    required property bool blocked
    property var fields: ({})
    readonly property bool sharing: !!fields.contact
    property string scope: ""
    property string identityId: ""
    property string address: ""
    readonly property var accounts: profiles.filter(row => row.syncEligible && row.draftScope && !row.unified)
    readonly property var account: accounts.find(row => row.draftScope === scope)
    readonly property bool changedSender: !!identityId && sender.selected?.address !== address
    readonly property bool ready: !!account && !changedSender && mail.available && !mail.busy && !blocked
    signal created(string profileId, var draft)

    objectName: "emailMailtoDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(546, parent ? parent.width - 28 : 546)
    height: Math.min(implicitHeight, parent ? parent.height - 28 : 600)
    title: sharing ? qsTr("Attach contact to a new draft?") : qsTr("Review email link")
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        fields = {};
        scope = "";
        identityId = "";
        address = "";
    }

    function choose(row) {
        scope = row?.draftScope || "";
        identityId = row?.suggestedIdentityId || "";
        address = Array.from(row?.identities || []).find(item => item.id === identityId)?.address || "";
    }

    function show(values, preferredScope) {
        fields = values;
        choose(accounts.find(row => row.draftScope === preferredScope) || accounts[0]);
        const viewport = scroll.contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
        open();
    }

    // A cold launch can reach the window before the first account snapshot.
    // Fill an empty choice once. Never retarget an address the user reviewed.
    onAccountsChanged: {
        if (!visible)
            return;
        const current = accounts.find(row => row.draftScope === scope);
        if (!scope && accounts.length)
            choose(accounts[0]);
        else if (!identityId && current?.suggestedIdentityId)
            choose(current);
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
    }

    component Caption: Label {
        Layout.preferredWidth: 68
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.weight: Font.Medium
    }

    contentItem: ColumnLayout {
        spacing: 12

        Detail {
            text: root.sharing ? qsTr("Attach the vCard you reviewed in Contacts. Choose a sender and add recipients in the new draft.")
                : qsTr("Check the details from this link. You can edit the draft before sending.")
            color: ShellTheme.onSurfaceMuted
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8
            visible: root.accounts.length > 0
            Caption { text: qsTr("Account") }
            ShellComboBox {
                id: accountBox
                objectName: "emailMailtoAccount"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 40
                model: root.accounts
                textRole: "accountName"
                valueRole: "draftScope"
                currentValue: root.scope
                displayText: root.account?.accountName || qsTr("Choose an account")
                Accessible.name: qsTr("Draft account")
                enabled: !root.blocked && (root.accounts.length > 1 || !root.account)
                onModelChanged: if (popup?.visible) popup.close()
                onActivated: index => root.choose(root.accounts[index])
            }
            Caption {
                text: qsTr("From")
                visible: sender.visible
            }
            EmailIdentityBox {
                id: sender
                objectName: "emailMailtoIdentity"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 40
                profile: root.account
                identityId: root.identityId
                savedAddress: root.address
                visible: !!root.account && (identities.length > 0 || !!root.identityId)
                enabled: !root.blocked && (identities.length > 1 || root.changedSender)
                onChosen: (id, value) => {
                    root.identityId = id;
                    root.address = value;
                }
            }
        }

        ShellScrollView {
            id: scroll
            objectName: "emailMailtoDetails"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(details.implicitHeight, 350)
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            stableGutter: true
            activeFocusOnTab: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: details
                width: scroll.availableWidth
                spacing: 12
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 10
                    rowSpacing: 8
                    Caption { visible: root.sharing; text: qsTr("File") }
                    Detail {
                        visible: root.sharing
                        objectName: "emailSharedContact"
                        text: "contact.vcf"
                    }
                    Caption { text: qsTr("To"); Layout.alignment: Qt.AlignTop }
                    Detail {
                        objectName: "emailMailtoTo"
                        text: root.fields.to || qsTr("Add a recipient in the draft")
                        color: root.fields.to ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                    }
                    Caption { text: qsTr("Cc"); visible: !!root.fields.cc; Layout.alignment: Qt.AlignTop }
                    Detail {
                        objectName: "emailMailtoCc"
                        visible: !!root.fields.cc
                        text: root.fields.cc || ""
                    }
                    Caption { text: qsTr("Subject"); Layout.alignment: Qt.AlignTop }
                    Detail {
                        objectName: "emailMailtoSubject"
                        text: root.fields.subject || qsTr("No subject")
                        font.weight: Font.DemiBold
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: ShellTheme.outline
                    visible: !!root.fields.plainBody
                }
                Detail {
                    objectName: "emailMailtoBody"
                    visible: !!root.fields.plainBody
                    text: root.fields.plainBody || ""
                }
            }
        }

        Detail {
            objectName: "emailMailtoStatus"
            visible: !!text
            color: ShellTheme.onSurfaceMuted
            text: !root.mail.available ? qsTr("Waiting for Emaild to connect.")
                : !root.accounts.length ? qsTr("Enable a mail account in Online Accounts to create a draft.")
                : !root.account ? qsTr("The selected account changed. Choose an available account.")
                : root.changedSender ? qsTr("This sender is unavailable. Choose another From address.")
                : !root.identityId && !root.mail.busy ? qsTr("You’ll need a verified From address to send this draft.") : ""
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            EmailButton {
                objectName: "emailMailtoAccounts"
                visible: root.mail.available && !root.accounts.length
                enabled: !root.blocked
                text: qsTr("Online Accounts")
                onClicked: root.mail.openOnlineAccounts()
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                id: cancel
                objectName: "emailMailtoCancel"
                text: qsTr("Cancel")
                onClicked: root.close()
            }
            EmailButton {
                objectName: "emailMailtoCreate"
                text: root.sharing ? qsTr("Attach to new draft") : qsTr("Create draft")
                highlighted: true
                enabled: root.ready
                onClicked: {
                    if (!root.ready)
                        return;
                    root.created(root.account.profileId, {
                        draftId: root.mail.newDraftId(), revision: "0", fresh: "mailto",
                        identityId: root.identityId, identityAddress: root.address,
                        to: root.fields.to || "", cc: root.fields.cc || "", bcc: "",
                        subject: root.fields.subject || "", plainBody: root.fields.plainBody || "",
                        contact: root.fields.contact
                    });
                    root.close();
                }
            }
        }
    }
}
