pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "EmailAttachmentReminder.js" as AttachmentReminder

Item {
    id: root

    required property var mail
    property var contactBook: null
    required property var session
    required property var profile
    property string identityId: ""
    property string identityAddress: ""
    required property bool available
    required property bool lifecycleBlocked
    property string draftId: session.draft.draftId
    property string revision: session.draft.revision
    property bool checkpoint: !!session.draft.interrupted
    property bool recovered: checkpoint && !session.draft.fresh
    property bool copies: !!session.draft.cc || !!session.draft.bcc
    property bool initialized: false
    property int edits: 0
    property int savedEdits: 0
    property int submitted: 0
    property string pending: ""
    property bool finishing: false
    property bool copying: false
    property bool reviewing: false
    property bool preparingTemplate: false
    property bool templateOpen: false
    property bool queueUnconfirmed: false
    property bool editingCopy: false
    property string actionError: ""
    property bool closeWindow: false
    property bool conflict: false
    property bool uncertainCreation: false
    property string error: ""
    readonly property bool dirty: edits !== savedEdits
    readonly property bool unsavedChanges: dirty || !!pending || finishing || copying || reviewing || confirm.visible || attachments.busy || actions.busy || spelling.busy || formatButton.busy
        || toField.inputMethodComposing || ccField.inputMethodComposing || bccField.inputMethodComposing
        || subjectField.inputMethodComposing || message.inputMethodComposing
    readonly property bool locked: lifecycleBlocked || preparingTemplate || templateOpen || queueUnconfirmed || finishing || copying || reviewing || pending === "discard" || !available
    readonly property bool small: height < 630 || width < 600
    readonly property var fields: [toField, ccField, bccField]
    // The fields consume mailbox strings. Keep the source separate from
    // matching, chip editing and the draft's private exclusion list.
    readonly property var recipientCandidates: {
        const history = mail.recipientHistory;
        return available && history?.scope === session.scope && history.enabled && !history.busy && !history.error
            ? Array.from(history.recipients) : [];
    }
    readonly property bool contactsReady: !!contactBook && available && !!profile?.syncEligible
        && profile.draftScope === session.scope && !lifecycleBlocked
    readonly property var contactCandidates: contactsReady && contactBook.granted
        ? Array.from(contactBook.candidates || []) : []
    property var pendingPicker: null
    onContactsReadyChanged: if (!contactsReady) pendingPicker = null
    onContactBookChanged: pendingPicker = null

    function pickFor(field) {
        if (!contactsReady || contactBook.busy || locked)
            return;
        actionError = "";
        pendingPicker = field;
        if (!contactBook.pick()) {
            pendingPicker = null;
            actionError = contactBook.error || qsTr("Couldn’t open Contacts.");
        }
    }

    readonly property bool contactsBusy: !!contactBook?.busy
    onContactsBusyChanged: {
        // A successful picker clears busy immediately before emitting picked.
        const field = pendingPicker;
        if (field && !contactsBusy) {
            Qt.callLater(() => {
                if (root.pendingPicker === field && !root.contactsBusy) {
                    root.pendingPicker = null;
                    root.actionError = root.contactBook?.error || "";
                }
            });
        }
    }
    Connections {
        target: root.contactBook
        function onPicked(rawMailbox) {
            const field = root.pendingPicker;
            root.pendingPicker = null;
            if (field && root.contactsReady && !root.locked && !confirm.visible && !actions.busy)
                root.actionError = field.appendPicked(rawMailbox);
        }
    }
    readonly property bool suggesting: fields.some(field => field.suggestionsOpen)
    readonly property var editingField: fields.find(field => field.editing) || null
    readonly property var review: reviewAddresses()
    property int nextIssue: 0
    readonly property bool empty: !toField.length && !ccField.length && !bccField.length
        && !subjectField.length && (!message.length || signature.onlySignature) && !attachments.count
    readonly property bool leaveOnly: conflict || queueUnconfirmed || !available
    readonly property var inputMethod: Qt.inputMethod
    property var formatter: null
    readonly property string formatting: formatter ? formatter.formatting : session.draft.formatting || ""
    signal finished(bool closeWindow)
    signal outboxRequested()
    signal templateRequested(string subject, string plainBody)

    function reviewAddresses() {
        const seen = new Set();
        const warnings = [[], [], []];
        const issues = [];
        let invalid = 0;
        let repeated = 0;
        let entryError = "";
        for (let i = 0; i < fields.length; ++i) {
            const field = fields[i];
            if (field.entryError) {
                entryError = entryError || field.entryError;
                issues.push({field, index: field.chipCount});
            }
            field.recipients.forEach((item, index) => {
                if (item.key && seen.has(item.key)) {
                    warnings[i][index] = qsTr("Duplicate recipient");
                    ++repeated;
                } else if (item.key) {
                    seen.add(item.key);
                } else if (item.raw && (index < field.chipCount || field.checkingTail)) {
                    warnings[i][index] = qsTr("Check this address");
                    ++invalid;
                } else {
                    return;
                }
                if (warnings[i][index])
                    issues.push({field, index});
            });
        }
        const summary = entryError || [invalid ? (invalid === 1 ? qsTr("Check 1 address") : qsTr("Check %1 addresses").arg(invalid)) : "",
               repeated ? (repeated === 1 ? qsTr("1 duplicate") : qsTr("%1 duplicates").arg(repeated)) : ""]
                .filter(Boolean).join(" · ");
        return {warnings, issues, summary};
    }

    function reviewNext() {
        if (!review.issues.length)
            return;
        const issue = review.issues[nextIssue % review.issues.length];
        ++nextIssue;
        if (issue.field !== toField)
            copies = true;
        issue.field.focusAt(issue.index);
    }

    Component.onCompleted: {
        // The account default is a starting choice for a new draft only.
        // A later refresh must not silently reassign a recovered message.
        identityId = session.draft.identityId || (revision === "0" ? profile?.suggestedIdentityId || "" : "");
        identityAddress = session.draft.identityAddress || sender.selected?.address || "";
        if (mail.attachFormatting)
            formatter = mail.attachFormatting(message.textDocument, session.draft.formatting || "");
        signature.initialize(session.draft);
        initialized = true;
        if (available)
            mail.requestRecipientHistory(session.scope, "load", "");
        const linked = session.draft.fresh === "mailto";
        if ((linked || session.draft.fresh === "template") && !empty)
            edited();
        if ((!linked && revision === "0") || (session.draft.fresh && !session.draft.to)) {
            toField.forceActiveFocus();
        } else {
            if (session.draft.fresh)
                message.cursorPosition = linked ? session.draft.plainBody.length : 0;
            message.forceActiveFocus();
        }
    }

    onProfileChanged: {
        if (initialized && revision === "0" && !pending && !identityId && profile?.suggestedIdentityId) {
            identityId = profile.suggestedIdentityId;
            identityAddress = sender.selected?.address || "";
            signature.selectSender(sender.selected?.signature);
        }
    }

    // Start on the first edit rather than waiting for a pause in typing.
    function edited() {
        if (!initialized)
            return;
        ++edits;
        actionError = "";
        if (!conflict) {
            error = "";
            schedule();
        }
    }

    function schedule() {
        if (dirty && !pending && !finishing && !conflict && !error && available
                && !confirm.visible && !autosave.running)
            autosave.start();
    }

    function draftValues(interrupted) {
        const values = {draftId, revision, to: toField.text, cc: ccField.text, bcc: bccField.text,
            subject: subjectField.text, plainBody: message.text, interrupted, includeAttachments: true};
        if (identityId)
            values.identityId = identityId;
        if (formatting)
            values.formatting = formatting;
        if (identityId && signature.range)
            values.signatureRange = signature.range;
        return values;
    }

    function duplicate() {
        if (locked || conflict || empty || attachments.busy || confirm.visible)
            return;
        if (sender.missing) {
            actionError = qsTr("Choose an available From address before duplicating this draft.");
            return;
        }
        inputMethod.commit();
        actionError = "";
        copying = true;
        save();
    }

    function prepareTemplate() {
        if (locked || conflict || attachments.busy || confirm.visible)
            return;
        inputMethod.commit();
        actionError = "";
        preparingTemplate = true;
        save();
    }

    function copyTemplateText() {
        preparingTemplate = false;
        let text = message.text;
        if (signature.range)
            text = text.slice(0, signature.start) + text.slice(signature.start + signature.length);
        // A tracked reply boundary is relative to the unsigned text.
        if (signature.quote >= 0)
            text = String(text).slice(0, signature.quote);
        if (!subjectField.text.trim() && !text.trim()) {
            actionError = qsTr("Add a subject or message before saving a template.");
            return;
        }
        templateRequested(subjectField.text, text);
    }

    function reviewSend() {
        if (!reviewSendButton.enabled)
            return;
        inputMethod.commit();
        for (const field of fields)
            field.acceptEntry(true);
        if (review.issues.length) {
            reviewNext();
            return;
        }
        if (sender.missing) {
            actionError = qsTr("Choose an available From address before reviewing.");
            return;
        }
        if (!toField.length && !ccField.length && !bccField.length) {
            actionError = qsTr("Enter at least one recipient.");
            toField.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        actionError = "";
        reviewing = true;
        save();
    }

    function save() {
        if (pending || !available || conflict || confirm.visible)
            return;
        autosave.stop();
        if (formatter?.overLimit || (!formatter && formatting)) {
            finishing = false;
            copying = false;
            reviewing = false;
            preparingTemplate = false;
            error = formatter ? qsTr("Shorten the message or clear formatting to save it.")
                : qsTr("Formatting could not be restored. Reopen this draft before editing.");
            return;
        }
        if (revision === "0" && empty && !uncertainCreation) {
            copying = false;
            preparingTemplate = false;
            savedEdits = edits;
            if (finishing)
                finished(closeWindow);
            return;
        }
        // Complete any outstanding save before copying. Opening a recovered
        // draft just to duplicate it should leave its recovery marker intact.
        const finalize = finishing || (copying && !recovered);
        if (!dirty && !(finalize && checkpoint)) {
            if (preparingTemplate) {
                copyTemplateText();
            } else if (reviewing) {
                // Review the saved revision only after every edit has been acknowledged.
                pending = "review";
                mail.requestDraft("review", session.scope, {draftId, revision});
            } else if (copying) {
                pending = "duplicate";
                mail.requestDraft("duplicate", session.scope, draftValues(false));
            } else if (finishing) {
                finished(closeWindow);
            }
            return;
        }
        error = "";
        submitted = edits;
        pending = finishing || copying ? "final" : "save";
        mail.requestDraft("save", session.scope, draftValues(pending !== "final"));
    }

    function finish(quit) {
        if (lifecycleBlocked || preparingTemplate || templateOpen || confirm.visible || finishing || copying || reviewing || pending === "discard" || attachments.busy || actions.busy || spelling.busy || formatButton.busy)
            return;
        inputMethod.commit();
        if (leaveOnly) {
            if (!dirty && !pending)
                finished(quit);
            return;
        }
        closeWindow = quit;
        finishing = true;
        save();
    }

    function saveCopy() {
        if (locked || pending || !conflict || attachments.busy)
            return;
        if (sender.missing) {
            error = qsTr("Choose an available From address before saving a copy.");
            return;
        }
        draftId = mail.newDraftId();
        if (attachments.store)
            attachments.store.copyTo(draftId);
        revision = "0";
        uncertainCreation = false;
        checkpoint = false;
        conflict = false;
        ++edits;
        finish(false);
    }

    function discard() {
        if (lifecycleBlocked || pending)
            return;
        if (confirm.localOnly || revision === "0") {
            finished(false);
            return;
        }
        if (!available || conflict)
            return;
        pending = "discard";
        mail.requestDraft("discard", session.scope, {draftId, revision});
    }

    onAvailableChanged: {
        if (available) {
            if (initialized)
                mail.requestRecipientHistory(session.scope, "load", "");
            schedule();
        } else {
            autosave.stop();
            actions.cancel();
            attachments.cancel();
            sendReview.close();
            reviewing = false;
            preparingTemplate = false;
            finishing = false;
            copying = false;
        }
    }
    onLifecycleBlockedChanged: if (lifecycleBlocked) {
        preparingTemplate = false;
        actions.cancel();
        attachments.cancel();
    }
    Timer {
        id: autosave
        interval: 650
        onTriggered: root.save()
    }
    Connections {
        target: root.mail
        function onDraftFinished(operation, scope, result, error) {
            const action = root.pending;
            if (scope !== root.session.scope || !action
                    || operation !== (action === "final" ? "save" : action))
                return;
            root.pending = "";
            if (action === "review" || action === "queue") {
                // The saved revision may already be locked in the Outbox.
                // Never save another edit or create a copy on a lost reply.
                if (action === "queue" && result.unconfirmed) {
                    root.queueUnconfirmed = true;
                    root.reviewing = false;
                    root.actionError = error;
                    sendReview.close();
                    return;
                }
                if (!root.reviewing || !root.available)
                    return;
                if (error || root.dirty || (action === "review"
                        && (result.draftId !== root.draftId || result.revision !== root.revision))) {
                    root.reviewing = false;
                    sendReview.close();
                    root.actionError = error || qsTr("This draft changed. Review it again.");
                    return;
                }
                if (action === "review") {
                    // Inspect only the saved revision, once per review. The
                    // attachment inventory belongs to that same revision.
                    const remind = root.mail.attachmentReminders && !result.attachments?.length
                        && AttachmentReminder.mentioned(result.subject, result.plainBody, signature.range);
                    sendReview.show(result, remind);
                } else {
                    sendReview.close();
                    root.outboxRequested();
                }
                return;
            }
            if (action === "duplicate") {
                root.copying = false;
                if (error) {
                    root.actionError = qsTr("Couldn’t confirm the copy. Check Local drafts before trying again.");
                    return;
                }
                root.draftId = result.draftId;
                root.revision = result.revision;
                root.recovered = false;
                root.checkpoint = false;
                root.editingCopy = true;
                message.forceActiveFocus(Qt.TabFocusReason);
                return;
            }
            if (error) {
                // A lost reply can leave a first autosave on disk. With no
                // confirmed revision we can only discard the in-memory edits.
                if (root.revision === "0")
                    root.uncertainCreation = true;
                root.finishing = false;
                root.copying = false;
                root.preparingTemplate = false;
                root.reviewing = false;
                root.conflict = !!result.conflict;
                root.error = root.conflict ? qsTr("This draft changed or was removed. Save your edits as a new copy.") : error;
                return;
            }
            if (action === "discard") {
                root.finished(false);
                return;
            }
            // A reply acknowledges only the text sent with that request.
            root.revision = result.revision;
            root.uncertainCreation = false;
            root.checkpoint = action !== "final";
            root.recovered = false;
            root.savedEdits = root.submitted;
            if (root.finishing || root.copying || root.reviewing || root.preparingTemplate)
                root.save();
            else
                root.schedule();
        }
    }

    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        enabled: reviewSendButton.enabled && reviewSendButton.visible
        onActivated: root.reviewSend()
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: !spelling.busy && !root.locked && !root.conflict && !confirm.visible && !attachments.busy && !actions.busy && !formatButton.busy
        onActivated: {
            root.inputMethod.commit();
            root.save();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: !root.suggesting && !spelling.busy && !root.locked && (!root.conflict || !!root.editingField) && !confirm.visible && !sender.popup.visible
            && !attachments.busy && !actions.busy && !formatButton.busy && !toField.inputMethodComposing && !ccField.inputMethodComposing && !bccField.inputMethodComposing
        onActivated: root.editingField ? root.editingField.revert() : root.finish(false)
    }

    component AddressField: EmailRecipientField {
        id: field
        candidates: root.recipientCandidates
        contactCandidates: root.contactCandidates
        pickerAvailable: root.contactsReady
        pickerBusy: root.contactsBusy
        onPickRequested: root.pickFor(field)
        excludedKeys: {
            const keys = [];
            for (const other of root.fields) {
                if (other !== field)
                    for (const recipient of other.recipients)
                        if (recipient.key) keys.push(recipient.key);
            }
            return keys;
        }
        compact: root.small
        readOnly: root.locked
        onTextChanged: root.edited()
    }

    component Caption: Label {
        Layout.preferredWidth: 60
        color: ShellTheme.onSurfaceMuted
        font.weight: Font.Medium
    }

    ShellSectionBackground {
        anchors.centerIn: parent
        width: Math.min(root.width, 960)
        height: root.height

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: root.small ? 12 : ControlMetrics.precise ? 18 : 26
            spacing: root.small ? 6 : 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Rectangle {
                    implicitWidth: root.small ? 38 : 46
                    implicitHeight: implicitWidth
                    radius: ControlMetrics.fluid ? height / 2 : ControlMetrics.menuRadius
                    color: ShellTheme.primaryContainer
                    EmailIcon {
                        anchors.centerIn: parent
                        name: "drafts"
                        implicitWidth: 22
                        implicitHeight: 22
                        color: ShellTheme.primaryContainerForeground
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label {
                        objectName: "emailDraftTitle"
                        text: root.editingCopy ? qsTr("Draft copy")
                            : root.session.draft.fresh === "reply" ? qsTr("Reply")
                            : root.session.draft.fresh === "replyAll" ? qsTr("Reply All")
                            : root.session.draft.fresh === "forward" ? qsTr("Forward")
                            : root.session.draft.revision === "0" ? qsTr("New draft") : qsTr("Edit draft")
                        color: ShellTheme.onSurface
                        font.pixelSize: root.small || ControlMetrics.precise ? 18 : 22
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        objectName: "emailDraftFrom"
                        text: sender.visible ? root.session.account : qsTr("From  %1").arg(root.session.account)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 13
                        color: ShellTheme.onSurfaceMuted
                    }
                }
                Label {
                    objectName: "emailSaveStatus"
                    text: root.queueUnconfirmed ? qsTr("Check Outbox")
                        : root.pending === "discard" ? qsTr("Discarding…")
                        : !root.available ? qsTr("Read-only")
                        : root.pending === "review" ? qsTr("Checking…")
                        : root.pending === "queue" ? qsTr("Queuing…")
                        : root.copying ? qsTr("Duplicating…")
                        : attachments.importing ? qsTr("Attaching…")
                        : root.error ? qsTr("Needs attention")
                        : root.pending ? qsTr("Saving…")
                        : root.dirty ? qsTr("Unsaved changes")
                        : root.recovered ? qsTr("Recovered")
                        : root.revision !== "0" ? qsTr("Saved locally") : qsTr("Local only")
                    color: root.error ? ShellTheme.error : ShellTheme.accentText
                    font.weight: Font.Medium
                }
                EmailDraftActions {
                    id: actions
                    compact: root.small
                    enabled: !!store && !formatButton.busy && !spelling.busy && !root.locked && !root.conflict && !root.empty
                        && !attachments.busy && !confirm.visible
                    store: attachments.store
                    scope: root.session.scope
                    draftId: root.draftId
                    to: toField.text
                    cc: ccField.text
                    subject: subjectField.text
                    plainBody: message.text
                    formatting: root.formatting
                    onDuplicate: root.duplicate()
                    onSaveTemplate: root.prepareTemplate()
                    onReviewing: root.actionError = ""
                    onCheckAddress: (carbonCopy, index) => {
                        root.actionError = carbonCopy ? qsTr("Check the Cc address before exporting.")
                            : qsTr("Check the To address before exporting.");
                        if (carbonCopy)
                            root.copies = true;
                        const field = carbonCopy ? ccField : toField;
                        Qt.callLater(() => field.focusAt(index));
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            RowLayout {
                Layout.fillWidth: true
                visible: sender.identities.length > 0 || !!root.identityId
                Caption { text: qsTr("From") }
                EmailIdentityBox {
                    id: sender
                    objectName: "emailDraftIdentity"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: root.small ? 34 : 42
                    profile: root.profile
                    identityId: root.identityId
                    savedAddress: root.identityAddress
                    enabled: !root.locked && identities.length > 0
                    onChosen: (id, address) => {
                        if (id === root.identityId)
                            return;
                        root.inputMethod.commit();
                        const next = sender.identities.find(row => row.id === id && row.address === address);
                        if (!next || !signature.selectSender(next.signature))
                            return;
                        root.identityId = id;
                        root.identityAddress = address;
                        root.edited();
                    }
                }
                EmailDraftSignature {
                    id: signature
                    editor: message
                    settings: sender.selected?.signature ?? null
                    locked: root.locked
                    implicitHeight: sender.implicitHeight
                    onProblem: detail => root.actionError = detail
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Caption { text: qsTr("To") }
                AddressField {
                    id: toField
                    objectName: "emailDraftTo"
                    text: root.session.draft.to || ""
                    placeholderText: qsTr("Recipients")
                    caption: qsTr("To")
                    warnings: root.review.warnings[0]
                }
                EmailButton {
                    objectName: "emailDraftCopies"
                    implicitHeight: toField.implicitHeight
                    text: qsTr("Cc / Bcc")
                    checkable: true
                    checked: root.copies
                    enabled: !root.locked
                    onClicked: root.copies = checked
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.copies
                Caption { text: qsTr("Cc") }
                AddressField {
                    id: ccField
                    objectName: "emailDraftCc"
                    text: root.session.draft.cc || ""
                    caption: qsTr("Cc")
                    warnings: root.review.warnings[1]
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.copies
                Caption { text: qsTr("Bcc") }
                AddressField {
                    id: bccField
                    objectName: "emailDraftBcc"
                    text: root.session.draft.bcc || ""
                    caption: qsTr("Bcc")
                    warnings: root.review.warnings[2]
                }
            }
            EmailButton {
                id: reviewButton
                objectName: "emailRecipientReview"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: root.small ? 26 : 32
                verticalPadding: 0
                horizontalPadding: 10
                visible: root.review.issues.length > 0
                enabled: !root.locked
                text: root.review.summary
                Accessible.name: qsTr("Review recipients · %1").arg(text)
                onClicked: root.reviewNext()
                background: ControlSurface {
                    restingColor: ShellTheme.warningContainer
                    focused: reviewButton.visualFocus
                    radius: ControlMetrics.fieldRadius
                }
                contentItem: RowLayout {
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.review.summary
                        font.pixelSize: 13
                        elide: Text.ElideRight
                        color: ShellTheme.warningContainerForeground
                    }
                    Label {
                        text: qsTr("Review")
                        font.weight: Font.DemiBold
                        font.pixelSize: 13
                        color: ShellTheme.warningContainerForeground
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Caption { text: qsTr("Subject") }
                ShellTextField {
                    id: subjectField
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: root.small ? 34 : 42
                    readOnly: root.locked
                    selectByMouse: true
                    font.pixelSize: 15
                    onTextChanged: root.edited()
                    objectName: "emailDraftSubject"
                    text: root.session.draft.subject || ""
                    font.weight: Font.DemiBold
                    Accessible.name: qsTr("Subject")
                }
                EmailFormattingButton {
                    id: formatButton
                    editor: message
                    formatter: root.formatter
                    implicitHeight: subjectField.implicitHeight
                    enabled: !root.locked && !spelling.busy && !actions.busy && !attachments.busy
                        && !confirm.visible && !sender.popup.visible
                    onChanged: root.edited()
                    onProblem: error => root.actionError = error
                }
                EmailSpelling {
                    id: spelling
                    engine: root.mail.spelling ?? null
                    subject: subjectField
                    body: message
                    locked: root.locked || confirm.visible || actions.busy || formatButton.busy || attachments.busy || sender.popup.visible
                    implicitHeight: subjectField.implicitHeight
                }
            }
            ShellScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 52
                Layout.minimumWidth: 0
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ShellTextArea {
                    id: message
                    objectName: "emailDraftBody"
                    Accessible.name: qsTr("Message")
                    text: root.session.draft.plainBody || ""
                    placeholderText: qsTr("Write your message…")
                    textFormat: TextEdit.PlainText
                    persistentSelection: true
                    wrapMode: TextEdit.Wrap
                    padding: 14
                    font.pixelSize: 16
                    readOnly: root.locked
                    selectByMouse: true
                    tabStopDistance: 42
                    onTextChanged: root.edited()
                }
            }

            EmailAttachmentBar {
                id: attachments
                Layout.fillWidth: true
                visible: !!store
                store: root.mail.attachmentStore ?? null
                locked: root.locked || confirm.visible || actions.busy || formatButton.busy || spelling.busy
                compact: root.small
                onEdited: root.edited()
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    objectName: "emailDraftNotice"
                    text: !root.available ? qsTr("This account is unavailable. Copy your text before leaving or reconnect the account.")
                        : root.error || root.actionError || attachments.status || (sender.missing
                        ? sender.verificationHelp || qsTr("This From address is unavailable. Sync the account or choose another address.")
                        : root.editingCopy ? qsTr("Editing a separate copy. The original is still in Local drafts.")
                        : root.recovered ? qsTr("Restored the last autosave from an interrupted session.")
                        : (root.session.draft.fresh === "reply" || root.session.draft.fresh === "replyAll")
                            && !root.session.draft.to && !toField.length ? qsTr("No reply address was available. Enter a recipient in To.")
                        : sender.verificationHelp || (root.profile.sendingProvider
                        ? qsTr("Drafts stay on this device. Review and send from the Outbox.")
                        : qsTr("Drafts stay on this device. Sending is unavailable for this account.")))
                    textFormat: Text.PlainText
                    color: !root.available || root.error || root.actionError || attachments.failed || sender.missing
                        ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                EmailButton {
                    objectName: "emailDraftShowInFolder"
                    text: qsTr("Show in Folder")
                    implicitHeight: 34
                    visible: !!attachments.store?.canShowInFolder && !!attachments.status
                    enabled: root.available && !attachments.locked && !attachments.busy
                    onClicked: attachments.store.showInFolder()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                EmailButton {
                    objectName: "emailDraftDiscard"
                    text: root.leaveOnly || root.uncertainCreation ? qsTr("Leave editor") : qsTr("Discard")
                    enabled: !root.lifecycleBlocked && !root.pending && !root.finishing && !root.copying && !root.reviewing && !attachments.busy && !actions.busy && !formatButton.busy
                    onClicked: {
                        autosave.stop();
                        if (root.queueUnconfirmed) {
                            root.finished(false);
                            return;
                        }
                        confirm.localOnly = root.leaveOnly || root.uncertainCreation;
                        confirm.open();
                    }
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    horizontalAlignment: Text.AlignHCenter
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    text: attachments.count ? qsTr("%1 / %2 MiB")
                        .arg(Qt.locale().formattedDataSize(attachments.store.totalBytes, 1))
                        .arg(attachments.store.totalLimit / 1048576) : ""
                }
                EmailButton {
                    objectName: "emailDraftDone"
                    visible: !root.queueUnconfirmed
                    highlighted: root.conflict
                    text: root.conflict ? qsTr("Save a copy") : qsTr("Save and close")
                    enabled: !root.locked && !attachments.busy && !actions.busy && !formatButton.busy
                    onClicked: root.conflict ? root.saveCopy() : root.finish(false)
                }
                EmailButton {
                    objectName: "emailCheckOutbox"
                    visible: root.queueUnconfirmed && root.available
                    text: qsTr("View Outbox")
                    highlighted: true
                    onClicked: root.outboxRequested()
                }
                EmailButton {
                    id: reviewSendButton
                    objectName: "emailReviewSend"
                    visible: !root.leaveOnly
                    highlighted: true
                    text: root.small ? qsTr("Review") : qsTr("Review message")
                    Accessible.name: qsTr("Review message for the local Outbox")
                    Accessible.description: qsTr("Ctrl+Enter")
                    enabled: !spelling.busy && !root.locked && !root.empty && !root.conflict && !attachments.busy
                        && !actions.busy && !formatButton.busy && !confirm.visible && !sender.popup.visible
                    onClicked: root.reviewSend()
                }
            }
        }
    }

    DropArea {
        id: fileDrop
        objectName: "emailDraftDrop"
        anchors.fill: parent
        enabled: !!attachments.store && !attachments.locked && !attachments.busy
        onEntered: drag => { drag.accepted = drag.hasUrls && !!(drag.supportedActions & Qt.CopyAction); }
        onDropped: drop => {
            if (drop.hasUrls && (drop.supportedActions & Qt.CopyAction)) {
                drop.accept(Qt.CopyAction);
                attachments.addFiles(drop.urls);
            }
        }
        Rectangle {
            visible: fileDrop.containsDrag
            anchors.fill: parent
            color: Qt.alpha(ShellTheme.primaryContainer, 0.94)
            radius: ControlMetrics.menuRadius
            border.width: 2
            border.color: ShellTheme.primary
            Label {
                anchors.centerIn: parent
                text: qsTr("Drop files to attach")
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: ShellTheme.primaryContainerForeground
            }
        }
    }

    EmailSendReview {
        id: sendReview
        account: root.session.account
        queuing: root.pending === "queue"
        onRejected: {
            root.reviewing = false;
            reviewSendButton.forceActiveFocus(Qt.TabFocusReason);
        }
        onAttachRequested: {
            if (!root.reviewing)
                return;
            root.reviewing = false;
            if (root.available && !root.lifecycleBlocked)
                attachments.chooseFiles();
        }
        onQueueRequested: {
            if (missingAttachment || !root.reviewing || !root.available || root.pending || root.dirty)
                return;
            root.pending = "queue";
            root.mail.requestDraft("queue", root.session.scope, {draftId: root.draftId, revision: root.revision});
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailDraftConfirm"
        property bool localOnly: false
        anchors.centerIn: parent
        width: Math.min(400, parent.width - 20)
        title: !visible ? "" : localOnly ? qsTr("Leave without saving changes?") : qsTr("Discard this draft?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        contentItem: Label {
            text: !confirm.visible ? "" : confirm.localOnly ? qsTr("Unsaved edits will be lost. Saved drafts won’t be deleted.")
                : qsTr("This removes the draft, its autosaves and attached copies. Your original files are unchanged.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
        }
        onDiscarded: root.discard()
        onRejected: Qt.callLater(root.schedule)
    }
}
