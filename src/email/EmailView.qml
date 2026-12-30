pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    property bool htmlAvailable: false
    required property var mail
    property var contactBook: null
    required property var preferences
    property bool lifecycleBlocked: false
    property string selectedProfileId: ""
    property string selectedFolderId: ""
    property string selectedMessageId: ""
    property string localSelection: ""
    property int compactPage: 0
    readonly property bool compact: width < 900
    readonly property bool sideBySide: preferences.readingPane !== "hidden"
    readonly property bool readerModal: drafts.templatesOpen || chooseAccount.visible || mailtoDialog.visible || replyDialog.visible
        || linkReview.visible || contactDialog.visible || rsvp.visible || !!(attachments.item as EmailReceivedAttachments)?.modal
    readonly property bool canRespond: mail.available && !mail.busy && !lifecycleBlocked && !downloading
        && !readerModal && !drafts.editing && !drafts.pending && !previewLoader.active
        && !preferencesDialog.visible && !messagePicker.visible && !closeDialog.visible
    readonly property bool calendarReady: canRespond && !localBusy && !syncing && !messageList.selecting
        && !!mail.reviewCalendarSuggestion && !!mail.dismissCalendarSuggestion && !mail.reading?.calendarBusy
        && !!selectedMessage.messageId && mail.reading?.messageId === selectedMessage.messageId
    readonly property bool downloading: mail.transfer?.state === "downloading"
    readonly property bool unsavedChanges: preferencesDialog.dirty || drafts.unsavedChanges || !!preview?.busy
        || replyDialog.saving || rsvp.saving || !!mail.receivedStore?.exporting
    property var flagRequest: null
    property var failedFlags: null
    readonly property bool changingFlags: !!flagRequest || mail.changingFlags === true
    readonly property bool snoozed: selectedProfile.role === "snoozed"
    readonly property bool snoozeReady: !!mail.setSnooze && !mail.searchActive && !mail.changingSnooze && !snooze.pending
        && canRespond && !readingPending && !syncing && !changingFlags && !messageList.selecting
        && !messageList.filtering && !organization.pending && !organization.visible
    readonly property bool canManage: syncTarget && mail.available && !!mail.setMessageFlag
    readonly property bool canOrganize: canManage && !!mail.organizeMessages
    readonly property bool flagsReady: canManage && canRespond && !readingPending && !syncing && !snooze.visible && !snooze.pending
        && !messageList.filtering && !changingFlags && !organization.pending && !organization.visible
    readonly property string flagScope: JSON.stringify([selectedProfileId, selectedFolderId,
        selectedProfile.unified ? profiles.filter(item => item.syncEligible && !item.unified)
            .map(item => item.draftScope).sort() : selectedProfile.draftScope])
    readonly property bool localBusy: snooze.visible || snooze.pending || messageList.filtering || changingFlags
        || organization.pending || organization.visible || drafts.discarding || outbox.busy || outbox.confirming
    readonly property bool navigationBlocked: lifecycleBlocked || unsavedChanges || localBusy || readerModal
        || downloading || drafts.editing || drafts.confirmingDiscard || drafts.selecting || drafts.sortOpen
        || !!drafts.pending || messageList.selecting || messagePicker.visible || preferencesDialog.visible
        || previewLoader.active || readingDialog.visible || closeDialog.visible
    readonly property bool commandsReady: !navigationBlocked && !messageDrop.containsDrag && !mail.smartMailboxBusy
        && (!showDrafts || drafts.ready)
    readonly property bool canCompose: commandsReady && mail.available && !mail.busy && !readingPending
        && composeAccounts.length > 0
    property bool openingDraft: false
    readonly property bool canOpenMessage: !!mail.messagePreview && !lifecycleBlocked && !drafts.editing && !localBusy
        && !readerModal && !downloading
        && (!drafts.pending || drafts.pending === "list") && !drafts.confirmingDiscard && !previewLoader.active
        && !preferencesDialog.visible && !readingDialog.visible && !closeDialog.visible
    readonly property EmailMessagePreview preview: previewLoader.item as EmailMessagePreview
    readonly property bool submitting: !!outbox.submission && !outbox.waiting
    readonly property bool canClose: !submitting && !messagePicker.visible && !preview?.busy && !readerModal
        && !lifecycleBlocked && !preferences.busy && !mail.busy && !preferencesDialog.awaitingSave
    property alias preferencesEditor: preferencesDialog
    // Qt exposes the client's QVariantList properties as array-like sequences.
    readonly property var profiles: Array.from(mail.profiles || [])
    readonly property var folders: Array.from(mail.folders || [])
    readonly property var messages: Array.from(mail.messages || [])
    readonly property var selectedProfile: profileById(selectedProfileId)
    // A unified mailbox has no grant. Bind only to the authorized source
    // of the open message, the active draft, or the preferences selection.
    readonly property var contactTarget: {
        if (!contactBook || !mail.available || lifecycleBlocked)
            return null;
        const scope = preferencesDialog.visible ? preferencesDialog.contactProfile?.draftScope
            : drafts.editing ? drafts.session?.scope : previewLoader.active ? preview?.scope
            : selectedMessageId && selectedMessageId === mail.reading?.messageId ? mail.reading.sourceScope : "";
        const profile = scope && profiles.find(row => !row.unified && row.syncEligible && row.draftScope === scope);
        return profile ? {scope, label: profile.accountName || qsTr("Mail account"),
                          suggest: drafts.editing || preferencesDialog.visible} : null;
    }
    readonly property string contactScope: contactTarget?.scope || ""
    readonly property string contactBinding: JSON.stringify(contactTarget)
    property string boundContacts: ""
    readonly property var activeContacts: contactScope && contactBinding === boundContacts ? contactBook : null
    onContactBindingChanged: bindContacts()
    onContactBookChanged: bindContacts()

    function bindContacts() {
        boundContacts = "";
        if (contactBook) {
            contactBook.bindProfile(contactTarget?.scope || "", contactTarget?.label || "", !!contactTarget?.suggest);
            boundContacts = contactBinding;
        }
    }

    readonly property var composeAccounts: {
        const eligible = selectedProfile.unified ? profiles.filter(row => !row.unified && row.syncEligible) : [selectedProfile];
        return eligible.filter(row => !!row.draftScope).map(row => {
            const address = Array.from(row.identities || []).find(item => item.id === row.suggestedIdentityId)?.address;
            const label = address && address !== row.accountName ? qsTr("%1 · %2").arg(row.accountName).arg(address) : row.accountName;
            return {profileId: row.profileId, scope: row.draftScope, label};
        });
    }
    readonly property bool localOutbox: !!selectedProfile.draftScope && !selectedFolderId && localSelection === "outbox"
    readonly property bool showOutbox: localOutbox && !drafts.editing && (!compact || compactPage === 1)
    readonly property bool localDrafts: !!selectedProfile.draftScope && !selectedFolderId && !localOutbox
        && (localSelection === "drafts" || !selectedProfile.syncEligible)
    readonly property bool showDrafts: drafts.editing || (localDrafts && (!compact || compactPage === 1))
    readonly property bool syncTarget: !snoozed && !localDrafts && !localOutbox && selectedProfile.syncEligible === true
    readonly property bool syncing: selectedProfile.syncing === true
    readonly property bool readingPending: (mail.reading?.state === "loading" && !mail.reading.waitingForSend)
        || downloading || readerModal
    readonly property var selectedFolder: folderById(selectedProfileId, selectedFolderId)
    readonly property bool showMessages: !!selectedFolder.folderId || (syncTarget && mail.searchActive === true)
    readonly property var visibleMessages: showMessages && selectedProfile.profileId
        ? messages.filter(message => message.profileId === selectedProfileId && message.folderId === selectedFolderId) : []
    readonly property var selectedMessage: messageById(selectedMessageId)
    readonly property string visibleMessageId: visible && Window.active && Window.window !== null
        && Window.window.visible && Window.window.visibility !== Window.Minimized
        && (reader.visible || readingDialog.opened) && mail.available && !lifecycleBlocked
        && !readerModal && !drafts.editing && !preferencesDialog.visible && !closeDialog.visible
        && !previewLoader.active && !messagePicker.visible && !messageDrop.containsDrag
        && !messageList.filtering && !snooze.visible && !organization.visible
        && selectedMessage.messageId && mail.reading?.messageId === selectedMessage.messageId
        && (mail.reading.state === "loaded" || mail.reading.state === "cached") ? selectedMessage.messageId : ""
    onVisibleMessageIdChanged: if (mail?.setVisibleMessage) mail.setVisibleMessage(visibleMessageId)

    readonly property bool showStatus: !profiles.length || (!showMessages && (!compact || compactPage === 1))
    signal closeRequested()

    function profileById(id) {
        return profiles.find(profile => profile.profileId === id) || {};
    }

    function folderById(profileId, id) {
        return folders.find(folder => folder.folderId === id && folder.profileId === profileId) || {};
    }

    function messageById(id) {
        return visibleMessages.find(message => message.messageId === id) || {};
    }

    function firstFolder(profileId) {
        const eligible = folders.filter(folder => folder.profileId === profileId && folder.selectable !== false);
        return eligible.find(folder => folder.folderId === mail.activeFolder)
            || eligible.find(folder => folder.role === "inbox") || eligible[0] || {};
    }

    function clearReader() {
        readingDialog.close();
        if (mail.reading?.messageId)
            mail.selectMessage("");
        selectedMessageId = "";
        if (compactPage === 2)
            compactPage = 1;
    }

    function changeFolder(profileId, folderId, local = "") {
        // Both folder and message identifiers can recur in another account.
        clearReader();
        if (profileId !== selectedProfileId || folderId !== selectedFolderId || local)
            messageList.query = "";
        if (local && mail.searchActive)
            mail.clearSearch();
        selectedProfileId = profileId;
        selectedFolderId = folderId;
        localSelection = local;
    }

    function newMessage() {
        if (!canCompose)
            return;
        notification.target = null;
        if (composeAccounts.length > 1)
            chooseAccount.open();
        else
            startMessage(composeAccounts[0]);
    }

    function startMessage(account) {
        if (!canCompose || !account || !composeAccounts.some(row =>
                row.profileId === account.profileId && row.scope === account.scope))
            return;
        editCreatedDraft(account.profileId, drafts.newDraft());
    }

    function editCreatedDraft(profileId, draft) {
        const profileChanged = selectedProfileId !== profileId;
        // Changing scope can synchronously request the drafts list. Wait
        // until the editor owns the new session before allowing a reload.
        openingDraft = true;
        changeFolder(profileId, "", "drafts");
        compactPage = 1;
        drafts.clearSelection();
        drafts.begin(draft);
        openingDraft = false;
        if (profileChanged)
            mail.selectProfile(profileId);
    }

    function reconcileSelection() {
        // Never retarget an open editor, even while the engine is restarting.
        if (drafts.editing)
            return;
        if (!profiles.length) {
            changeFolder("", "");
            compactPage = 0;
        } else if (!selectedProfile.profileId) {
            const id = profiles[0].profileId;
            changeFolder(id, firstFolder(id).folderId || "");
            compactPage = compact && localDrafts ? 1 : 0;
        } else if (localSelection && selectedProfile.draftScope) {
            // A mailbox refresh must not change the selected local folder.
            return;
        } else if (!mail.searchActive && (!selectedFolder.folderId || selectedFolder.selectable === false)) {
            changeFolder(selectedProfileId, firstFolder(selectedProfileId).folderId || "");
        } else if (selectedMessageId && !selectedMessage.messageId) {
            clearReader();
        }
    }

    // A notification can arrive before the first mailbox page. Reload the
    // account once to leave search and older pages, then resolve the exact
    // folder and message as the local pages become available.
    Timer {
        id: notification
        interval: 10000
        property var target: null
        readonly property bool blocked: root.navigationBlocked
        readonly property bool ready: !!target && !blocked && root.mail.available && !root.mail.busy
            && root.profiles.length > 0
        onBlockedChanged: if (blocked) target = null
        onReadyChanged: if (ready) Qt.callLater(advance)
        onTriggered: target = null

        function open(profileId, scope, folderId, messageId) {
            target = null;
            if (blocked || !profileId || !scope || !folderId || !messageId)
                return;
            target = {profileId, scope, folderId, messageId, step: "profile"};
            restart();
        }

        function advance() {
            if (!ready)
                return;
            const request = target;
            target = null;
            const profile = root.profileById(request.profileId);
            if (!profile.syncEligible || profile.unified || profile.draftScope !== request.scope)
                return;
            if (request.step === "profile") {
                messageList.query = "";
                root.selectProfile(request.profileId);
                request.step = "folder";
            } else {
                const folder = root.folderById(request.profileId, request.folderId);
                if (root.selectedProfileId !== request.profileId || !folder.folderId || folder.selectable === false)
                    return;
                if (request.step === "message") {
                    if (root.selectedFolderId === request.folderId && root.mail.activeFolder === request.folderId
                            && !root.mail.hasNewer && !root.mail.searchActive)
                        root.selectMessage(request.messageId);
                    return;
                }
                root.selectFolder(request.profileId, request.folderId);
                request.step = "message";
            }
            target = request;
        }
    }

    function selectProfile(profileId) {
        originalMail.key = "";
        originalMailUnavailable = false;
        notification.target = null;
        if (lifecycleBlocked || drafts.editing || localBusy || !profileById(profileId).profileId)
            return;
        changeFolder(profileId, firstFolder(profileId).folderId || "");
        if (compact)
            compactPage = 1;
        mail.selectProfile(profileId);
    }

    function selectFolder(profileId, folderId) {
        originalMail.key = "";
        originalMailUnavailable = false;
        notification.target = null;
        const folder = folderById(profileId, folderId);
        if (lifecycleBlocked || drafts.editing || localBusy || !profileById(profileId).profileId
                || !folder.folderId || folder.selectable === false)
            return;
        changeFolder(profileId, folderId);
        if (compact)
            compactPage = 1;
        mail.selectFolder(profileId, folderId);
    }

    function openSmartMailbox(mailboxId) {
        notification.target = null;
        clearReader();
        messageList.clearSelection();
        if (mail.openSmartMailbox(mailboxId)) {
            changeFolder("unified-inbox", "");
            messageList.query = mail.searchQuery.text || "";
            compactPage = 1;
        }
    }

    function selectLocalDrafts() {
        notification.target = null;
        if (lifecycleBlocked || drafts.editing || localBusy || !selectedProfile.draftScope)
            return;
        changeFolder(selectedProfileId, "", "drafts");
        if (compact)
            compactPage = 1;
    }

    function selectLocalOutbox() {
        notification.target = null;
        if (lifecycleBlocked || drafts.editing || localBusy || !selectedProfile.draftScope)
            return;
        changeFolder(selectedProfileId, "", "outbox");
        if (compact)
            compactPage = 1;
    }

    function selectMessage(messageId) {
        notification.target = null;
        if (lifecycleBlocked || localBusy || !messageById(messageId).messageId
                || (attachments.active && selectedMessageId === messageId))
            return;
        selectedMessageId = messageId;
        if (compact)
            compactPage = 2;
        else if (!sideBySide)
            readingDialog.open();
        mail.selectMessage(messageId);
    }

    // A cold launch can reach the window before the first account snapshot.
    Timer {
        id: originalMail
        interval: 8000
        property string key: ""
        readonly property bool ready: !!key && root.mail.available && !root.mail.busy && !root.navigationBlocked
        onReadyChanged: if (ready) Qt.callLater(advance)
        function advance() {
            if (ready)
                finish(root.mail.openCalendarMail(key));
        }
        function finish(ok) {
            stop();
            key = "";
            root.originalMailUnavailable = !ok;
        }
        onTriggered: { if (key) finish(false); }
        onBlockedChanged: { if (blocked && key) finish(false); }
        readonly property bool blocked: root.navigationBlocked
    }
    property bool originalMailUnavailable: false
    function openCalendarMail(key) {
        if (navigationBlocked || !key || !mail.openCalendarMail || originalMail.key)
            return false;
        notification.target = null;
        originalMailUnavailable = false;
        originalMail.key = key;
        originalMail.restart();
        return true;
    }

    function handleCalendarSuggestion(messageId, dismiss) {
        if (!calendarReady || selectedMessageId !== messageId || !mail.reading.calendarSuggestion?.title
                || !mail.reading.calendarSuggestion.when || !(reader.visible || readingDialog.opened)
                || mail.reading.calendarEligible !== true || !["loaded", "cached"].includes(mail.reading.state))
            return;
        if (dismiss)
            mail.dismissCalendarSuggestion(messageId);
        else
            mail.reviewCalendarSuggestion(messageId);
    }

    function changeFlags(ids, action, reader) {
        if (!flagsReady || !ids.length || !ids.every(id => messageList.visibleIds.includes(id)))
            return;
        failedFlags = null;
        organization.resetSelection();
        flagRequest = {ids, action, reader, scope: flagScope, page: messageList.pageKey};
        mail.setMessageFlag(ids, action);
    }

    function organize(ids, reader) {
        if (!flagsReady || !canOrganize)
            return;
        const first = messageById(ids[0]);
        const account = first.accountName && ids.every(id => messageById(id).accountName === first.accountName)
            ? first.accountName : selectedProfile.accountName;
        const description = ids.length === 1 ? [account, first.subject || qsTr("No subject")].filter(Boolean).join(" · ")
            : account || "";
        organization.show(ids, reader, description);
    }

    function retryFlags() {
        if (failedFlags)
            changeFlags(failedFlags.ids, failedFlags.action, failedFlags.reader);
    }

    onFlagScopeChanged: messageList.clearSelection()
    onCanManageChanged: if (!canManage) messageList.clearSelection()
    onSelectedMessageIdChanged: if (failedFlags?.reader) failedFlags = null

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onCalendarMailReady(profile, folder, message) {
            if (root.navigationBlocked || !root.mail.available || root.mail.activeFolder !== folder)
                return;
            root.changeFolder(profile, folder);
            root.selectMessage(message);
        }
        function onNotificationRequested(profileId, scope, folderId, messageId) {
            notification.open(profileId, scope, folderId, messageId);
        }
        function onMessageFlagsFinished(action, failedIds, error) {
            const request = root.flagRequest;
            if (!request || request.action !== action)
                return;
            root.flagRequest = null;
            if (!root.canManage || request.scope !== root.flagScope || request.page !== messageList.pageKey)
                return;
            const ids = request.ids.filter(id => failedIds.includes(id));
            if (!request.reader) {
                if (!ids.length)
                    messageList.clearSelection();
                else
                    messageList.retainFailures(ids);
            }
            if (ids.length && (!request.reader || ids.includes(root.selectedMessageId)))
                root.failedFlags = {action, ids, reader: request.reader, error};
        }
    }

    function refresh() {
        notification.target = null;
        if (lifecycleBlocked || drafts.editing || localBusy || mail.busy || syncing || readingPending)
            return;
        if (syncTarget || snoozed) {
            if (mail.available)
                mail.synchronize(selectedProfileId);
        } else {
            mail.refresh();
            if (showDrafts)
                drafts.reload();
            else if (showOutbox)
                outbox.reload();
        }
    }

    function restoreSeparateReader() {
        if (!compact && compactPage === 2 && !sideBySide && selectedMessageId && !readerModal && !readingDialog.visible)
            readingDialog.open();
    }

    function openAccounts() {
        if (!lifecycleBlocked)
            mail.openOnlineAccounts();
    }

    function openMailto(fields: var): bool {
        if (!canOpenMessage || messagePicker.visible || drafts.selecting || messageList.selecting || unsavedChanges) {
            if (drafts.composer && !drafts.composer.actionError)
                drafts.composer.actionError = fields.contact
                    ? qsTr("Finish this draft, then share the contact again.")
                    : qsTr("Finish this draft, then open the email link again.");
            return false;
        }
        notification.target = null;
        mailtoDialog.show(fields, selectedProfile.draftScope || "");
        return true;
    }

    function openMessage(file: url): bool {
        if (!canOpenMessage || messagePicker.visible)
            return false;
        previewLoader.active = true;
        if (!preview) {
            previewLoader.active = false;
            return false;
        }
        preview.showFile(file, selectedProfile.draftScope || "");
        return true;
    }

    property string submissionNotice: ""
    property bool submissionWarning: false
    Timer {
        id: feedbackTimer
        objectName: "emailFeedbackTimer"
        interval: 12000
        onTriggered: root.submissionNotice = ""
    }
    function showSubmissionNotice(text, warning) {
        submissionNotice = text;
        submissionWarning = warning;
        feedbackTimer.restart();
    }
    function guardSubmission() {
        if (submitting)
            showSubmissionNotice(qsTr("Closing Emaild would stop the send or status check. Wait for it to finish."), true);
        return submitting;
    }

    function requestClose() {
        if (guardSubmission())
            return false;
        notification.target = null;
        if (drafts.editing) {
            drafts.finishAndClose();
            return false;
        }
        if (!canClose || drafts.confirmingDiscard || localBusy || preferencesDialog.confirmingDiscard)
            return false;
        if (unsavedChanges) {
            closeDialog.open();
            return false;
        }
        clearReader();
        return true;
    }

    onLifecycleBlockedChanged: if (lifecycleBlocked && downloading) mail.cancelAttachment()
    onProfilesChanged: Qt.callLater(reconcileSelection)
    onFoldersChanged: Qt.callLater(reconcileSelection)
    onMessagesChanged: Qt.callLater(reconcileSelection)
    onCompactChanged: {
        if (compact) {
            compactPage = selectedMessageId && (sideBySide || readingDialog.visible) ? 2
                : showMessages || localDrafts || localOutbox || drafts.editing ? 1 : 0;
            readingDialog.close();
        } else {
            restoreSeparateReader();
        }
    }
    onSideBySideChanged: {
        if (sideBySide)
            readingDialog.close();
        else if (!compact && mail.reading?.messageId)
            mail.selectMessage("");
    }
    Component.onCompleted: reconcileSelection()

    function showSearch() {
        if (compact) {
            clearReader();
            compactPage = 1;
        }
        if (showMessages)
            messageList.focusSearch();
        else
            messageList.showFilters();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ShellAppHeader {
            Layout.fillWidth: true
            appId: "Emaild"
            RowLayout {
                spacing: root.width < 620 ? 3 : 7
                visible: !drafts.editing
                enabled: !root.localBusy && !root.readerModal
                Item {
                    visible: root.compact
                    implicitWidth: 30
                    implicitHeight: 32
                    ShellAction {
                        objectName: "emailCompactBack"
                        visible: root.compact && root.compactPage > 0
                        glyph: "arrow-left"
                        hint: qsTr("Back")
                        enabled: !root.lifecycleBlocked
                        onClicked: {
                            notification.target = null;
                            if (root.compactPage === 2 && root.mail.reading?.messageId)
                                root.mail.selectMessage("");
                            root.compactPage--;
                        }
                    }
                }
                Item {
                    id: compactCompose
                    visible: root.width < 620 && !root.showDrafts && root.composeAccounts.length > 0
                    implicitWidth: newButton.implicitWidth
                    implicitHeight: newButton.implicitHeight
                }
                ShellAction {
                    id: openButton
                    objectName: "emailOpenMessage"
                    glyph: "folder"
                    hint: qsTr("Open .eml…")
                    Accessible.name: qsTr("Open an .eml message")
                    Accessible.description: qsTr("Ctrl+O or drop a message here")
                    enabled: root.canOpenMessage && !messagePicker.visible
                    onClicked: messagePicker.open()
                }
                ShellAction {
                    id: refreshButton
                    objectName: "emailRefresh"
                    visible: !messageList.results
                    text: organization.pending ? qsTr("Moving…") : root.changingFlags ? qsTr("Updating…") : root.syncing ? qsTr("Syncing…") : root.mail.busy ? qsTr("Working…")
                        : root.snoozed ? qsTr("Reload")
                        : root.syncTarget ? root.selectedProfile.unified ? qsTr("Sync all")
                        : root.selectedFolderId && root.selectedFolder.role !== "inbox" ? qsTr("Sync folder") : qsTr("Sync inbox")
                        : root.width < 620 ? qsTr("Reload") : qsTr("Reload status")
                    Accessible.description: root.snoozed ? qsTr("Reload snoozed messages on this device")
                        : !root.syncTarget ? qsTr("Reload local status")
                        : root.selectedProfile.unified ? qsTr("Refresh %1 across all enabled accounts").arg(root.selectedProfile.accountName)
                        : qsTr("Refresh folders and %1 headers for %2").arg(root.selectedFolder.name || qsTr("Inbox")).arg(root.selectedProfile.accountName)
                    glyph: "refresh-cw"
                    implicitWidth: 30
                    contentItem: ShellGlyph {
                        name: "refresh-cw"
                        color: refreshButton.ink
                        size: 17
                    }
                    hint: qsTr("%1 · F5").arg(text)
                    enabled: !root.lifecycleBlocked && !root.mail.busy && !root.syncing && !root.readingPending
                        && (!root.syncTarget || root.mail.available)
                    onClicked: root.refresh()
                }
                ShellAction {
                    objectName: "emailPreferencesButton"
                    hint: qsTr("Preferences")
                    glyph: "settings"
                    enabled: !root.lifecycleBlocked && !root.downloading && root.preferences.available && !root.preferences.busy
                    onClicked: preferencesDialog.showPreferences()
                }
                ShellAction {
                    objectName: "emailFind"
                    visible: root.showMessages || messageList.canSearch
                    enabled: messageList.searchReady || (!messageList.canSearch && !root.lifecycleBlocked)
                    glyph: "search"
                    hint: qsTr("Search mail")
                    onClicked: root.showSearch()
                }
                Item {
                    id: wideCompose
                    visible: root.width >= 620 && !root.showDrafts && root.composeAccounts.length > 0
                    implicitWidth: newButton.implicitWidth
                    implicitHeight: newButton.implicitHeight
                    ShellAction {
                        id: newButton
                        parent: root.width < 620 ? compactCompose : wideCompose
                        objectName: "emailNewMessage"
                        visible: !root.showDrafts && root.composeAccounts.length > 0
                        enabled: root.canCompose
                        glyph: "square-pen"
                        accent: ShellTheme.appAccent("Emaild")
                        text: root.width < 620 ? "" : qsTr("Compose")
                        Accessible.name: qsTr("New message")
                        Accessible.description: qsTr("Start a new draft · Ctrl+N")
                        hint: qsTr("New message · Ctrl+N")
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                        onClicked: root.newMessage()
                    }
                }
            }
        }

        Rectangle {
            id: feedback
            Layout.fillWidth: true
            readonly property bool warning: !!outbox.unseen || root.submissionWarning
            implicitHeight: Math.min(sendText.implicitHeight + 20, root.height / 4)
            visible: !!sendText.text
            radius: ControlMetrics.fieldRadius
            color: warning ? ShellTheme.errorContainer : ShellTheme.infoContainer
            border.color: warning ? ShellTheme.errorOutline : ShellTheme.infoOutline
            ShellScrollView {
                id: sendScroll
                anchors.fill: parent
                anchors.margins: 10
                stableGutter: true
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Label {
                    id: sendText
                    objectName: "emailSubmissionNotice"
                    width: sendScroll.availableWidth
                    text: [outbox.unseen, root.submissionNotice].filter(Boolean).join("\n")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: feedback.warning ? ShellTheme.errorContainerForeground : ShellTheme.infoContainerForeground
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            id: banner
            readonly property bool retry: !!root.failedFlags && (!root.failedFlags.reader || !(reader.visible || readingDialog.visible))
            readonly property bool warning: retry || root.originalMailUnavailable || !!organization.failed || !!root.mail.errorMessage || !!root.mail.searchError
            readonly property bool undo: organization.canUndo && !organization.pending
            implicitHeight: Math.min(Math.max(statusText.implicitHeight, retry || undo || organization.canRetry ? 36 : 0)
                + 20, root.height / 4)
            visible: !root.showDrafts && !root.showOutbox && !root.showStatus && statusText.text.length > 0
            radius: ControlMetrics.fieldRadius
            color: warning ? ShellTheme.errorContainer : ShellTheme.infoContainer
            border.color: warning ? ShellTheme.errorOutline : ShellTheme.infoOutline
            RowLayout {
                anchors.fill: parent
                anchors.margins: 10
                ShellScrollView {
                    id: statusScroll
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    stableGutter: true
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    Label {
                        id: statusText
                        objectName: "emailMailboxNotice"
                        width: statusScroll.availableWidth
                        height: Math.max(implicitHeight, statusScroll.availableHeight)
                        verticalAlignment: Text.AlignVCenter
                        text: banner.retry ? root.failedFlags?.error || ""
                            : root.originalMailUnavailable ? qsTr("Cannot open the original email. Check your account and mailbox access.")
                            : organization.failed?.error || root.mail.searchError || root.mail.errorMessage
                            || (organization.showingResult ? organization.notice : "") || root.mail.notice
                            || (banner.undo ? organization.notice || qsTr("Last move saved.") : "")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: banner.warning ? ShellTheme.errorContainerForeground : ShellTheme.infoContainerForeground
                    }
                }
                EmailButton {
                    objectName: "emailRetryOrganization"
                    visible: organization.canRetry && organization.failed?.action !== "undo"
                    text: qsTr("Retry")
                    Accessible.description: qsTr("Retry only the remaining messages")
                    implicitHeight: 36
                    enabled: root.flagsReady
                    onClicked: organization.retry()
                }
                EmailButton {
                    objectName: "emailUndoOrganization"
                    visible: banner.undo
                    text: qsTr("Undo")
                    Accessible.name: qsTr("Undo the last message move")
                    implicitHeight: 36
                    enabled: root.flagsReady
                    onClicked: organization.undo()
                }
                EmailButton {
                    objectName: "emailRetryFlags"
                    visible: banner.retry
                    text: qsTr("Retry")
                    Accessible.description: qsTr("Retry the update for the remaining messages")
                    implicitHeight: 36
                    enabled: root.flagsReady
                    onClicked: root.retryFlags()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            EmailSidebar {
                objectName: root.compact ? "emailCompactSidebar" : "emailWideSidebar"
                manageAccountsObjectName: root.compact ? "emailCompactManageAccounts" : "emailManageAccounts"
                visible: !drafts.editing && root.profiles.length > 0 && (!root.compact || root.compactPage === 0)
                Layout.preferredWidth: Math.max(180, Math.min(280, root.width * 0.168))
                Layout.fillWidth: root.compact
                Layout.fillHeight: true
                profiles: root.profiles
                folders: root.folders
                smartMailboxes: root.mail.smartMailboxes || []
                activeSmartMailbox: root.mail.activeSmartMailbox || ""
                smartMailboxError: messageList.filtering ? "" : root.mail.smartMailboxError || ""
                smartReady: !lifecycleBlocked && messageList.smartReady && !root.mail.smartMailboxBusy
                onSmartSelected: mailboxId => root.openSmartMailbox(mailboxId)
                onEditSmartRequested: mailbox => messageList.editSmartMailbox(mailbox)
                onReloadSmartRequested: root.mail.reloadSmartMailboxes()
                selectedProfileId: root.selectedProfileId
                selectedFolderId: root.selectedFolderId
                localDrafts: root.localDrafts
                localOutbox: root.localOutbox
                lifecycleBlocked: root.lifecycleBlocked || root.localBusy || root.readerModal
                onProfileSelected: profileId => root.selectProfile(profileId)
                onFolderSelected: (profileId, folderId) => root.selectFolder(profileId, folderId)
                onLocalDraftsRequested: root.selectLocalDrafts()
                onLocalOutboxRequested: root.selectLocalOutbox()
                onAccountsRequested: root.openAccounts()
            }
            EmailDrafts {
                id: drafts
                contactBook: root.activeContacts
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: root.showDrafts
                mail: root.mail
                profile: root.selectedProfile
                lifecycleBlocked: root.lifecycleBlocked
                previewOpen: root.openingDraft || previewLoader.active || replyDialog.visible || mailtoDialog.visible
                compactRows: root.preferences.density === "compact"
                onEditingChanged: if (!editing) Qt.callLater(root.reconcileSelection)
                onCloseRequested: if (!root.guardSubmission()) root.closeRequested()
                onOutboxRequested: root.selectLocalOutbox()
            }
            EmailOutbox {
                id: outbox
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: root.showOutbox
                mail: root.mail
                profile: root.selectedProfile
                lifecycleBlocked: root.lifecycleBlocked || !!drafts.pending
                feedbackDuration: feedbackTimer.interval
                onSubmissionFeedback: text => root.showSubmissionNotice(text, false)
                onSubmissionChanged: if (!outbox.submission) root.submissionNotice = ""
                onReturned: {
                    drafts.resetQuery();
                    root.selectLocalDrafts();
                }
            }
            EmailState {
                objectName: "emailAccountState"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !root.showDrafts && !root.showOutbox && root.showStatus
                profile: root.selectedProfile
                canSearch: messageList.canSearch
                onSearchRequested: messageList.showFilters()
                showAccountsButton: !root.profiles.length || root.compact
                ready: root.mail.ready
                busy: root.mail.busy
                errorMessage: root.mail.errorMessage || ""
                notice: root.mail.notice || ""
                lifecycleBlocked: root.lifecycleBlocked
                onAccountsRequested: root.openAccounts()
            }
            EmailMessageList {
                id: messageList
                objectName: root.compact ? "emailCompactMessages" : "emailWideMessages"
                visible: root.showMessages && (!root.compact || root.compactPage === 1)
                Layout.preferredWidth: Math.min(390, root.width * 0.292)
                Layout.minimumWidth: 282
                Layout.fillWidth: root.compact || !reader.visible
                Layout.fillHeight: true
                mail: root.mail
                messages: root.visibleMessages
                snoozeReady: root.snoozeReady && !snooze.visible
                onSnoozeRequested: (messageId, early) => snooze.show(messageId, early)
                canSearch: root.syncTarget && !!root.mail.searchMessages
                onSmartSaved: mailboxId => root.openSmartMailbox(mailboxId)
                onSearchRequested: values => {
                    notification.target = null;
                    root.clearReader();
                    root.mail.searchMessages(values);
                }
                onEndSearch: {
                    notification.target = null;
                    root.clearReader();
                    root.mail.clearSearch();
                }
                canManage: root.canManage
                changingFlags: root.changingFlags || organization.pending
                canOrganize: root.canOrganize
                onOrganizeRequested: ids => root.organize(ids, false)
                onSelectionEdited: {
                    root.failedFlags = null;
                    organization.resetSelection();
                }
                onFlagRequested: (ids, action) => root.changeFlags(ids, action, false)
                selectedMessageId: root.selectedMessageId
                attachmentMessageId: attachments.active ? root.selectedMessageId : ""
                folderName: root.selectedFolder.name || qsTr("Messages")
                role: root.selectedFolder.role || "folder"
                canInclude: root.selectedFolder.canIncludeInInbox === true
                included: root.selectedFolder.includedInInbox === true
                hasNewer: root.mail.hasNewer === true
                hasOlder: root.mail.hasOlder === true
                canFetchOlder: !root.snoozed && !results && root.mail.canFetchOlder === true
                busy: root.mail.busy || !root.mail.available || root.readingPending
                total: root.selectedFolder.totalKnown ? root.selectedFolder.total : -1
                syncing: root.syncing
                density: root.preferences.density || "comfortable"
                lifecycleBlocked: root.lifecycleBlocked || root.readerModal
                onMessageSelected: messageId => root.selectMessage(messageId)
                onNewerRequested: {
                    notification.target = null;
                    root.mail.newerMessages();
                }
                onOlderRequested: {
                    notification.target = null;
                    root.mail.olderMessages();
                }
                onInclusionRequested: value => root.mail.setInboxFolder(root.selectedProfileId, root.selectedFolderId, value)
                onQueryChanged: {
                    notification.target = null;
                    if (query.trim() && root.selectedMessageId && !visibleMessages.some(
                            message => message.messageId === root.selectedMessageId))
                        root.clearReader();
                }
            }
            EmailReader {
                id: reader
                snoozeReady: root.snoozeReady && !snooze.visible
                onSnoozeRequested: early => snooze.show(root.selectedMessageId, early)
                canManage: root.canManage
                canOrganize: root.canOrganize
                onOrganizeRequested: root.organize([root.selectedMessageId], true)
                flagsReady: root.flagsReady && !messageList.selecting
                flagError: root.failedFlags?.reader ? root.failedFlags.error : ""
                onFlagRequested: action => root.changeFlags([root.selectedMessageId], action, true)
                onRetryFlags: root.retryFlags()
                htmlAvailable: root.htmlAvailable
                objectName: root.compact ? "emailCompactReader" : "emailWideReader"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: root.visibleMessages.length > 0 && (root.compact ? root.compactPage === 2 : root.sideBySide)
                message: visible ? root.selectedMessage : ({})
                reading: visible ? root.mail.reading || {} : ({})
                onReadRequested: root.selectMessage(root.selectedMessageId)
                canRespond: root.canRespond && !snooze.visible && !snooze.pending
                onRespondRequested: operation => replyDialog.show(operation)
                onCheckAttachmentsRequested: root.mail.checkAttachments()
                onLinkReviewRequested: source => linkReview.show(source)
                calendarReady: root.calendarReady
                onCalendarRequested: (messageId, dismiss) => root.handleCalendarSuggestion(messageId, dismiss)
                contactsAvailable: !!root.activeContacts
                onContactsRequested: () => contactDialog.show()
                sourceAccount: root.selectedProfile.accountName || ""
                sourceFolder: root.selectedProfile.unified ? "" : root.selectedFolder.name || ""
                lifecycleBlocked: root.lifecycleBlocked
            }
        }
    }

    EmailSnoozeDialog {
        id: snooze
        mail: root.mail
        messages: messageList.visibleMessages
        scope: root.flagScope
        ready: root.snoozeReady
        onSettled: (messageId, removed) => {
            if (removed && root.selectedMessageId === messageId)
                root.clearReader();
        }
    }

    EmailOrganization {
        id: organization
        mail: root.mail
        scope: root.flagScope
        ready: root.canOrganize && root.canRespond && !root.readingPending && !root.syncing && !root.changingFlags
            && !snooze.visible && !snooze.pending
        available: root.canOrganize
        visibleIds: messageList.visibleIds
        onSettled: (remaining, fromReader, completed) => {
            root.failedFlags = null;
            if (fromReader && (readingDialog.visible || completed))
                root.clearReader();
            if (!fromReader && remaining.length)
                messageList.retainFailures(remaining);
            else
                messageList.clearSelection();
        }
    }

    Shortcut {
        sequences: [StandardKey.New]
        enabled: root.canCompose
        autoRepeat: false
        onActivated: root.newMessage()
    }

    Shortcut {
        sequence: "F5"
        enabled: root.commandsReady && refreshButton.visible && refreshButton.enabled
        autoRepeat: false
        onActivated: refreshButton.click()
    }

    Shortcut {
        sequences: [StandardKey.Find]
        enabled: messageList.searchReady && root.canOpenMessage
        onActivated: root.showSearch()
    }

    Shortcut {
        sequence: "Ctrl+Alt+S"
        readonly property string targetId: messageList.focusedMessageId
            || (reader.visible || readingDialog.visible ? root.selectedMessageId : "")
        enabled: root.snoozeReady && !snooze.visible && root.messageById(targetId).canSnooze === true
        onActivated: snooze.show(targetId)
    }

    Shortcut {
        sequence: "Ctrl+Shift+M"
        enabled: root.canOrganize && root.flagsReady && (messageList.selecting
            ? messageList.selection.length > 0 : !!root.selectedMessageId && (reader.visible || readingDialog.visible))
        onActivated: root.organize(messageList.selecting ? messageList.selection : [root.selectedMessageId],
                                    !messageList.selecting)
    }

    Shortcut {
        sequences: [StandardKey.Open]
        enabled: openButton.enabled && openButton.visible
        onActivated: messagePicker.open()
    }

    Dialogs.FileDialog {
        id: messagePicker
        objectName: "emailMessagePicker"
        title: qsTr("Open an email message")
        fileMode: Dialogs.FileDialog.OpenFile
        options: Dialogs.FileDialog.DontResolveSymlinks
        nameFilters: [qsTr("Email messages (*.eml *.EML)"), qsTr("All files (*)")]
        onAccepted: root.openMessage(selectedFile)
        onRejected: openButton.forceActiveFocus(Qt.TabFocusReason)
    }

    DropArea {
        id: messageDrop
        objectName: "emailMessageDrop"
        anchors.fill: parent
        enabled: openButton.enabled && openButton.visible
        onEntered: drag => {
            drag.accepted = drag.hasUrls && drag.urls.length === 1 && !!(drag.supportedActions & Qt.CopyAction);
        }
        onDropped: drop => {
            if (drop.hasUrls && drop.urls.length === 1 && (drop.supportedActions & Qt.CopyAction)
                    && root.openMessage(drop.urls[0]))
                drop.accept(Qt.CopyAction);
        }
        Rectangle {
            visible: messageDrop.containsDrag
            anchors.fill: parent
            anchors.margins: 10
            color: Qt.alpha(ShellTheme.primaryContainer, 0.94)
            radius: ControlMetrics.menuRadius
            border.width: 2
            border.color: ShellTheme.primary
            Label {
                anchors.centerIn: parent
                text: qsTr("Drop an .eml file to preview")
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: ShellTheme.primaryContainerForeground
            }
        }
    }

    Loader {
        id: previewLoader
        active: false
        sourceComponent: EmailMessagePreview {
            contactBook: root.activeContacts
            htmlAvailable: root.htmlAvailable
            mail: root.mail
            profiles: root.profiles
            lifecycleBlocked: root.lifecycleBlocked
            onImported: (profileId, draft) => root.editCreatedDraft(profileId, draft)
            onClosed: {
                previewLoader.active = false;
                if (!drafts.editing) {
                    openButton.forceActiveFocus(Qt.TabFocusReason);
                    drafts.reload();
                }
            }
        }
    }

    ShellAppDialog {
        id: chooseAccount
        objectName: "emailComposeDialog"
        property string scope: ""
        readonly property var selected: root.composeAccounts.find(row => row.scope === scope)
        readonly property string context: root.mail.available && !root.lifecycleBlocked && root.selectedProfile.unified
            ? root.selectedProfileId : ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(478, parent ? parent.width - 32 : 478)
        title: qsTr("New message")
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onContextChanged: if (visible) reject()
        onOpened: accountBox.forceActiveFocus(Qt.TabFocusReason)
        onClosed: scope = ""
        onRejected: if (newButton.visible && newButton.enabled) newButton.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: chooseAccount.scope && !chooseAccount.selected
                    ? qsTr("That account is no longer available. Choose another account.")
                    : qsTr("Choose the account that will keep this draft.")
                wrapMode: Text.Wrap
                color: chooseAccount.scope && !chooseAccount.selected ? ShellTheme.warning : ShellTheme.onSurface
            }
            ShellComboBox {
                id: accountBox
                objectName: "emailComposeAccount"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 44
                model: root.composeAccounts
                textRole: "label"
                valueRole: "scope"
                currentValue: chooseAccount.scope
                displayText: chooseAccount.selected?.label || qsTr("Choose an account")
                Accessible.name: qsTr("Draft account")
                Accessible.description: displayText
                onModelChanged: if (popup?.visible) popup.close()
                onActivated: index => chooseAccount.scope = model[index]?.scope || ""
            }
            RowLayout {
                Layout.fillWidth: true
                EmailButton {
                    objectName: "emailComposeCancel"
                    text: qsTr("Cancel")
                    onClicked: chooseAccount.reject()
                }
                Item { Layout.fillWidth: true }
                EmailButton {
                    objectName: "emailComposeStart"
                    highlighted: true
                    text: qsTr("Compose")
                    enabled: !!chooseAccount.selected && !root.mail.busy && !root.localBusy
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: {
                        const account = chooseAccount.selected;
                        chooseAccount.close();
                        root.startMessage(account);
                    }
                }
            }
        }
    }

    EmailMailtoDialog {
        id: mailtoDialog
        mail: root.mail
        profiles: root.profiles
        blocked: root.lifecycleBlocked || root.localBusy || drafts.editing || !!drafts.pending
        onCreated: (profileId, draft) => root.editCreatedDraft(profileId, draft)
        onClosed: {
            root.restoreSeparateReader();
            if (!drafts.editing)
                drafts.reload();
        }
    }

    EmailContactDialog {
        id: contactDialog
        contactBook: root.activeContacts
        messageKey: root.visible && root.contactScope === root.mail.reading?.sourceScope
            ? linkReview.messageKey : ""
        mailboxes: root.mail.reading?.messageId === root.selectedMessageId
            ? Array.from(root.mail.reading?.contactMailboxes || []) : []
        onClosed: root.restoreSeparateReader()
    }

    EmailLinkReview {
        id: linkReview
        owner: root.mail
        messageId: root.selectedMessage.messageId || ""
        readonly property string readerKey: readingDialog.opened ? dialogReader.messageKey : reader.visible ? reader.messageKey : ""
        messageKey: root.lifecycleBlocked || !root.visible || !readerKey || !owner.available ? ""
            : JSON.stringify([readerKey, owner.reading?.sourceScope])
        links: owner.reading?.messageId === messageId && ["loaded", "cached"].includes(owner.reading.state)
            ? Array.from(owner.reading.links || []) : []
        onClosed: root.restoreSeparateReader()
    }

    EmailReplyDialog {
        id: replyDialog
        mail: root.mail
        profiles: root.profiles
        lifecycleBlocked: root.lifecycleBlocked
        onCreated: (profileId, draft) => root.editCreatedDraft(profileId, draft)
        onClosed: root.restoreSeparateReader()
    }

    // Keep the review alive independently of the attachment loader. Account
    // changes can retire the preview while a local draft is being written.
    ShellAppDialog {
        id: rsvp
        objectName: "emailRsvpDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, parent ? parent.width - 32 : 480)
        height: Math.min(implicitHeight, parent ? parent.height - 32 : 520)
        modal: true
        focus: true
        property var request: null
        property string identityId: ""
        property string failure: ""
        property bool saving: false
        readonly property var account: request && root.profiles.find(profile => profile.draftScope === request.scope
            && profile.syncEligible && !profile.unified && profile.profileId === request.profileId)
        readonly property var identities: account?.identityState === "ready" ? request.identities.filter(candidate =>
            Array.from(account.identities || []).some(row => row.id === candidate.id && row.address === candidate.address)) : []
        readonly property bool current: !!account && root.mail.available && !root.lifecycleBlocked
            && root.selectedMessageId === request.messageId && root.mail.reading?.messageId === request.messageId
            && root.mail.reading.sourceScope === request.scope && root.mail.reading.replyReady === true
            && root.mail.reading.calendarEligible === true && !!root.mail.prepareCalendarReply
            && Array.from(root.mail.receivedStore?.items || []).some(copy => copy.id === request.fileId)
        readonly property bool ready: current && !!sender.selected && !saving && !root.mail.busy
            && !root.localBusy && !root.downloading && !drafts.editing && !drafts.pending
        title: request?.decision === "accept" ? qsTr("Accept invitation?")
            : request?.decision === "tentative" ? qsTr("Reply as tentative?") : qsTr("Decline invitation?")
        closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
        onOpened: (sender.enabled ? sender : cancelResponse).forceActiveFocus(Qt.TabFocusReason)
        onClosed: {
            request = null;
            identityId = "";
            failure = "";
            root.restoreSeparateReader();
        }

        function show(fileId, decision, content) {
            const scope = root.mail.reading?.sourceScope;
            const profile = root.profiles.find(row => row.draftScope === scope && row.syncEligible && !row.unified);
            if (visible || saving || !scope || !["accept", "tentative", "decline"].includes(decision))
                return;
            request = {fileId, decision, scope, profileId: profile?.profileId, messageId: root.selectedMessageId,
                title: content.title, organizer: content.organizer, identities: Array.from(content.replyIdentities)};
            identityId = identities.length === 1 ? identities[0].id : "";
            open();
        }
        Connections {
            target: root.mail
            function onDraftFinished(operation, scope, result, error) {
                if (!rsvp.saving || operation !== "calendarReply" || (scope !== rsvp.request.scope && (scope || !error)))
                    return;
                rsvp.saving = false;
                if (error || !rsvp.current || !sender.selected || !result?.draftId || result.identityId !== rsvp.identityId) {
                    if (!error)
                        root.mail.attachmentStore.clear();
                    rsvp.failure = error || qsTr("Account access changed. Check local drafts before trying again.");
                    return;
                }
                const profileId = rsvp.account.profileId;
                rsvp.close();
                root.editCreatedDraft(profileId, Object.assign({}, result, {fresh: "calendarReply"}));
            }
        }
        component ReplyDetail: Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
        }
        contentItem: ColumnLayout {
            spacing: 12
            ShellScrollView {
                id: responseDetails
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Math.min(responseContent.implicitHeight, 320)
                Layout.minimumHeight: 0
                clip: true
                stableGutter: true
                revealFocus: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    id: responseContent
                    width: responseDetails.availableWidth
                    spacing: 10
                    ReplyDetail {
                        objectName: "emailRsvpTitle"
                        text: rsvp.request?.title || qsTr("Untitled event")
                        font.weight: Font.DemiBold
                        font.pixelSize: 18
                    }
                    ReplyDetail {
                        objectName: "emailRsvpOrganizer"
                        text: qsTr("To organizer · %1").arg(rsvp.request?.organizer || "")
                    }
                    ReplyDetail {
                        text: qsTr("From · %1").arg(rsvp.account?.accountName || "")
                        color: ShellTheme.onSurfaceMuted
                    }
                    EmailIdentityBox {
                        id: sender
                        objectName: "emailRsvpIdentity"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        profile: ({identityState: "ready", identities: rsvp.identities})
                        identityId: rsvp.identityId
                        enabled: rsvp.current && !rsvp.saving && (identities.length > 1 || !selected)
                        onChosen: id => { rsvp.identityId = id; rsvp.failure = ""; }
                    }
                    ReplyDetail {
                        objectName: "emailRsvpDisclosure"
                        text: qsTr("Check the organizer and your address. Emaild will create a local reply draft for review. Nothing is sent and your calendar stays unchanged.")
                        color: ShellTheme.onSurfaceMuted
                    }
                }
            }
            ReplyDetail {
                objectName: "emailRsvpError"
                visible: !!text
                text: rsvp.failure || (rsvp.request && (!rsvp.current || !rsvp.identities.length || sender.missing)
                    ? qsTr("The invitation or From address is unavailable. Refresh the account and reopen the invitation.") : "")
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                EmailButton {
                    id: cancelResponse
                    objectName: "emailRsvpCancel"
                    enabled: !rsvp.saving
                    text: qsTr("Cancel")
                    onClicked: rsvp.close()
                }
                EmailButton {
                    objectName: "emailRsvpCreate"
                    text: rsvp.saving ? qsTr("Preparing…") : qsTr("Create draft")
                    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                    enabled: rsvp.ready
                    highlighted: true
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: {
                        rsvp.failure = "";
                        rsvp.saving = true;
                        root.mail.prepareCalendarReply(rsvp.request.fileId, rsvp.identityId, rsvp.request.decision);
                    }
                }
            }
        }
    }

    EmailPreferences {
        id: preferencesDialog
        contactBook: root.activeContacts
        preferredProfileId: root.selectedProfileId
        preferences: root.preferences
        mail: root.mail
        lifecycleBlocked: root.lifecycleBlocked || closeDialog.visible
    }

    // Keep the same transfer, confirmation and save dialogs across layout changes.
    Loader {
        id: attachments
        parent: readingDialog.visible ? dialogReader.attachmentArea : reader.attachmentArea
        width: parent.width
        active: !root.lifecycleBlocked && root.mail.available && !!root.mail.receivedStore
            && !!root.selectedMessage.messageId && root.selectedMessage.metadataOnly === true
            && root.mail.reading?.messageId === root.selectedMessage.messageId
            && (!!root.mail.reading.attachments?.length || !!root.mail.reading.moreAttachments)
        sourceComponent: EmailReceivedAttachments {
            mail: root.mail
            contactBook: root.activeContacts
            reviewingReply: rsvp.visible
            onCalendarReplyRequested: (fileId, decision, content) => rsvp.show(fileId, decision, content)
        }
    }

    ShellAppDialog {
        id: readingDialog
        objectName: "emailReadingDialog"
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 32 : 760, 760)
        height: Math.min(parent ? parent.height - 32 : 700, 700)
        modal: true
        closePolicy: root.readerModal || root.localBusy ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: 0
        onClosed: {
            if (!root.compact && !root.sideBySide && root.mail.reading?.messageId)
                root.mail.selectMessage("");
        }
        contentItem: EmailReader {
            id: dialogReader
            snoozeReady: root.snoozeReady && !snooze.visible
            onSnoozeRequested: early => snooze.show(root.selectedMessageId, early)
            canManage: root.canManage
            canOrganize: root.canOrganize
            onOrganizeRequested: root.organize([root.selectedMessageId], true)
            flagsReady: root.flagsReady && !messageList.selecting
            flagError: root.failedFlags?.reader ? root.failedFlags.error : ""
            onFlagRequested: action => root.changeFlags([root.selectedMessageId], action, true)
            onRetryFlags: root.retryFlags()
            htmlAvailable: root.htmlAvailable
            objectName: "emailDialogReader"
            message: readingDialog.visible ? root.selectedMessage : ({})
            reading: readingDialog.visible ? root.mail.reading || {} : ({})
            onReadRequested: root.mail.selectMessage(root.selectedMessageId)
            canRespond: root.canRespond && !snooze.visible && !snooze.pending
            onRespondRequested: operation => replyDialog.show(operation)
            onCheckAttachmentsRequested: root.mail.checkAttachments()
            onLinkReviewRequested: source => linkReview.show(source)
            calendarReady: root.calendarReady
            onCalendarRequested: (messageId, dismiss) => root.handleCalendarSuggestion(messageId, dismiss)
            contactsAvailable: !!root.activeContacts
            onContactsRequested: () => contactDialog.show()
            sourceAccount: root.selectedProfile.accountName || ""
            sourceFolder: root.selectedProfile.unified ? "" : root.selectedFolder.name || ""
            lifecycleBlocked: root.lifecycleBlocked
            showBackButton: true
            onBackRequested: if (!root.localBusy) readingDialog.close()
        }
    }

    ShellAppDialog {
        id: closeDialog
        objectName: "emailCloseDialog"
        anchors.centerIn: parent
        width: Math.min(400, parent.width - 24)
        title: qsTr("Discard changes and close Emaild?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: if (!root.guardSubmission() && root.canClose) root.closeRequested()
    }
}
