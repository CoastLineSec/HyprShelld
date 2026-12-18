pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "EmailSignatures.js" as Signatures

ColumnLayout {
    id: root

    required property var accounts
    required property bool editable
    property string selectedScope: ""
    property string selectedIdentity: ""
    property var changes: []
    readonly property bool dirty: changes.length > 0 || editor.inputMethodComposing
    readonly property bool popupOpen: account.popup.visible || sender.popup.visible || placement.popup.visible
    readonly property var profile: selectedScope ? accounts.find(row => row.draftScope === selectedScope) : accounts[0]
    readonly property var identity: sender.selected
    readonly property var draft: changes.find(matches)?.signature ?? identity?.signature
        ?? {text: "", newMessages: true, replies: false, placement: "beforeQuote"}
    readonly property bool hasText: !!draft.text
    readonly property var stale: changes.find(edit => {
        const row = accounts.find(item => item.draftScope === edit.scope);
        return row?.identityState !== "ready" || !row.identities?.some(item =>
            item.id === edit.identityId && item.address === edit.address);
    })
    readonly property var invalid: changes.find(edit => edit.signature.text && !Signatures.validText(edit.signature.text))
    readonly property string problem: stale
        ? qsTr("The account or address for %1 changed. Reopen Preferences and review your signatures.").arg(stale.address)
        : !invalid ? "" : invalid.signature.text.length > 4096
            ? qsTr("Shorten the signature for %1 to 4,096 characters or fewer.").arg(invalid.address)
            : qsTr("Use plain text for %1 or clear the signature.").arg(invalid.address)
    signal edited()
    spacing: 8

    function reset(profileId) {
        changes = [];
        selectedIdentity = "";
        selectedScope = (accounts.find(row => row.profileId === profileId) || accounts[0])?.draftScope ?? "";
    }

    function matches(edit) {
        return edit.scope === profile?.draftScope && edit.identityId === identity?.id
            && edit.address === identity?.address;
    }

    function update(patch) {
        if (!editable || !identity)
            return;
        const signature = Object.assign({}, draft, patch);
        const saved = identity.signature;
        const unchanged = !signature.text ? !saved?.text
            : !!saved && Object.keys(signature).every(field => signature[field] === saved[field]);
        const pending = changes.slice();
        const index = pending.findIndex(matches);
        if (unchanged) {
            if (index >= 0)
                pending.splice(index, 1);
        } else {
            pending[index >= 0 ? index : pending.length] = {
                scope: profile.draftScope, identityId: identity.id, address: identity.address, signature
            };
        }
        changes = pending;
        // A sync may change the default sender while the editor has focus.
        selectedScope = profile.draftScope;
        selectedIdentity = identity.id;
        edited();
    }

    // Keep text edits local to the selected address, including when the
    // directory is refreshed or an earlier save in the same dialog succeeds.
    onDraftChanged: {
        if (editor.text !== draft.text) {
            editor.text = draft.text;
            editor.cursorPosition = 0;
        }
    }

    function preview() {
        const message = qsTr("Thanks for the update.");
        const signature = Signatures.format(draft.text);
        if (!draft.replies)
            return message + signature;
        const quote = "\n\n" + qsTr("> Can we meet on Friday?");
        return message + (draft.placement === "afterQuote" ? quote + signature : signature + quote);
    }

    component Caption: Label {
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
    }

    GridLayout {
        Layout.fillWidth: true
        visible: root.accounts.length > 0
        columns: 2
        columnSpacing: 12
        rowSpacing: 8
        Caption { text: qsTr("Account") }
        ShellComboBox {
            id: account
            objectName: "emailSignatureAccount"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 40
            enabled: root.editable && (root.accounts.length > 1 || !root.profile)
            Accessible.name: qsTr("Signature account")
            textRole: "name"
            valueRole: "scope"
            model: root.accounts.map(row => ({
                name: (row.accountName || qsTr("Mail account")).replace(/</g, "＜"), scope: row.draftScope
            }))
            currentValue: root.profile?.draftScope ?? ""
            onModelChanged: if (popup?.visible) popup.close()
            onActivated: index => {
                if (model[index] && model[index].scope !== root.selectedScope) {
                    root.selectedIdentity = "";
                    root.selectedScope = model[index].scope;
                }
            }
        }
        Caption { text: qsTr("From") }
        EmailIdentityBox {
            id: sender
            objectName: "emailSignatureIdentity"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 40
            enabled: root.editable && (identities.length > 1 || (identities.length && !selected))
            profile: root.profile
            identityId: root.selectedIdentity || profile?.suggestedIdentityId
                || profile?.defaultIdentityId || identities[0]?.id || ""
            onChosen: id => root.selectedIdentity = id
        }
    }

    Caption {
        objectName: "emailSignatureStatus"
        Layout.fillWidth: true
        visible: !root.identity
        wrapMode: Text.Wrap
        text: !root.accounts.length ? qsTr("Enable an email account to set up signatures.")
            : !root.profile ? qsTr("Choose an available account.")
            : sender.verificationHelp || (sender.identities.length ? qsTr("Choose a verified From address.")
                : qsTr("Sync this account to check its verified From addresses."))
        color: ShellTheme.onSurfaceMuted
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !!root.identity
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Caption {
                Layout.fillWidth: true
                text: qsTr("Signature")
                font.weight: Font.DemiBold
            }
            Caption {
                text: qsTr("%1 / 4096").arg(editor.length)
                font.pixelSize: 12
                color: editor.length > 4096 ? ShellTheme.error : ShellTheme.onSurfaceMuted
            }
            EmailButton {
                objectName: "emailSignatureClear"
                text: qsTr("Clear")
                Accessible.name: qsTr("Clear signature")
                implicitHeight: 32
                horizontalPadding: 10
                enabled: root.editable && root.hasText
                onClicked: {
                    editor.clear();
                    editor.forceActiveFocus(Qt.TabFocusReason);
                }
            }
        }
        ShellScrollView {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 96
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ShellTextArea {
                id: editor
                objectName: "emailSignatureText"
                Accessible.name: qsTr("Plain-text signature")
                placeholderText: qsTr("Enter a name, role or contact details…")
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                padding: 10
                selectByMouse: true
                readOnly: !root.editable
                onTextChanged: if (text !== root.draft.text) root.update({text})
                Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: width >= newMessages.implicitWidth + replies.implicitWidth + columnSpacing ? 2 : 1
            rowSpacing: 0
            columnSpacing: 8
            ShellSwitch {
                id: newMessages
                objectName: "emailSignatureNew"
                Layout.fillWidth: true
                text: qsTr("New messages")
                enabled: root.editable && root.hasText
                checked: root.hasText && root.draft.newMessages
                onClicked: root.update({newMessages: checked})
            }
            ShellSwitch {
                id: replies
                objectName: "emailSignatureReplies"
                Layout.fillWidth: true
                text: qsTr("Replies & forwards")
                enabled: root.editable && root.hasText
                checked: root.hasText && root.draft.replies
                onClicked: root.update({replies: checked})
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.hasText && root.draft.replies
            spacing: 12
            Caption { text: qsTr("Placement") }
            ShellComboBox {
                id: placement
                objectName: "emailSignaturePlacement"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 40
                Accessible.name: qsTr("Signature placement")
                enabled: root.editable
                model: [qsTr("Before quoted text"), qsTr("After quoted text")]
                currentIndex: root.draft.placement === "afterQuote" ? 1 : 0
                onActivated: index => root.update({placement: index === 1 ? "afterQuote" : "beforeQuote"})
            }
        }
        Rectangle {
            Layout.fillWidth: true
            visible: root.hasText && Signatures.validText(root.draft.text)
            implicitHeight: example.implicitHeight + 24
            radius: ControlMetrics.fieldRadius
            color: ShellTheme.card
            border.color: ShellTheme.outline
            ColumnLayout {
                id: example
                anchors.fill: parent
                anchors.margins: 12
                spacing: 6
                Caption {
                    text: root.draft.replies ? qsTr("Reply preview") : qsTr("Preview")
                    color: ShellTheme.accentText
                    font.weight: Font.DemiBold
                    font.pixelSize: 13
                }
                Caption {
                    objectName: "emailSignaturePreview"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.hasText ? root.preview() : ""
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
            }
        }
    }
}
