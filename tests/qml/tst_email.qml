pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/email" as EmailApp

TestCase {
    id: testCase
    name: "Emaild"
    when: windowShown
    width: 1160
    height: 850

    Component {
        id: harness

        ApplicationWindow {
            id: window

            width: 1160
            height: 850
            visible: true
            color: ShellTheme.canvas
            property alias view: view
            property alias mail: fakeMail
            property alias preferences: fakePreferences
            property int closeRequestCount: 0

            palette: ShellPalette {}

            QtObject {
                id: fakeMail

                property var mailboxOptions: ({})
                property bool mailboxOptionsBusy: false
                property string mailboxOptionsError: ""
                property var optionSaves: []
                signal mailboxOptionsSaved()
                function requestMailboxOptions(scope) {
                    const profile = profiles.find(item => item.draftScope === scope);
                    mailboxOptions = scope && profile ? {scope, profileId: profile.profileId, revision: 3,
                        colorSlot: "auto", cacheLimit: 128, cachedCount: 23, quietStart: -1, quietEnd: -1,
                        folders: [{folderId: "one", name: "Inbox", alias: "", muted: false},
                                  {folderId: "two", name: "Studio", alias: "Proofs", muted: true}]} : {};
                }
                function saveMailboxOptions(scope, revision, values) {
                    optionSaves = optionSaves.concat([{scope, revision, values}]);
                    mailboxOptionsSaved();
                }
                property var recipientHistory: ({})
                property var recent: ({})
                property var pausedRecipients: ({})
                property var historyRequests: []
                property bool failHistory: false
                function requestRecipientHistory(scope, action, address) {
                    historyRequests = historyRequests.concat([{scope, action, address}]);
                    let rows = recent[scope] || [];
                    if (!failHistory) {
                        if (action === "enable" || action === "disable")
                            pausedRecipients[scope] = action === "disable";
                        if (action === "clear")
                            rows = [];
                        if (action === "forget")
                            rows = rows.filter(row => !row.includes(address));
                        recent[scope] = rows;
                    }
                    const enabled = !pausedRecipients[scope] && !failHistory;
                    recipientHistory = {scope, enabled, busy: false, error: failHistory ? "Unavailable" : "",
                        recipients: enabled ? rows : []};
                }
                function releaseRecipientHistory(scope) {
                    if (recipientHistory.scope === scope)
                        recipientHistory = {};
                }
                property bool ready: true
                property bool available: true
                property bool busy: false
                property bool changingSnooze: false
                property var snoozes: []
                signal snoozeFinished(string messageId, string error)
                function setSnooze(messageId, untilUtcMs) {
                    changingSnooze = true;
                    snoozes.push([messageId, untilUtcMs]);
                }
                function finishSnooze(error = "") {
                    changingSnooze = false;
                    snoozeFinished(snoozes[snoozes.length - 1][0], error);
                }
                property bool organizing: false
                property bool canUndoOrganization: false
                property var moveRequests: []
                property var destinations: [
                    {folderId: "design", name: "Design", role: "folder"},
                    {folderId: "home", name: "Home", role: "folder"},
                    {folderId: "work", name: "Work", role: "folder"}
                ]
                property var undoRows: []
                property var classification: ({})
                property bool canClassify: true
                function junkMethods(ids) {
                    return Array.from(new Set(ids.map(id => classification[id]).filter(Boolean)));
                }
                signal organizationFinished(string action, var failedIds, string error, bool retryable, int completed)
                function organizationActions(ids) {
                    if (ids.includes("trashed"))
                        return ["restore"];
                    if (ids.includes("junked"))
                        return canClassify ? ["not-junk"] : [];
                    const actions = ids.includes("message-1") && ids.includes("message-2")
                        ? ["archive", "trash"] : ["archive", "move", "trash"];
                    if (canClassify && ids.every(id => classification[id]))
                        actions.push("junk");
                    return actions;
                }
                function moveDestinations(ids) { return destinations; }
                function organizeMessages(ids, action, destination) {
                    moveRequests = moveRequests.concat([{ids, action, destination}]);
                    busy = true;
                    organizing = true;
                }
                function undoOrganization() {
                    organizeMessages(undoRows.map(row => row.messageId), "undo", "");
                }
                function finishMove(failedIds = [], error = "", retryable = false) {
                    const {ids, action} = moveRequests[moveRequests.length - 1];
                    const accepted = ids.filter(id => !failedIds.includes(id));
                    if (action === "undo") {
                        messages = messages.concat(undoRows.filter(row => accepted.includes(row.messageId)));
                        undoRows = undoRows.filter(row => !accepted.includes(row.messageId));
                    } else if (accepted.length) {
                        undoRows = ["junk", "not-junk"].includes(action) ? []
                            : messages.filter(row => accepted.includes(row.messageId));
                        messages = messages.filter(row => !accepted.includes(row.messageId));
                    }
                    canUndoOrganization = !!undoRows.length;
                    busy = false;
                    organizing = false;
                    organizationFinished(action, failedIds, error, retryable, accepted.length);
                }
                property bool changingFlags: false
                property var flagRequests: []
                signal messageFlagsFinished(string action, var failedIds, string error)
                function setMessageFlag(ids, action) {
                    flagRequests = flagRequests.concat([{ids, action}]);
                    changingFlags = true;
                    busy = true;
                }
                function finishFlags(failedIds = [], error = "") {
                    const {ids, action} = flagRequests[flagRequests.length - 1];
                    messages = messages.map(message => {
                        if (!ids.includes(message.messageId) || failedIds.includes(message.messageId))
                            return message;
                        return Object.assign({}, message, ["read", "unread"].includes(action)
                            ? {unread: action === "unread"} : {flagged: action === "star"});
                    });
                    busy = false;
                    changingFlags = false;
                    messageFlagsFinished(action, failedIds, error);
                }
                property string errorMessage: ""
                property string notice: ""
                property var profiles: []
                property var folders: []
                property var messages: []
                property bool searchActive: false
                property bool searching: false
                property string searchError: ""
                property var searchMessages: null
                property var searchQuery: ({})
                property var searchFolders: []
                property bool loadingSearchFolders: false
                property string searchFoldersError: ""
                property var folderRequests: []
                function loadSearchFolders(profileId) {
                    folderRequests = folderRequests.concat([profileId]);
                    searchFolders = [];
                    searchFoldersError = "";
                    loadingSearchFolders = true;
                }
                property var smartMailboxes: []
                property string activeSmartMailbox: ""
                property string smartMailboxError: ""
                property bool smartMailboxBusy: false
                signal smartMailboxSaved(string id)
                signal smartMailboxDeleted(string id)
                function saveSmartMailbox(id, revision, name, query) {
                    if (smartMailboxError)
                        return;
                    smartMailboxes = [{id: id || "saved", revision: revision + 1, name, query}];
                    smartMailboxSaved(smartMailboxes[0].id);
                }
                function openSmartMailbox(id) {
                    const item = smartMailboxes.find(entry => entry.id === id);
                    if (!item)
                        return false;
                    activeSmartMailbox = id;
                    searchActive = true;
                    searchQuery = item.query;
                    return true;
                }
                function deleteSmartMailbox(id, revision) {
                    smartMailboxes = smartMailboxes.filter(row => row.id !== id || row.revision !== revision);
                    if (id === activeSmartMailbox)
                        clearSearch();
                    smartMailboxDeleted(id);
                }
                property var searchHistory: []
                property bool rememberSearches: false
                onRememberSearchesChanged: if (!rememberSearches) clearSearchHistory()
                function clearSearchHistory() { searchHistory = []; }
                function removeSearch(index) { searchHistory = searchHistory.filter((row, i) => i !== index); }
                function clearSearch() {
                    activeSmartMailbox = "";
                    searchQuery = {};
                    searchActive = false;
                    searchError = "";
                    searching = false;
                }
                property int refreshCount: 0
                property var syncRequests: []
                property bool syncSettingsBusy: false
                property string syncSettingsError: ""
                property var savedSchedules: []
                signal syncSettingsSaved()
                signal syncSettingsSaveFailed()
                function saveSyncSettings(id, interval, metered, battery, notify, preview) {
                    syncSettingsBusy = true;
                    syncSettingsError = "";
                    savedSchedules = savedSchedules.concat([[id, interval, metered, battery, notify, preview]]);
                }
                function finishSyncSettings(error = "") {
                    syncSettingsBusy = false;
                    syncSettingsError = error;
                    if (error) {
                        syncSettingsSaveFailed();
                        return;
                    }
                    const [id, syncInterval, allowMetered, pauseOnBattery, notificationsEnabled, notificationPreview]
                        = savedSchedules[savedSchedules.length - 1];
                    profiles = profiles.map(row => row.profileId === id
                        ? Object.assign({}, row, {syncInterval, allowMetered, pauseOnBattery,
                            notificationsEnabled, notificationPreview, backgroundState: syncInterval ? "scheduled" : "manual"}) : row);
                    syncSettingsSaved();
                }
                property bool hasNewer: false
                property bool hasOlder: false
                property bool canFetchOlder: false
                property int pageMove: 0
                property var inboxChange: []
                function newerMessages() { --pageMove; }
                function olderMessages() { ++pageMove; }
                function setInboxFolder(profileId, folderId, included) { inboxChange = [profileId, folderId, included]; }
                property int accountsOpenCount: 0
                signal notificationRequested(string profileId, string scope, string folderId, string messageId)
                property bool deferNavigation: false
                property string activeFolder: ""
                property string requestedProfileId: ""
                property string requestedFolderId: ""
                property string requestedMessageId: ""
                property var visibilityRequests: []
                function setVisibleMessage(id) { visibilityRequests = visibilityRequests.concat([id]); }
                property var reading: ({})
                property var calendarRequests: []
                property var calendarReplyRequests: []
                property var invitationIdentities: []
                function prepareCalendarReply(fileId, identityId, decision) {
                    calendarReplyRequests = [...calendarReplyRequests, {fileId, identityId, decision}];
                }
                function reviewCalendarSuggestion(id) {
                    calendarRequests = [...calendarRequests, ["review", id]];
                    reading = Object.assign({}, reading, {calendarBusy: true});
                }
                function dismissCalendarSuggestion(id) {
                    calendarRequests = [...calendarRequests, ["dismiss", id]];
                    reading = Object.assign({}, reading, {calendarSuggestion: {}});
                }
                property var linkRequests: []
                property bool browserAvailable: false
                function openMessageLink(id, index, url) {
                    linkRequests = [...linkRequests, [id, index, url]];
                    return browserAvailable;
                }
                property var writes: []
                property var drafts: []
                property bool delayList: false
                property bool delayDiscard: false
                property var pages: []
                property bool delaySave: false
                property int identifiers: 0
                property QtObject spelling: null
                property QtObject messagePreview: QtObject {
                    property var fields: ({})
                    readonly property string previewId: fields.subject ? "preview-file" : ""
                    function openMessageLink(id, index, url) { return fakeMail.openMessageLink(id, index, url); }
                    property bool loading: false
                    property string error: ""
                    property string warning: ""
                    readonly property QtObject store: fakeMail.attachmentStore
                    function openMessage(url) {
                        fields = {subject: "<b>Local subject</b>", to: "alex@example.test",
                            cc: "", plainBody: "<img src='https://example.test/remote'>"};
                    }
                    function clear() { fields = {}; }
                }
                property TestAttachments attachmentStore: TestAttachments {}
                property TestAttachments receivedStore: TestAttachments {}
                property var transfer: ({})
                property var downloads: []
                property int checks: 0
                function checkAttachments() { ++checks; }
                function downloadAttachment(id) {
                    downloads.push(id);
                    transfer = {id, state: "downloading", progress: -1};
                }
                function downloadAllAttachments() {
                    downloads.push("all");
                    transfer = {id: "pdf", state: "downloading", progress: 10, all: true, index: 1, total: 2};
                }
                function cancelAttachment() { transfer = {id: transfer.id, state: "cancelled"}; }
                component TestAttachments: QtObject {
                    property var items: []
                    property bool importing: false
                    property bool exporting: false
                    property bool exportFailed: false
                    property string exportStatus: ""
                    property string choice: ""
                    property string selectedId: ""
                    property var savedMessage: null
                    property string error: ""
                    readonly property int fileLimit: 10
                    readonly property int byteLimit: 10485760
                    readonly property int totalLimit: 26214400
                    readonly property int totalBytes: items.reduce((sum, file) => sum + file.size, 0)
                    signal edited()
                    signal previewReady(string id, var content)
                    signal confirmExport(var names, bool canReplace)
                    function suggestedFile(id) { return Qt.resolvedUrl("tst_email.qml"); }
                    function suggestedMessage(subject) { return Qt.resolvedUrl("draft.eml"); }
                    function saveMessage(scope, draftId, fields, url) {
                        savedMessage = {scope, draftId, fields, url};
                        exporting = true;
                        Qt.callLater(() => confirmExport(["draft.eml"], true));
                    }
                    function saveFile(id, url) {
                        selectedId = id;
                        exporting = true;
                        Qt.callLater(() => confirmExport(["tst_email.qml"], true));
                    }
                    function saveAll(url) {
                        exporting = true;
                        confirmExport(["notes.txt", "notes.pdf"], true);
                    }
                    function cancelExport() { exporting = false; choice = ""; }
                    function resolveConflict(replace) {
                        choice = replace ? "replace" : "keep";
                        exporting = false;
                    }
                    function begin(scope, draftId) { clear(); }
                    function clear() { items = []; }
                    function cancelImport() { importing = false; }
                    function copyTo(draftId) {}
                    property int dayRequests: 0
                    property string eventRequest: ""
                    function addCalendarEvent(id) { eventRequest = id; }
                    property bool calendarBusy: false
                    property string calendarError: ""
                    function openCalendarDay() { ++dayRequests; }
                    function preview(id, page) {
                        if (id === "calendar") {
                            previewReady(id, {kind: "calendar", title: "<b>Workshop</b>", method: "Invitation",
                                canAdd: true, time: "Friday, December 18", date: "2026-12-18", organizer: "team@example.test",
                                replyIdentities: fakeMail.invitationIdentities});
                            return;
                        }
                        previewReady(id, id === "pdf" ? {page: page || 0, pageCount: 3}
                            : id === "photo" ? {image: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII="}
                            : {text: "<b>literal</b>"});
                    }
                    function remove(id) {
                        items = items.filter(file => file.id !== id);
                        edited();
                    }
                }
                signal draftFinished(string operation, string scope, var result, string error)

                signal outboxChanged()
                readonly property var sendTimeZones: ["America/New_York", "UTC", "Asia/Tokyo"]
                function scheduleFields(utcMs, zone) {
                    const timeZone = zone || sendTimeZones[0];
                    return {date: "2027-03-12", time: "09:30", timeZone, label: "2027-03-12 09:30 " + timeZone};
                }
                function scheduleTime(date, time, zone) {
                    if (date !== "2027-03-12" || !["09:30", "10:30"].includes(time))
                        return {error: "Check the delivery date and time."};
                    const offset = [-5, 0, 9][sendTimeZones.indexOf(zone)];
                    return {scheduledUtcMs: Date.UTC(2027, 2, 12, parseInt(time, 10) - offset, 30),
                        label: date + " " + time + " " + zone};
                }

                // Time advances explicitly so expiry and cancellation can be tested
                // on either side of the handoff without depending on wall time.
                readonly property int undoSendSeconds: fakePreferences.undoSendSeconds
                readonly property bool attachmentReminders: fakePreferences.attachmentReminders
                property int sendCountdown: 0
                property var pendingSend: null
                property int sendConfirmations: 0
                function stopPendingSend() {
                    if (!pendingSend)
                        return false;
                    pendingSend = null;
                    sendCountdown = 0;
                    return true;
                }
                function expirePendingSend() {
                    const entry = pendingSend;
                    if (stopPendingSend())
                        writes.push(entry);
                }

                function newDraftId() { return "draft-" + (++identifiers); }
                function requestDraft(operation, scope, values) {
                    if (operation === "sendOutbox") {
                        ++sendConfirmations;
                        if (undoSendSeconds) {
                            pendingSend = {scope, operation, values};
                            sendCountdown = undoSendSeconds;
                            return;
                        }
                    }
                    if (["templates", "saveTemplate", "deleteTemplate",
                            "reply", "replyAll", "forward", "defaultIdentity", "signature", "review", "queue",
                            "outbox", "retryOutbox", "cancelOutbox", "reviewOutbox", "sendOutbox",
                            "scheduleOutbox", "cancelSchedule", "checkSubmission"].includes(operation)) {
                        writes.push({scope, operation, values});
                        return;
                    }
                    if (operation === "list") {
                        const key = values.created ? "createdUtcMs" : "updatedUtcMs";
                        const matches = drafts.filter(row => row.scope === scope
                            && (!values.recovered || row.interrupted)
                            && (!values.attachments || row.attachmentCount)
                            && [row.subject, row.to, row.cc, row.bcc, row.filename].some(value =>
                                (value || "").toLowerCase().includes(values.search.toLowerCase())))
                            .sort((a, b) => b[key] - a[key]);
                        const page = {drafts: matches.slice(values.offset, values.offset + 50),
                            hasMore: matches.length > values.offset + 50};
                        if (delayList)
                            pages.push({scope, page});
                        else
                            draftFinished(operation, scope, page, "");
                        return;
                    }
                    if (operation === "discardMany") {
                        writes.push({scope, operation, values});
                        if (delayDiscard)
                            return;
                        const ids = Object.keys(values.revisions);
                        if (ids.some(id => !drafts.some(row => row.draftId === id && row.scope === scope
                                && row.revision === values.revisions[id]))) {
                            draftFinished(operation, scope, {conflict: true}, "Draft changed");
                            return;
                        }
                        drafts = drafts.filter(row => row.scope !== scope || !ids.includes(row.draftId));
                        draftFinished(operation, scope, {}, "");
                        return;
                    }
                    const index = drafts.findIndex(row => row.scope === scope && row.draftId === values.draftId);
                    if (operation === "get") {
                        draftFinished(operation, scope, drafts[index], "");
                        return;
                    }
                    writes.push({scope, operation, values});
                    if (operation === "discard") {
                        drafts.splice(index, 1);
                        draftFinished(operation, scope, {}, "");
                    } else if (!delaySave) {
                        acknowledge();
                    }
                }
                function finishSignature(error = "") {
                    const {scope, values} = writes[writes.length - 1];
                    if (!error) {
                        profiles = profiles.map(profile => {
                            if (profile.draftScope !== scope)
                                return profile;
                            const identities = profile.identities.map(sender => sender.id === values.identityId
                                ? Object.assign({}, sender, {signature: values.signature.text ? values.signature : undefined})
                                : sender);
                            return Object.assign({}, profile, {identities});
                        });
                    }
                    draftFinished("signature", scope, {}, error);
                }
                function acknowledge() {
                    const {scope, values, operation} = writes[writes.length - 1];
                    if (operation === "duplicate") {
                        const draftId = newDraftId();
                        drafts = [Object.assign({}, values, {draftId, scope, revision: "1",
                            createdUtcMs: Date.now(), updatedUtcMs: Date.now()})].concat(drafts);
                        draftFinished("duplicate", scope, {draftId, revision: "1"}, "");
                        return;
                    }
                    const revision = String(Number(values.revision) + 1);
                    const old = drafts.find(row => row.scope === scope && row.draftId === values.draftId);
                    drafts = [Object.assign({}, values, {scope, revision, updatedUtcMs: Date.now(),
                        createdUtcMs: old?.createdUtcMs || Date.now()})]
                        .concat(drafts.filter(row => row.scope !== scope || row.draftId !== values.draftId));
                    draftFinished("save", scope, {revision}, "");
                }

                function selectProfile(profileId) {
                    requestedProfileId = profileId;
                    if (deferNavigation) {
                        activeFolder = "";
                        busy = true;
                    }
                }
                function selectFolder(profileId, folderId) {
                    requestedProfileId = profileId;
                    requestedFolderId = folderId;
                    activeFolder = folderId;
                    if (deferNavigation)
                        busy = true;
                }
                function selectMessage(messageId) {
                    requestedMessageId = messageId;
                    transfer = {};
                    receivedStore.clear();
                    reading = messageId && messages.some(row => row.messageId === messageId && row.metadataOnly)
                        ? {messageId, state: "loading"} : {};
                }
                function refresh() { refreshCount += 1; }
                function synchronize(profileId) { syncRequests = syncRequests.concat([profileId]); }
                function openOnlineAccounts() { accountsOpenCount += 1; }
            }

            QtObject {
                id: fakePreferences

                property bool available: true
                property bool busy: false
                property string errorMessage: ""
                property string density: "comfortable"
                property string readingPane: "right"
                property int undoSendSeconds: 10
                property bool attachmentReminders: true
                property var calendarPreferences: ({})
                property var calendarDestinations: [{id: "local", name: "On this computer"},
                    {id: "work", name: "Team calendar"}]
                property bool calendarChoicesActive: false
                property bool rejectCalendar: false
                property int calendarSaves: 0
                function setCalendarChoicesActive(active) { calendarChoicesActive = active; }
                function saveCalendarPreferences(next) {
                    ++calendarSaves;
                    if (rejectCalendar)
                        return false;
                    calendarPreferences = Object.assign({}, next);
                    return true;
                }
                property string lastDensity: ""
                property string lastReadingPane: ""
                property int lastUndoSendSeconds: -1
                property var lastAttachmentReminders: null
                signal saved()
                signal saveFailed()

                property var lastConversationChanges: ({})
                function save(nextDensity, nextReadingPane, changes, nextUndoSendSeconds, nextAttachmentReminders) {
                    lastConversationChanges = changes;
                    lastDensity = nextDensity;
                    lastReadingPane = nextReadingPane;
                    lastUndoSendSeconds = nextUndoSendSeconds;
                    lastAttachmentReminders = nextAttachmentReminders;
                    busy = true;
                }
            }

            EmailApp.EmailView {
                id: view
                anchors.fill: parent
                mail: fakeMail
                preferences: fakePreferences
                onCloseRequested: window.closeRequestCount += 1
            }
        }
    }

    function sampleProfiles() {
        return [
            {profileId: "profile-1", accountName: "CoastLine", identity: "james@example.test", color: "#30c7e8", unread: 2},
            {profileId: "profile-2", accountName: "Studio", identity: "hello@example.test", color: "#a98df5", unread: 0}
        ];
    }

    function sampleFolders() {
        return [
            {profileId: "profile-1", folderId: "inbox-1", role: "inbox", name: "Inbox", unread: 2},
            {profileId: "profile-1", folderId: "sent-1", role: "sent", name: "Sent", unread: 0},
            {profileId: "profile-2", folderId: "inbox-2", role: "inbox", name: "Inbox", unread: 0}
        ];
    }

    function sampleMessages() {
        return [
            {profileId: "profile-1", folderId: "inbox-1", messageId: "message-1", senderName: "Avery", senderAddress: "avery@example.test",
                subject: "Design notes", preview: "The new layout is ready.", bodyText: "The new layout is ready for a careful review.",
                receivedLabel: "10:42", unread: true, flagged: true, hasAttachment: true, attachmentName: "notes.pdf",
                remoteContentBlocked: true, accountColor: "#30c7e8"},
            {profileId: "profile-1", folderId: "inbox-1", messageId: "message-2", senderName: "Morgan", senderAddress: "morgan@example.test",
                subject: "Weekend plans", preview: "Let us meet by the water.", bodyText: "Let us meet by the water on Saturday.",
                receivedLabel: "Yesterday", unread: false, flagged: false, hasAttachment: false, remoteContentBlocked: false,
                accountColor: "#30c7e8"},
            {profileId: "profile-1", folderId: "sent-1", messageId: "message-3", senderName: "James", senderAddress: "james@example.test",
                subject: "Project update", preview: "Everything is on track.", bodyText: "Everything is on track.",
                receivedLabel: "Monday", unread: false, flagged: false, hasAttachment: false, remoteContentBlocked: false,
                accountColor: "#30c7e8"}
        ];
    }

    function openWindow(properties, withMail) {
        const window = createTemporaryObject(harness, testCase, properties || {});
        verify(window !== null);
        if (withMail !== false) {
            window.mail.profiles = sampleProfiles();
            window.mail.folders = sampleFolders();
            window.mail.messages = sampleMessages();
        }
        waitForRendering(window.view);
        if (withMail !== false) {
            tryCompare(window.view, "selectedProfileId", "profile-1");
            tryCompare(window.view, "selectedFolderId", "inbox-1");
        }
        return window;
    }

    function init() { ShellTheme.previewMode = "dark"; }
    function cleanup() {
        ShellTheme.previewMode = "";
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
        ControlMetrics.contrastPreference = ControlMetrics.systemContrast;
        ControlMetrics.animationsEnabled = true;
    }

    function draftWindow(properties) {
        const window = openWindow(properties || {}, false);
        window.mail.profiles = [{profileId: "one", accountName: "Personal", draftScope: "local"}];
        tryCompare(window.view, "showDrafts", true);
        return window;
    }

    function draftControl(window, name) {
        const element = findChild(window, "emailDraft" + name);
        verify(element !== null, name);
        return element;
    }

    function compose(window) {
        const button = findChild(window, "emailCompose");
        tryCompare(button, "enabled", true);
        window.update();
        verify(waitForRendering(button));
        mouseClick(button);
        tryVerify(() => findChild(window, "emailDraftTo") !== null);
    }

    function draftRows(window, count) {
        window.mail.drafts = Array.from({length: count}, (_, i) => ({
            scope: "local", draftId: "draft-" + i, revision: "9007199254740993",
            createdUtcMs: 1710000000000 + i, updatedUtcMs: 1720000000000 - i,
            subject: "Trip " + i, to: "mara@example.test", cc: "", bcc: i === 51 ? "private@" : "",
            interrupted: i % 3 === 0, attachmentCount: i % 2, filename: i % 2 ? "ticket.pdf" : "",
            plainBody: "No search here"
        }));
        window.view.refresh();
        const list = draftControl(window, "List");
        tryCompare(list, "count", Math.min(50, count));
        return list;
    }

    function mailtoFields() {
        return {to: "avery+prints@example.test", cc: "morgan@example.test",
            subject: "<b>Studio + café</b>", plainBody: "Hi Avery,\n\n<img src='https://example.test/pixel'>"};
    }

    function mailtoAccounts() {
        return sampleProfiles().map((row, index) => withSenders(Object.assign({}, row, {
            draftScope: index ? "studio" : "personal", sendingProvider: "Fastmail"
        })));
    }

    function test_newMessageCompactAccount() {
        const window = openWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.profiles = mailtoAccounts();
        window.view.selectFolder("profile-2", "inbox-2");
        mail.attachmentStore.items = [{id: "previous", name: "previous.txt", size: 14}];
        const button = findChild(window, "emailNewMessage");
        tryVerify(() => button.visible && button.enabled);
        window.update();
        verify(waitForRendering(button));
        let right = 0;
        for (const name of ["CompactBack", "NewMessage", "OpenMessage", "Refresh", "PreferencesButton"]) {
            const item = findChild(window, "email" + name);
            const p = item.mapToItem(window.view, 0, 0);
            verify(p.x >= right && p.x + item.width <= window.width + 0.5, name);
            right = p.x + item.width;
        }
        mouseClick(button);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(window.view.compactPage, 1);
        verify(window.view.showDrafts && !button.visible);
        compare(mail.attachmentStore.items.length, 0);
        compare(draftControl(window, "Identity").displayText, "primary@studio.test");
        compare(draftControl(window, "To").text, "");
        compare(draftControl(window, "Body").text, "");
        compare(mail.writes.length, 0);
        draftControl(window, "Body").text = "A new message";
        keyClick(Qt.Key_N, Qt.ControlModifier);
        keyClick(Qt.Key_F5);
        compare(mail.identifiers, 1);
        compare(mail.refreshCount, 0);
        compare(draftControl(window, "Body").text, "A new message");
        draftControl(window, "Done").click();
        tryVerify(() => mail.drafts.length === 1);
        compare(mail.drafts[0].scope, "studio");
        compare(mail.drafts[0].plainBody, "A new message");
    }

    function test_newMessageUnifiedChoice() {
        const window = openWindow();
        const mail = window.mail;
        const all = {profileId: "unified-inbox", accountName: "All Inboxes", unified: true, syncEligible: true};
        const [personal, studio] = mailtoAccounts();
        mail.profiles = [all, personal, studio];
        window.view.selectProfile(all.profileId);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        const dialog = findChild(window, "emailComposeDialog");
        tryCompare(dialog, "opened", true);
        const account = findChild(dialog, "emailComposeAccount");
        const start = findChild(dialog, "emailComposeStart");
        tryCompare(account, "activeFocus", true);
        verify(!start.enabled && !window.view.canClose);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        keyClick(Qt.Key_F5);
        compare(mail.identifiers, 0);
        compare(mail.syncRequests, []);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(window.view.selectedProfileId, all.profileId);
        findChild(window, "emailNewMessage").click();
        tryCompare(dialog, "opened", true);
        account.activated(1);
        verify(account.displayText.includes("primary@studio.test"));
        mail.profiles = [all, studio, personal];
        tryCompare(account, "currentIndex", 0);
        verify(start.enabled);
        mail.delayList = true;
        start.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "visible", false);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(window.view.selectedProfileId, studio.profileId);
        compare(mail.requestedProfileId, studio.profileId);
        compare(mail.pages.length, 0);
        compare(mail.identifiers, 1);
        compare(draftControl(window, "Identity").displayText, "primary@studio.test");
        compare(mail.writes.length, 0);
    }

    function test_newMessageUnifiedLostScope() {
        const window = openWindow({width: 480, height: 480});
        const mail = window.mail;
        const all = {profileId: "unified-snoozed", accountName: "Snoozed", unified: true, role: "snoozed"};
        const [personal, studio] = mailtoAccounts();
        mail.profiles = [all, personal, studio];
        window.view.selectProfile(all.profileId);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        const dialog = findChild(window, "emailComposeDialog");
        tryCompare(dialog, "opened", true);
        const account = findChild(dialog, "emailComposeAccount");
        const start = findChild(dialog, "emailComposeStart");
        account.activated(0);
        verify(start.enabled);
        mail.profiles = [all, Object.assign({}, personal, {draftScope: "replacement"}), studio];
        tryCompare(start, "enabled", false);
        start.click();
        compare(mail.identifiers, 0);
        mail.profiles = [all, Object.assign({}, personal, {syncEligible: false}), studio];
        tryCompare(account, "count", 1);
        verify(!start.enabled);
        mail.available = false;
        tryCompare(dialog, "visible", false);
        mail.available = true;
        keyClick(Qt.Key_N, Qt.ControlModifier);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(window.view.selectedProfileId, studio.profileId);
        compare(mail.identifiers, 1);
        verify(!dialog.visible);
    }

    function test_newMessageLocalDrafts() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        verify(!findChild(window, "emailNewMessage").visible);
        const sort = draftControl(window, "Sort");
        sort.popup.open();
        tryCompare(sort.popup, "opened", true);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        keyClick(Qt.Key_F5);
        compare(mail.identifiers, 0);
        compare(mail.refreshCount, 0);
        sort.popup.close();
        tryCompare(sort.popup, "visible", false);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        draftControl(window, "Done").click();
        tryVerify(() => findChild(window, "emailCompose").visible);
        compare(mail.writes.length, 0);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(mail.identifiers, 2);
        compare(mail.writes.length, 0);
    }

    function test_newMessageAndRefreshGuards() {
        const window = openWindow();
        const mail = window.mail;
        const button = findChild(window, "emailNewMessage");
        verify(!button.visible);
        mail.profiles = mailtoAccounts();
        keyClick(Qt.Key_F5);
        compare(mail.syncRequests, ["profile-1"]);
        const blocked = () => {
            keyClick(Qt.Key_N, Qt.ControlModifier);
            keyClick(Qt.Key_F5);
            compare(mail.identifiers, 0);
            compare(mail.syncRequests.length, 1);
        };
        window.view.preferencesEditor.showPreferences();
        tryCompare(window.view.preferencesEditor, "opened", true);
        blocked();
        window.view.preferencesEditor.close();
        mail.busy = true;
        blocked();
        mail.busy = false;
        window.view.lifecycleBlocked = true;
        blocked();
        window.view.lifecycleBlocked = false;
        const list = findChild(window, "emailWideMessages");
        list.selecting = true;
        blocked();
        list.clearSelection();
        mail.searchActive = true;
        keyClick(Qt.Key_F5);
        compare(mail.syncRequests.length, 1);
        mail.searchActive = false;
        keyClick(Qt.Key_F5);
        compare(mail.syncRequests, ["profile-1", "profile-1"]);
    }

    function test_mailtoColdStartAndCancel() {
        const window = openWindow({width: 480, height: 480}, false);
        const mail = window.mail;
        mail.ready = false;
        mail.available = false;
        mail.busy = true;
        const fields = mailtoFields();
        verify(window.view.openMailto(fields));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        const create = findChild(dialog, "emailMailtoCreate");
        verify(!create.enabled);
        verify(!window.view.openMailto(Object.assign({}, fields, {to: "other@example.test"})));
        verify(!window.view.openMessage(Qt.resolvedUrl("sample.eml")));
        for (const [name, value] of [["To", fields.to], ["Cc", fields.cc], ["Subject", fields.subject],
                ["Body", fields.plainBody]]) {
            const label = findChild(dialog, "emailMailto" + name);
            compare(label.textFormat, Text.PlainText);
            compare(label.text, value);
        }
        mail.ready = true;
        mail.available = true;
        const accounts = mailtoAccounts();
        mail.profiles = [Object.assign({}, accounts[0], {syncEligible: false})];
        mail.busy = false;
        tryCompare(findChild(dialog, "emailMailtoAccounts"), "visible", true);
        verify(!create.enabled);
        mail.busy = true;
        mail.profiles = accounts;
        mail.folders = sampleFolders();
        mail.messages = sampleMessages();
        verify(!create.enabled);
        mail.busy = false;
        tryCompare(create, "enabled", true);
        compare(findChild(dialog, "emailMailtoAccount").displayText, "CoastLine");
        mail.notificationRequested("profile-2", "studio", "inbox-2", "message-1");
        waitForRendering(window.view);
        compare(mail.requestedProfileId, "");
        compare(mail.identifiers, 0);
        compare(mail.writes.length, 0);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(mail.writes.length, 0);
        compare(mail.drafts.length, 0);
        verify(!window.view.unsavedChanges);
    }

    function test_mailtoLongReview() {
        const window = openWindow({width: 480, height: 480});
        window.mail.profiles = mailtoAccounts();
        const fields = mailtoFields();
        fields.subject = "S".repeat(998);
        fields.plainBody = "Review the entire text.\n".repeat(2000);
        verify(window.view.openMailto(fields));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        const scroll = findChild(dialog, "emailMailtoDetails");
        const viewport = scroll.contentItem;
        const cancel = findChild(dialog, "emailMailtoCancel");
        const create = findChild(dialog, "emailMailtoCreate");
        tryVerify(() => cancel.activeFocus);
        tryVerify(() => viewport.height > 0 && viewport.contentHeight > viewport.height + 1000);
        scroll.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        tryVerify(() => viewport.contentY > viewport.originY);
        for (const button of [cancel, create]) {
            const p = button.mapToItem(window.view, 0, 0);
            verify(p.x >= 0 && p.y >= 0 && p.x + button.width <= 480 && p.y + button.height <= 480);
        }
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        verify(window.view.openMailto(mailtoFields()));
        tryCompare(dialog, "opened", true);
        tryCompare(viewport, "contentY", viewport.originY);
        keyClick(Qt.Key_Space);
        tryCompare(dialog, "visible", false);
        compare(window.mail.writes.length, 0);
        compare(window.mail.identifiers, 0);
    }

    function test_mailtoReviewAndAutosave() {
        const window = openWindow();
        const mail = window.mail;
        const accounts = mailtoAccounts();
        accounts[0].identities[1].signature = {text: "Alex Rivera", newMessages: true, replies: false,
            placement: "beforeQuote"};
        mail.profiles = accounts;
        window.view.selectProfile("profile-2");
        const fields = mailtoFields();
        verify(window.view.openMailto(fields));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        const account = findChild(dialog, "emailMailtoAccount");
        compare(account.currentIndex, 1);
        account.activated(0);
        const identity = findChild(dialog, "emailMailtoIdentity");
        identity.activated(1);
        compare(identity.displayText, "proofs@personal.test");
        mail.profiles = [accounts[1], accounts[0]];
        tryCompare(account, "currentIndex", 1);
        compare(identity.displayText, "proofs@personal.test");
        compare(mail.writes.length, 0);
        mail.delaySave = true;
        findChild(dialog, "emailMailtoCreate").click();
        tryCompare(dialog, "visible", false);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(window.view.selectedProfileId, "profile-1");
        compare(draftControl(window, "Identity").displayText, "proofs@personal.test");
        compare(draftControl(window, "To").text, fields.to);
        verify(draftControl(window, "Cc").visible);
        compare(draftControl(window, "Cc").text, fields.cc);
        compare(draftControl(window, "Bcc").text, "");
        compare(draftControl(window, "Subject").text, fields.subject);
        const body = fields.plainBody + "\n\n-- \nAlex Rivera";
        compare(draftControl(window, "Body").text, body);
        compare(mail.attachmentStore.items.length, 0);
        tryVerify(() => mail.writes.length === 1);
        compare(mail.writes[0].operation, "save");
        compare(mail.writes[0].scope, "personal");
        compare(mail.writes[0].values.identityId, "personal-proofs");
        verify(!window.view.openMailto(fields));
        mail.acknowledge();
        tryCompare(window.view, "unsavedChanges", false);
        compare(mail.drafts.length, 1);
        compare(mail.drafts[0].plainBody, body);
        compare(mail.drafts[0].bcc, "");
        verify(!window.view.openMailto(fields));
        compare(mail.writes.length, 1);
    }

    function test_mailtoStaleSelection() {
        const window = openWindow();
        const mail = window.mail;
        const [personal, studio] = mailtoAccounts();
        mail.profiles = [personal, studio];
        verify(window.view.openMailto(mailtoFields()));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        const account = findChild(dialog, "emailMailtoAccount");
        const identity = findChild(dialog, "emailMailtoIdentity");
        const create = findChild(dialog, "emailMailtoCreate");
        identity.activated(1);
        verify(create.enabled);
        mail.profiles = [Object.assign({}, personal, {identities: [personal.identities[0]]}), studio];
        tryCompare(create, "enabled", false);
        identity.activated(0);
        tryCompare(create, "enabled", true);
        const changed = Object.assign({}, personal.identities[0], {address: "replacement@personal.test"});
        mail.profiles = [Object.assign({}, personal, {identities: [changed]}), studio];
        tryCompare(create, "enabled", false);
        identity.activated(0);
        tryCompare(create, "enabled", true);
        mail.profiles = [Object.assign({}, personal, {draftScope: "replacement"}), studio];
        tryCompare(create, "enabled", false);
        account.activated(1);
        tryCompare(create, "enabled", true);
        compare(identity.displayText, "primary@studio.test");
        findChild(dialog, "emailMailtoCancel").click();
        tryCompare(dialog, "visible", false);
        compare(mail.writes.length, 0);
        verify(!findChild(window, "emailDraftBody"));
    }

    function test_mailtoBlankAndProtectedDraft() {
        const window = openWindow();
        const mail = window.mail;
        mail.profiles = [Object.assign({}, sampleProfiles()[0], {draftScope: "personal", syncEligible: true})];
        window.view.lifecycleBlocked = true;
        verify(!window.view.openMailto(mailtoFields()));
        window.view.lifecycleBlocked = false;
        verify(window.view.openMailto({to: "", cc: "", subject: "", plainBody: ""}));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        const create = findChild(dialog, "emailMailtoCreate");
        verify(create.enabled);
        create.click();
        tryCompare(dialog, "visible", false);
        const body = draftControl(window, "Body");
        compare(body.text, "");
        wait(750);
        verify(!window.view.unsavedChanges);
        compare(mail.writes.length, 0);
        body.text = "Keep these edits";
        verify(window.view.unsavedChanges);
        verify(!window.view.openMailto(mailtoFields()));
        compare(body.text, "Keep these edits");
        compare(draftControl(window, "To").text, "");
        compare(mail.identifiers, 1);
    }

    function test_localPreviewChecksLinksWithoutAccount() {
        const window = openWindow({width: 480, height: 480}, false);
        verify(window.view.openMessage(Qt.resolvedUrl("sample.eml")));
        const dialog = findChild(window, "emailMessagePreview");
        tryCompare(dialog, "opened", true);
        const preview = window.mail.messagePreview;
        const url = "https://example.test/file";
        preview.fields = Object.assign({}, preview.fields,
            {links: [{label: "Details", url, host: "example.test", canOpen: true}]});
        const review = findChild(window, "emailPreviewLinkReview");
        const button = findChild(window, "emailPreviewLinks");
        tryCompare(button, "visible", true);
        button.click();
        tryCompare(review, "opened", true);
        compare(window.mail.linkRequests.length, 0);
        window.mail.browserAvailable = true;
        findChild(review, "emailLinkOpen").click();
        tryCompare(review, "visible", false);
        compare(window.mail.linkRequests[0], ["preview-file", 0, url]);
        verify(dialog.opened);
        compare(window.mail.writes.length, 0);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !window.view.preview);
    }

    function test_localMessageAttachmentWarning() {
        const window = openWindow({width: 480, height: 480}, false);
        verify(window.view.openMessage(Qt.resolvedUrl("sample.eml")));
        const dialog = findChild(window, "emailMessagePreview");
        tryCompare(dialog, "opened", true);
        const file = {id: "script", name: "<b>script</b>.sh", size: 20, warning: "This file could run commands."};
        window.mail.messagePreview.store.items = [file];
        const summary = findChild(dialog, "emailMessageAttachmentWarnings");
        compare(summary.textFormat, Text.PlainText);
        verify(summary.text.includes(file.name) && summary.text.includes(file.warning));
        findChild(dialog.contentItem, "emailMessageFile_0").click();
        const viewer = findChild(dialog, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        compare(findChild(viewer, "emailAttachmentWarning").text, file.warning);
        findChild(viewer, "emailAttachmentSaveAs").click();
        const review = findChild(dialog, "emailAttachmentWarnings");
        tryCompare(review, "opened", true);
        verify(!findChild(dialog, "emailAttachmentSaveFile").visible);
        keyClick(Qt.Key_Escape);
        tryCompare(review, "visible", false);
        verify(viewer.opened);
        compare(window.mail.writes.length, 0);
    }

    function test_openMessageWithoutAccount() {
        const window = openWindow({width: 480, height: 480}, false);
        const file = Qt.resolvedUrl("sample.eml");
        verify(window.view.openMessage(file));
        verify(!window.view.openMessage(file));
        const dialog = findChild(window, "emailMessagePreview");
        tryCompare(dialog, "opened", true);
        verify(!window.view.openMailto(mailtoFields()));
        const body = findChild(window, "emailMessageBody");
        compare(body.textFormat, Text.PlainText);
        compare(body.text, window.mail.messagePreview.fields.plainBody);
        compare(findChild(window, "emailMessageSubject").textFormat, Text.PlainText);
        const save = findChild(window, "emailImportDraft");
        verify(!save.enabled);
        verify(save.x + save.width <= dialog.width);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !window.view.preview);
        verify(!window.mail.messagePreview.fields.subject);
        compare(window.mail.writes.length, 0);
        verify(findChild(window, "emailOpenMessage").activeFocus);
    }

    function test_importFollowsChosenAccountAndWaitsForReceipt() {
        const window = draftWindow();
        const mail = window.mail;
        const personal = mail.profiles[0];
        const studio = {profileId: "two", accountName: "Studio", draftScope: "studio"};
        mail.profiles = [personal, studio];
        mail.delaySave = true;
        const file = Qt.resolvedUrl("sample.eml");
        verify(window.view.openMessage(file));
        const account = findChild(window, "emailImportAccount");
        const save = findChild(window, "emailImportDraft");
        tryCompare(account, "currentIndex", 0);
        account.activated(1);
        mail.profiles = [studio, personal];
        tryCompare(account, "currentIndex", 0);
        compare(account.displayText, "Studio");
        save.click();
        compare(mail.writes.length, 1);
        compare(mail.writes[0].operation, "import");
        compare(mail.writes[0].scope, "studio");
        verify(!save.enabled);
        verify(!window.view.requestClose());
        verify(!findChild(window, "emailDraftBody"));
        mail.draftFinished("import", "studio", {}, "No space");
        compare(findChild(window, "emailMessagePreview").failure, "No space");
        verify(save.enabled);
        save.click();
        const draft = Object.assign({}, mail.messagePreview.fields,
            {draftId: "new-id", revision: "1", bcc: "", interrupted: false});
        mail.draftFinished("import", "studio", draft, "");
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(window.view.selectedProfileId, "two");
        compare(draftControl(window, "Body").text, draft.plainBody);
        verify(!window.view.openMessage(file));
        compare(mail.writes.length, 2);
    }

    function test_importNeverRetargetsAPausedAccount() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.delaySave = true;
        verify(window.view.openMessage(Qt.resolvedUrl("sample.eml")));
        const save = findChild(window, "emailImportDraft");
        tryCompare(save, "enabled", true);
        save.click();
        mail.profiles = [{profileId: "one", accountName: "Personal", draftScope: "replacement"}];
        mail.draftFinished("import", "local", {draftId: "draft", revision: "1"}, "");
        verify(!save.enabled);
        compare(findChild(window, "emailImportAccount").currentIndex, -1);
        verify(!findChild(window, "emailDraftBody"));
        compare(mail.writes.length, 1);
        findChild(window, "emailMessageClose").click();
        tryVerify(() => !window.view.preview);
        window.view.lifecycleBlocked = true;
        verify(!window.view.openMessage(Qt.resolvedUrl("sample.eml")));
    }

    function test_draftSearchFiltersAndSort() {
        const window = draftWindow({width: 480, height: 480});
        const list = draftRows(window, 54);
        const search = draftControl(window, "Search");
        const sort = draftControl(window, "Sort");
        const next = draftControl(window, "Next");
        waitForRendering(list);
        verify(list.height >= 60);
        mouseClick(next);
        tryCompare(list, "count", 4);
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryVerify(() => search.activeFocus);
        search.text = "PRIVATE";
        tryCompare(list, "count", 1);
        compare(list.model[0].subject, "Trip 51");
        verify(!next.visible);
        search.text = "ticket.pdf";
        tryCompare(list, "count", 27);
        keyClick(Qt.Key_Escape);
        tryCompare(list, "count", 50);
        mouseClick(draftControl(window, "Recovered"));
        tryCompare(list, "count", 18);
        mouseClick(draftControl(window, "Attachments"));
        tryCompare(list, "count", 9);
        compare(list.model[0].subject, "Trip 3");
        sort.forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(sort, "currentIndex", 1);
        tryVerify(() => list.model[0].subject === "Trip 51");
    }

    function test_draftSelectionSurvivesEditingAndConfirmsDiscard() {
        const window = draftWindow();
        const list = draftRows(window, 6);
        const search = draftControl(window, "Search");
        search.text = "Trip";
        tryCompare(list, "count", 6);
        const discard = draftControl(window, "DiscardSelected");
        const confirm = draftControl(window, "DiscardConfirm");
        mouseClick(draftControl(window, "Select"));
        const check = () => findChild(window.contentItem, "emailDraftCheck-2");
        tryVerify(() => !!check()?.visible);
        waitForRendering(check());
        mouseClick(check());
        tryCompare(check(), "checked", true);
        compare(list.currentIndex, 2);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 3);
        verify(list.activeFocus);
        keyClick(Qt.Key_Space);
        compare(discard.text, "Discard (2)");
        keyClick(Qt.Key_Return);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(draftControl(window, "Subject").text, "Trip 3");
        draftControl(window, "Body").text = "Rescheduled";
        waitForRendering(draftControl(window, "Done"));
        mouseClick(draftControl(window, "Done"));
        tryVerify(() => list.visible && list.activeFocus);
        compare(search.text, "Trip");
        compare(list.currentIndex, 0);
        compare(discard.text, "Discard (2)");
        keyClick(Qt.Key_Delete);
        tryCompare(confirm, "opened", true);
        verify(!window.view.requestClose());
        verify(confirm.standardButton(Dialog.Cancel).activeFocus);
        keyClick(Qt.Key_Escape);
        tryCompare(confirm, "visible", false);
        compare(window.mail.drafts.length, 6);
        mouseClick(discard);
        tryCompare(confirm, "opened", true);
        waitForRendering(confirm.standardButton(Dialog.Discard));
        mouseClick(confirm.standardButton(Dialog.Discard));
        tryCompare(list, "count", 4);
        compare(window.mail.drafts.length, 4);
        const removed = window.mail.writes[window.mail.writes.length - 1].values.revisions;
        compare(removed["draft-2"], "9007199254740993");
        verify(!window.mail.drafts.some(row => row.subject === "Trip 3" || row.subject === "Trip 2"));
        verify(!discard.visible);
    }

    function test_draftPageSelectionConflictAndLastPage() {
        const window = draftWindow({width: 480, height: 480});
        const list = draftRows(window, 52);
        waitForRendering(list);
        list.forceActiveFocus();
        keyClick(Qt.Key_A, Qt.ControlModifier);
        const discard = draftControl(window, "DiscardSelected");
        const confirm = draftControl(window, "DiscardConfirm");
        tryCompare(discard, "text", "Discard (50)");
        mouseClick(draftControl(window, "Next"));
        tryCompare(list, "count", 2);
        verify(!discard.visible);
        function discardPage(stale) {
            list.forceActiveFocus();
            keyClick(Qt.Key_A, Qt.ControlModifier);
            tryCompare(discard, "text", "Discard (2)");
            keyClick(Qt.Key_Delete);
            tryCompare(confirm, "opened", true);
            if (stale)
                window.mail.drafts[51].revision = "21";
            waitForRendering(confirm.standardButton(Dialog.Discard));
            mouseClick(confirm.standardButton(Dialog.Discard));
            tryCompare(confirm, "visible", false);
        }
        discardPage(true);
        compare(window.mail.drafts.length, 52);
        verify(!discard.visible);
        window.view.refresh();
        tryCompare(list, "count", 2);
        discardPage(false);
        tryCompare(list, "count", 50);
        verify(!draftControl(window, "Next").visible);
    }

    function test_draftQueriesIgnoreStaleResultsAndResetAcrossAccounts() {
        const window = draftWindow();
        const mail = window.mail;
        const list = draftRows(window, 5);
        const search = draftControl(window, "Search");
        mail.delayList = true;
        search.text = "Trip 3";
        tryVerify(() => mail.pages.length === 1);
        search.text = "Trip 1";
        mail.draftFinished("list", "local", mail.pages[0].page, "");
        compare(list.count, 0);
        tryVerify(() => mail.pages.length === 2);
        mail.delayList = false;
        mail.draftFinished("list", "local", mail.pages[1].page, "");
        tryCompare(list, "count", 1);
        compare(list.model[0].subject, "Trip 1");
        list.forceActiveFocus();
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick(Qt.Key_Delete);
        const confirm = draftControl(window, "DiscardConfirm");
        tryCompare(confirm, "opened", true);
        mail.profiles = [{profileId: "one", accountName: "Other", draftScope: "different"}];
        tryCompare(confirm, "visible", false);
        tryCompare(search, "text", "");
        tryCompare(list, "count", 0);
        verify(!draftControl(window, "DiscardSelected").visible);
        compare(mail.writes.length, 0);
    }

    function test_draftPendingDiscardAndPausedAccess() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const list = draftRows(window, 5);
        const back = findChild(window, "emailCompactBack");
        const search = draftControl(window, "Search");
        mail.profiles = mail.profiles.concat([{profileId: "two", accountName: "Other", draftScope: "other"}]);
        mail.delayDiscard = true;
        list.forceActiveFocus();
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick(Qt.Key_Delete);
        const confirm = draftControl(window, "DiscardConfirm");
        tryCompare(confirm, "opened", true);
        waitForRendering(confirm.standardButton(Dialog.Discard));
        mouseClick(confirm.standardButton(Dialog.Discard));
        verify(!back.enabled);
        verify(!window.view.requestClose());
        window.view.selectProfile("two");
        compare(window.view.selectedProfileId, "one");
        mail.draftFinished("discardMany", "local", {}, "Could not confirm discard");
        verify(back.enabled);
        compare(draftControl(window, "Error").text, "Could not confirm discard");
        compare(mail.drafts.length, 5);
        search.text = "Trip";
        tryCompare(list, "count", 5);
        mail.available = false;
        tryCompare(list, "count", 0);
        compare(search.text, "");
        mail.available = true;
        tryCompare(list, "count", 5);
    }

    function attachmentReview(window, files = []) {
        const mail = window.mail;
        const button = findChild(window, "emailReviewSend");
        tryCompare(button, "enabled", true);
        button.click();
        compare(mail.writes[mail.writes.length - 1].operation, "review");
        mail.draftFinished("review", "local", Object.assign({}, mail.drafts[0], {attachments: files}), "");
        const dialog = findChild(window, "emailSendReview");
        tryCompare(dialog, "opened", true);
        return dialog;
    }

    function test_attachmentReminderReview() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        compose(window);
        draftControl(window, "To").text = "alex@example.test";
        draftControl(window, "Body").text = "Please see the attached report.";
        const dialog = attachmentReview(window);
        const banner = findChild(dialog, "emailMissingAttachment");
        const attach = findChild(dialog, "emailReminderAttach");
        const skip = findChild(dialog, "emailReminderContinue");
        const queue = findChild(dialog, "emailQueueDraft");
        verify(banner.visible);
        tryVerify(() => attach.activeFocus);
        tryVerify(() => attach.implicitWidth + skip.implicitWidth + 8 <= banner.width - 24
            ? attach.x + attach.width <= skip.x : attach.y + attach.height <= skip.y);
        for (const button of [attach, skip, queue]) {
            const point = button.mapToItem(window.contentItem, 0, 0);
            verify(point.x >= 0 && point.x + button.width <= window.width);
            verify(point.y >= 0 && point.y + button.height <= window.height);
        }
        verify(!window.view.requestClose());
        verify(!queue.enabled);
        dialog.queueRequested();
        compare(mail.writes.length, 2);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        verify(!draftControl(window, "Body").readOnly);
        attachmentReview(window);
        verify(banner.visible);
        skip.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryCompare(banner, "visible", false);
        verify(queue.enabled);
        compare(findChild(dialog, "emailReviewSubject").text, "No subject");
        compare(mail.writes.length, 3);
        findChild(dialog, "emailReviewBack").click();
        tryCompare(dialog, "visible", false);
        attachmentReview(window);
        verify(banner.visible);
        skip.click();
        queue.click();
        compare(mail.writes.map(row => row.operation), ["save", "review", "review", "review", "queue"]);
        compare(mail.writes[4].values, mail.writes[3].values);
    }

    function test_attachmentReminderPicker() {
        const window = draftWindow();
        const mail = window.mail;
        compose(window);
        draftControl(window, "To").text = "alex@example.test";
        const body = draftControl(window, "Body");
        const text = "I’ve attached the final proof.";
        body.text = text;
        const dialog = attachmentReview(window);
        const picker = findChild(window, "emailAttachmentPicker");
        findChild(dialog, "emailReminderAttach").click();
        tryCompare(dialog, "visible", false);
        tryCompare(picker, "visible", true);
        verify(!window.view.requestClose());
        picker.reject();
        tryCompare(picker, "visible", false);
        compare(body.text, text);
        verify(!body.readOnly);
        compare(mail.writes.length, 2);
        const files = mail.attachmentStore;
        files.items = [{id: "proof", name: "proof.pdf", size: 21}];
        files.edited();
        attachmentReview(window, [{name: "proof.pdf", size: 21}]);
        verify(!dialog.missingAttachment);
        verify(findChild(dialog, "emailQueueDraft").enabled);
        dialog.reject();
        tryCompare(dialog, "visible", false);
        files.remove("proof");
        attachmentReview(window);
        verify(dialog.missingAttachment);
        mail.available = false;
        tryCompare(dialog, "visible", false);
        verify(!picker.visible);
        verify(!mail.writes.some(row => row.operation === "queue"));
    }

    function test_attachmentReminderOptOutAndQuotedText() {
        const window = draftWindow();
        compose(window);
        draftControl(window, "To").text = "alex@example.test";
        draftControl(window, "Subject").text = "Re: Invoice attached";
        const body = draftControl(window, "Body");
        body.text = "Thanks!\n\nAlex wrote:\n> Please see the attached report.";
        const dialog = attachmentReview(window);
        verify(!dialog.missingAttachment);
        dialog.reject();
        tryCompare(dialog, "visible", false);
        window.preferences.attachmentReminders = false;
        body.text = "Please see the attached report.";
        attachmentReview(window);
        verify(!dialog.missingAttachment);
        dialog.reject();
        tryCompare(dialog, "visible", false);
        window.preferences.attachmentReminders = true;
        attachmentReview(window);
        verify(dialog.missingAttachment);
        verify(!window.mail.writes.some(row => row.operation === "queue"));
    }

    function test_reviewWaitsForLatestAutosaveAndRequiresConfirmation() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        compose(window);
        mail.delaySave = true;
        draftControl(window, "To").text = "avery@example.test";
        draftControl(window, "Bcc").text = "private@example.test";
        const body = draftControl(window, "Body");
        body.text = "First";
        tryVerify(() => mail.writes.length === 1);
        body.text = "<b>Final</b>";
        keyClick(Qt.Key_Return, Qt.ControlModifier);
        tryCompare(body, "readOnly", true);
        verify(!window.view.requestClose());
        compare(mail.writes.length, 1);
        mail.acknowledge();
        compare(mail.writes[1].values.plainBody, "<b>Final</b>");
        mail.acknowledge();
        const requested = mail.writes[2];
        compare(requested.operation, "review");
        compare(requested.values, {draftId: mail.drafts[0].draftId, revision: "2"});
        const snapshot = Object.assign({}, mail.drafts[0], {attachments: [{name: "proof.pdf", size: 1024}]});
        mail.draftFinished("review", "local", snapshot, "");
        const dialog = findChild(window, "emailSendReview");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailReviewBcc").value, "private@example.test");
        compare(findChild(dialog, "emailReviewBody").textFormat, Text.PlainText);
        compare(findChild(dialog, "emailReviewSubject").text, "No subject");
        const queue = findChild(dialog, "emailQueueDraft");
        waitForRendering(queue);
        verify(queue.mapToItem(window.contentItem, 0, queue.height).y <= window.height);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        verify(!body.readOnly);
        compare(mail.writes.length, 3);
        findChild(window, "emailReviewSend").click();
        compare(mail.writes[3].operation, "review");
        mail.draftFinished("review", "local", snapshot, "");
        tryCompare(dialog, "opened", true);
        queue.click();
        verify(!queue.enabled);
        verify(!window.view.requestClose());
        keyClick(Qt.Key_Escape);
        verify(dialog.visible);
        compare(mail.writes.length, 5);
        compare(mail.writes[4].operation, "queue");
        compare(mail.writes[4].values, requested.values);
        mail.draftFinished("queue", "local", {outboxId: "row", state: "queued", issue: ""}, "");
        tryCompare(window.view, "showOutbox", true);
        tryVerify(() => mail.writes.length === 6);
        compare(mail.writes[5].operation, "outbox");
        verify(!window.view.showDrafts);
    }

    function test_lostQueueReplyKeepsSavedRevisionReadOnly() {
        const window = draftWindow();
        const mail = window.mail;
        compose(window);
        draftControl(window, "To").text = "avery@example.test";
        draftControl(window, "Body").text = "Last acknowledged text";
        findChild(window, "emailReviewSend").click();
        mail.draftFinished("review", "local", mail.drafts[0], "");
        const dialog = findChild(window, "emailSendReview");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailQueueDraft").click();
        mail.draftFinished("queue", "local", {unconfirmed: true}, "Check both folders.");
        tryCompare(dialog, "visible", false);
        verify(draftControl(window, "Body").readOnly);
        verify(!findChild(window, "emailReviewSend").visible);
        verify(!draftControl(window, "Done").visible);
        compare(draftControl(window, "Notice").text, "Check both folders.");
        findChild(window, "emailCheckOutbox").click();
        tryCompare(window.view, "showOutbox", true);
        tryVerify(() => mail.writes[mail.writes.length - 1].operation === "outbox");
        compare(mail.writes.map(item => item.operation), ["save", "review", "queue", "outbox"]);
    }

    function test_reviewValidationAndAccountPause() {
        const window = draftWindow();
        const mail = window.mail;
        compose(window);
        const button = findChild(window, "emailReviewSend");
        const notice = draftControl(window, "Notice");
        draftControl(window, "Subject").text = "Original subject";
        button.click();
        verify(notice.text.includes("recipient"));
        draftControl(window, "To").text = "avery@example.test";
        draftControl(window, "Bcc").text = "AVERY@example.test";
        button.click();
        verify(findChild(window, "emailRecipientReview").text.includes("duplicate"));
        verify(!mail.writes.some(item => item.operation === "review"));
        draftControl(window, "Bcc").text = "";
        button.click();
        compare(mail.writes[mail.writes.length - 1].operation, "review");
        mail.draftFinished("review", "local", {}, "Check the sender");
        verify(!draftControl(window, "Subject").readOnly);
        compare(notice.text, "Check the sender");
        const dialog = findChild(window, "emailSendReview");
        button.click();
        mail.draftFinished("review", "local", mail.drafts[0], "");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailQueueDraft").click();
        mail.draftFinished("queue", "local", {}, "Check the Outbox");
        tryCompare(dialog, "visible", false);
        compare(notice.text, "Check the Outbox");
        compare(draftControl(window, "Subject").text, "Original subject");
        button.click();
        mail.draftFinished("review", "local", mail.drafts[0], "");
        tryCompare(dialog, "opened", true);
        mail.available = false;
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        verify(!button.enabled);
    }

    function test_outboxRetryAndCancellationAreAccountScoped() {
        const window = draftWindow();
        const mail = window.mail;
        const list = draftRows(window, 1);
        const search = draftControl(window, "Search");
        search.text = "Absent";
        tryCompare(list, "count", 0);
        const sidebar = findChild(window, "emailWideSidebar");
        tryVerify(() => !!findChild(sidebar, "emailLocalOutbox"));
        findChild(sidebar, "emailLocalOutbox").click();
        const outbox = findChild(window, "emailOutboxList");
        tryVerify(() => mail.writes.length === 1);
        const row = {draftId: "d", revision: "2", outboxId: "first", to: "", subject: "Print",
                    state: "retryable", issue: "Refresh account", attachmentCount: 1};
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        tryCompare(outbox, "count", 1);
        tryVerify(() => !!findChild(outbox, "emailOutboxRetry-0"));
        findChild(outbox, "emailOutboxRetry-0").click();
        compare(mail.writes[1], {operation: "retryOutbox", scope: "local", values: {outboxId: "first"}});
        verify(!outbox.enabled);
        verify(!window.view.requestClose());
        window.view.selectLocalDrafts();
        verify(window.view.showOutbox);
        mail.draftFinished("retryOutbox", "local", {outboxId: "first", state: "queued", issue: ""}, "");
        compare(mail.writes[2].operation, "outbox");
        row.state = "queued";
        row.issue = "";
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        tryVerify(() => findChild(outbox, "emailOutboxCancel-0")?.enabled);
        findChild(outbox, "emailOutboxCancel-0").click();
        compare(mail.writes[3], {operation: "cancelOutbox", scope: "local", values: {outboxId: "first"}});
        mail.draftFinished("cancelOutbox", "local", {revision: "3"}, "");
        tryCompare(window.view, "showDrafts", true);
        tryCompare(list, "count", 1);
        compare(search.text, "");
        compare(outbox.count, 0);
    }

    function providerOutbox(window, provider, state = "queued", schedule = {}, backgroundEnabled = true) {
        const mail = window.mail;
        mail.profiles = [{profileId: "one", accountName: "Personal", draftScope: "local", sendingProvider: provider, backgroundEnabled}];
        window.view.selectLocalOutbox();
        tryVerify(() => mail.writes.length === 1);
        const row = {draftId: "d", revision: "2", outboxId: "first", to: "to@example.test", subject: "Print",
            state, canSend: state === "queued", canCheck: state !== "queued", issue: "", attachmentCount: 1};
        Object.assign(row, schedule);
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        tryCompare(findChild(window, "emailOutboxList"), "count", 1);
        return row;
    }

    function reviewForSend(window, row, bcc = "blind@example.test") {
        const mail = window.mail;
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => !!findChild(list, "emailOutboxReview-0")?.enabled);
        findChild(list, "emailOutboxReview-0").click();
        compare(mail.writes[mail.writes.length - 1], {scope: "local", operation: "reviewOutbox", values: {outboxId: "first"}});
        const review = {outboxId: row.outboxId, confirmation: "nonce", subject: "<b>Print</b>", identityAddress: "alias@example.test",
            to: row.to, cc: "cc@example.test", bcc, attachmentCount: row.attachmentCount};
        if (row.scheduleId)
            Object.assign(review, {scheduleId: row.scheduleId, timeZone: row.timeZone,
                scheduledUtcMs: row.scheduledUtcMs, scheduleHeld: row.scheduleHeld});
        mail.draftFinished("reviewOutbox", "local", review, "");
        const dialog = findChild(window, "emailConfirmSend");
        tryCompare(dialog, "opened", true);
        verify(!list.enabled);
        verify(!window.view.requestClose());
        const provider = mail.profiles[0].sendingProvider;
        compare(dialog.title, row.scheduleId ? "Reschedule delivery" : "Send with " + provider + "?");
        compare(findChild(dialog, "emailReviewGmailBcc").visible, provider === "Gmail" && !!bcc);
        const smtpNotice = findChild(dialog, "emailReviewSmtp");
        compare(smtpNotice.visible, ["SMTP", "Proton Mail Bridge"].includes(provider));
        if (smtpNotice.visible)
            verify(!smtpNotice.text.includes("blind@example.test"));
        const copyNotice = findChild(dialog, "emailReviewMicrosoftCopy");
        compare(copyNotice.visible, provider === "Microsoft");
        if (copyNotice.visible) {
            compare(copyNotice.text.includes("Bcc"), !!bcc);
            verify(copyNotice.text.includes("Outbox"));
            verify(!copyNotice.text.includes("blind@example.test"));
        }
        compare(dialog.draft.identityAddress, review.identityAddress);
        compare(dialog.draft.cc, review.cc);
        compare(findChild(dialog, "emailReviewBcc").value, review.bcc);
        compare(findChild(dialog, "emailReviewSubject").text, review.subject);
        compare(findChild(dialog, "emailReviewSubject").textFormat, Text.PlainText);
        compare(findChild(dialog, "emailReviewAttachmentCount").text, "Attachments (1)");
        verify(!findChild(dialog, "emailReviewBody").visible);
        return dialog;
    }

    function test_sendLaterScheduling() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const row = providerOutbox(window, "Fastmail");
        const dialog = reviewForSend(window, row);
        findChild(dialog, "emailSendLater").click();
        const day = findChild(dialog, "emailScheduleDate");
        const search = findChild(dialog, "emailScheduleZoneSearch");
        const zone = findChild(dialog, "emailScheduleZone");
        const confirm = findChild(dialog, "emailScheduleConfirm");
        const summary = findChild(dialog, "emailScheduleSummary");
        tryCompare(confirm, "enabled", true);
        day.text = "2027-02-30";
        verify(!confirm.enabled);
        verify(summary.text.includes("Check"));
        day.text = "2027-03-12";
        search.text = "missing";
        verify(!zone.enabled);
        search.text = "tokyo";
        compare(zone.count, 1);
        verify(!confirm.enabled);
        zone.activated(0);
        compare(search.text, "");
        compare(summary.text, "2027-03-12 09:30 Asia/Tokyo");
        verify(confirm.enabled);
        waitForRendering(confirm);
        const point = confirm.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= 0 && point.x + confirm.width <= window.width);
        verify(point.y >= 0 && point.y + confirm.height <= window.height);
        dialog.sendRequested();
        compare(mail.sendConfirmations, 0);
        confirm.click();
        dialog.scheduleRequested();
        tryCompare(dialog, "visible", false);
        compare(mail.writes.length, 3);
        compare(mail.writes[2], {scope: "local", operation: "scheduleOutbox", values: {
            outboxId: "first", confirmation: "nonce", scheduleId: "",
            scheduledUtcMs: Date.UTC(2027, 2, 12, 0, 30), timeZone: "Asia/Tokyo"}});
        compare(mail.sendCountdown, 0);
        mail.draftFinished("scheduleOutbox", "local", {outboxId: "first"}, "");
        compare(mail.writes[3].operation, "outbox");
        const scheduled = Object.assign({}, row, mail.writes[2].values, {scheduleId: "approved", scheduleHeld: false});
        mail.draftFinished("outbox", "local", {items: [scheduled], hasMore: false}, "");
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => findChild(list, "emailOutboxState-0")?.text === "Scheduled");
        compare(findChild(list, "emailOutboxSchedule-0").text, "2027-03-12 09:30 Asia/Tokyo");
        verify(window.view.requestClose());
    }

    function test_sendLaterBackgroundAccess() {
        const window = draftWindow({});
        const mail = window.mail;
        const row = providerOutbox(window, "Gmail", "queued", {}, false);
        const dialog = reviewForSend(window, row);
        findChild(dialog, "emailSendLater").click();
        verify(findChild(dialog, "emailScheduleSummary").text.includes("Online Accounts"));
        verify(!findChild(dialog, "emailScheduleConfirm").enabled);
        dialog.scheduleRequested();
        compare(mail.writes.length, 2);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(mail.sendConfirmations, 0);
    }

    function scheduledRow(held = false) {
        return {scheduleId: "original", scheduledUtcMs: Date.UTC(2027, 2, 12, 9, 30),
            timeZone: "UTC", scheduleHeld: held};
    }

    function test_sendLaterReschedule() {
        const window = draftWindow({});
        const mail = window.mail;
        const row = providerOutbox(window, "Microsoft", "queued", scheduledRow(true));
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => findChild(list, "emailOutboxState-0")?.text === "Needs review");
        compare(findChild(list, "emailOutboxReview-0").text, "Reschedule…");
        const dialog = reviewForSend(window, row);
        const confirm = findChild(dialog, "emailScheduleConfirm");
        verify(!confirm.enabled);
        verify(!findChild(dialog, "emailSendNow").visible);
        dialog.sendRequested();
        compare(mail.sendConfirmations, 0);
        findChild(dialog, "emailScheduleTime").text = "10:30";
        tryCompare(confirm, "enabled", true);
        confirm.click();
        tryCompare(dialog, "visible", false);
        compare(mail.writes[2], {scope: "local", operation: "scheduleOutbox", values: {
            outboxId: "first", confirmation: "nonce", scheduleId: "original",
            scheduledUtcMs: Date.UTC(2027, 2, 12, 10, 30), timeZone: "UTC"}});
        mail.draftFinished("scheduleOutbox", "local", {}, "Schedule changed");
        compare(mail.writes[3].operation, "outbox");
        mail.draftFinished("outbox", "local", {items: [], hasMore: false}, "");
        compare(findChild(window, "emailOutboxList").count, 0);
        compare(findChild(window, "emailOutbox").error, "Schedule changed");
    }

    function test_sendLaterCancel() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const schedule = Object.assign(scheduledRow(true), {canSend: false, issue: "Sender changed"});
        providerOutbox(window, "SMTP", "user-action", schedule);
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => findChild(list, "emailOutboxCancel-0")?.enabled);
        verify(!findChild(list, "emailOutboxReview-0").visible);
        const cancel = findChild(list, "emailOutboxCancel-0");
        cancel.click();
        const dialog = findChild(window, "emailCancelSchedule");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailCancelScheduleKeep").click();
        tryCompare(dialog, "visible", false);
        compare(mail.writes.length, 1);
        cancel.click();
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailCancelScheduleConfirm").click();
        tryCompare(dialog, "visible", false);
        compare(mail.writes[1], {scope: "local", operation: "cancelSchedule",
            values: {outboxId: "first", scheduleId: "original"}});
        mail.draftFinished("cancelSchedule", "local", {revision: "3"}, "");
        tryCompare(window.view, "showDrafts", true);
        compare(mail.sendConfirmations, 0);
    }

    function test_sendLaterRefresh() {
        const window = draftWindow({});
        const mail = window.mail;
        const row = providerOutbox(window, "Fastmail", "queued", scheduledRow());
        const dialog = reviewForSend(window, row);
        mail.outboxChanged();
        mail.outboxChanged();
        waitForRendering(window.contentItem);
        compare(mail.writes.length, 2);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        tryVerify(() => mail.writes.length === 3);
        compare(mail.writes[2].operation, "outbox");
        mail.draftFinished("outbox", "local", {items: [], hasMore: false}, "");
        compare(findChild(window, "emailOutboxList").count, 0);
        verify(window.view.requestClose());
    }

    function test_sendBehindCancellation_data() {
        const cases = [];
        for (const choice of ["keep", "escape", "confirm", "fail", "pending", "pending-fail"]) {
            for (const order of ["none", "early", "late"])
                cases.push({tag: choice + "-" + order, choice, order});
        }
        return cases;
    }

    function test_sendBehindCancellation(data) {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const row = providerOutbox(window, "SMTP", "unknown");
        const outbox = findChild(window, "emailOutbox");
        const scheduled = Object.assign({}, row, scheduledRow(), {state: "queued", outboxId: "later", canCancel: true});
        outbox.rows = [row, scheduled];
        outbox.change("checkSubmission", row);
        outbox.change("cancelSchedule", scheduled);
        const question = findChild(window, "emailCancelSchedule");
        tryCompare(question, "opened", true);
        const confirm = findChild(question, "emailCancelScheduleConfirm");
        const pending = data.choice.startsWith("pending");
        if (pending)
            confirm.click();
        if (data.order === "early")
            mail.outboxChanged();
        mail.draftFinished("checkSubmission", "local", {state: "unknown", outboxId: "first"}, "");
        if (data.order === "late")
            mail.outboxChanged();
        waitForRendering(window.contentItem);
        compare(mail.writes.filter(r => r.operation === "outbox").length, 1);
        const banner = findChild(window, "emailSubmissionNotice");
        verify(banner?.visible && banner.text.includes("unconfirmed"));
        if (!pending) {
            verify(question.opened);
            compare(question.entry.scheduleId, scheduled.scheduleId);
        }
        if (data.choice === "keep")
            findChild(question, "emailCancelScheduleKeep").click();
        else if (data.choice === "escape")
            keyClick(Qt.Key_Escape);
        else {
            if (!pending)
                confirm.click();
            const cancellations = mail.writes.filter(r => r.operation === "cancelSchedule");
            compare(cancellations.length, 1);
            compare(cancellations[0].values, {outboxId: "later", scheduleId: "original"});
            const failed = data.choice.endsWith("fail");
            mail.draftFinished("cancelSchedule", "local", {}, failed ? "Schedule unchanged" : "");
            if (!failed) {
                tryCompare(window.view, "showDrafts", true);
                verify(banner.visible && banner.text.includes("unconfirmed"));
                return;
            }
        }
        tryCompare(question, "visible", false);
        tryCompare(outbox, "pending", "outbox");
        verify(banner.visible);
        mail.draftFinished("outbox", "local", {items: [row, scheduled], hasMore: false}, "");
        const label = findChild(window, "emailOutboxError");
        tryVerify(() => label.visible && label.text.includes("unconfirmed"));
        compare(label.text.includes("Schedule unchanged"), data.choice.endsWith("fail"));
        verify(!banner.visible);
    }

    function test_pendingOutboxWarning_data() {
        return [
            {tag: "retryable", state: "retryable", text: "not sent"},
            {tag: "review", state: "user-action", text: "rejected"},
            {tag: "failed", state: "delivery-failed", text: "recipients"},
            {tag: "unknown", state: "unknown", text: "unconfirmed"},
            {tag: "lost", state: "", text: "Outbox and Sent"}
        ];
    }

    function test_pendingOutboxWarning(data) {
        const window = draftWindow({});
        const mail = window.mail;
        const row = providerOutbox(window, "SMTP", "unknown");
        const outbox = findChild(window, "emailOutbox");
        outbox.change("checkSubmission", row);
        window.view.selectLocalDrafts();
        window.view.selectLocalOutbox();
        tryCompare(outbox, "pending", "outbox");
        const timer = findChild(window, "emailFeedbackTimer");
        timer.interval = 50;
        mail.draftFinished("checkSubmission", "local", {outboxId: "first", state: data.state},
            data.state ? "" : "Check the Outbox and Sent.");
        const banner = findChild(window, "emailSubmissionNotice");
        wait(100);
        verify(banner.visible && banner.text.includes(data.text));
        compare(banner.text.includes("not sent"), data.state === "retryable");
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        const label = findChild(window, "emailOutboxError");
        tryVerify(() => label.visible && label.text.includes(data.text));
        mail.outboxChanged();
        tryCompare(outbox, "pending", "outbox");
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        verify(!banner.visible && label.text.includes(data.text));
    }

    function test_unseenSendWarnings() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const row = providerOutbox(window, "SMTP", "unknown");
        const outbox = findChild(window, "emailOutbox");
        const first = mail.profiles[0];
        const other = Object.assign({}, first, {profileId: "two", accountName: "Travel", draftScope: "second"});
        const feedback = findChild(window, "emailFeedbackTimer");
        compare(feedback?.interval, 12000);
        feedback.interval = 100;
        outbox.change("checkSubmission", row);
        window.view.selectLocalDrafts();
        mail.available = false;
        mail.profiles = [];
        mail.draftFinished("checkSubmission", "local", {}, "Check the Outbox and Sent.");
        const banner = findChild(window, "emailSubmissionNotice");
        verify(banner.visible && banner.text.includes("Personal") && !banner.text.includes("not sent"));
        wait(150);
        mail.profiles = [first, other];
        mail.folders = [Object.assign(sampleFolders()[0], {profileId: "one"})];
        mail.available = true;
        window.view.selectProfile("two");
        window.view.selectLocalOutbox();
        tryCompare(outbox, "pending", "outbox");
        mail.draftFinished("outbox", "second", {items: [row], hasMore: false}, "");
        outbox.change("checkSubmission", row);
        verify(!window.view.requestClose());
        verify(banner.text.includes("Closing") && banner.text.includes("Personal"));
        window.view.selectProfile("one");
        mail.draftFinished("checkSubmission", "second", {outboxId: "first", state: "delivery-failed"}, "");
        mail.notice = "Mailbox status";
        const status = findChild(window, "emailMailboxNotice");
        tryVerify(() => status.visible && status.text === mail.notice);
        window.view.showSubmissionNotice("Accepted", false);
        verify(banner.text.includes("Accepted"));
        wait(150);
        verify(!banner.text.includes("Accepted") && banner.text.includes("recipients"));
        verify(banner.text.includes("Personal") && banner.text.includes("Travel"));
        verify(window.view.requestClose());
        mail.profiles = [Object.assign({}, first, {draftScope: "new"}), other];
        window.view.selectLocalOutbox();
        tryCompare(outbox, "pending", "outbox");
        verify(banner.text.includes("Personal"));
        mail.draftFinished("outbox", "new", {}, "Cannot list");
        verify(banner.text.includes("Personal"));
        outbox.reload();
        mail.draftFinished("outbox", "new", {items: [], hasMore: false}, "");
        const label = findChild(window, "emailOutboxError");
        tryVerify(() => label.visible && label.text.includes("Personal"));
        verify(!banner.text.includes("Personal") && banner.text.includes("Travel"));
        window.view.selectLocalDrafts();
        mail.available = false;
        mail.profiles = [];
        wait(150);
        verify(banner.text.includes("Travel"));
        mail.profiles = [first];
        mail.available = true;
        tryVerify(() => !banner.visible);
    }

    function submissionProviders() {
        return [{tag: "fastmail", provider: "Fastmail"}, {tag: "gmail", provider: "Gmail"},
                {tag: "graph", provider: "Microsoft"}, {tag: "smtp", provider: "SMTP"},
                {tag: "bridge", provider: "Proton Mail Bridge"}];
    }

    function test_sendRequiresFreshConfirmation_data() {
        return submissionProviders();
    }

    function test_sendRequiresFreshConfirmation(data) {
        const window = draftWindow({width: 480, height: 480});
        window.preferences.undoSendSeconds = 0;
        const mail = window.mail;
        const row = providerOutbox(window, data.provider);
        const dialog = reviewForSend(window, row);
        const cancel = findChild(dialog, "emailReviewBack");
        compare(cancel.text, "Cancel");
        cancel.click();
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        compare(mail.writes.length, 2);
        reviewForSend(window, row);
        const send = findChild(dialog, "emailSendNow");
        const point = send.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= 0 && point.x + send.width <= window.width);
        verify(point.y >= 0 && point.y + send.height <= window.height);
        send.click();
        dialog.sendRequested();
        compare(mail.writes.length, 4);
        compare(mail.writes[3], {scope: "local", operation: "sendOutbox", values: {outboxId: "first", confirmation: "nonce"}});
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        const notice = findChild(window, "emailOutboxNotice");
        verify(notice.text.includes("Sending with " + data.provider));
        verify(!window.view.requestClose());
        mail.draftFinished("sendOutbox", "local", {outboxId: "first", state: "complete"}, "");
        compare(mail.writes[4].operation, "outbox");
        mail.draftFinished("outbox", "local", {items: [], hasMore: false}, "");
        compare(findChild(window, "emailOutboxList").count, 0);
        verify(notice.text.includes("Sent"));
        verify(window.view.requestClose());
    }

    function startUndoSend(window, provider) {
        const mail = window.mail;
        const row = providerOutbox(window, provider);
        const dialog = reviewForSend(window, row);
        findChild(dialog, "emailSendNow").click();
        dialog.sendRequested();
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        compare(mail.sendConfirmations, 1);
        compare(mail.writes.length, 2);
        compare(mail.pendingSend, {scope: "local", operation: "sendOutbox",
            values: {outboxId: "first", confirmation: "nonce"}});
        const undo = findChild(window, "emailUndoSend");
        const countdown = findChild(window, "emailSendCountdown");
        tryVerify(() => undo.visible && undo.enabled && countdown.visible);
        verify(countdown.text.includes(String(window.preferences.undoSendSeconds)));
        for (const label of [countdown, undo, findChild(window, "emailOutboxNotice")])
            verify(!label.text.includes("blind@example.test"));
        return undo;
    }

    function test_undoSendReturnsToDrafts_data() {
        return submissionProviders();
    }

    function test_undoSendReturnsToDrafts(data) {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const undo = startUndoSend(window, data.provider);
        compare(mail.sendCountdown, 10);
        const point = undo.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= 0 && point.x + undo.width <= window.width);
        verify(point.y >= 0 && point.y + undo.height <= window.height);
        verify(!window.view.requestClose());
        verify(!window.view.openMailto(mailtoFields()));
        window.view.selectLocalDrafts();
        verify(window.view.showOutbox);
        verify(!findChild(window, "emailOutboxList").enabled);
        mail.sendCountdown = 3;
        verify(findChild(window, "emailSendCountdown").text.includes("3"));
        if (data.provider === "Gmail")
            keyClick(Qt.Key_Z, Qt.ControlModifier);
        else
            mouseClick(undo);
        compare(mail.sendCountdown, 0);
        verify(!undo.visible);
        mail.expirePendingSend();
        keyClick(Qt.Key_Z, Qt.ControlModifier);
        compare(mail.writes.length, 3);
        compare(mail.writes[2], {scope: "local", operation: "cancelOutbox", values: {outboxId: "first"}});
        verify(window.view.showOutbox);
        verify(!window.view.requestClose());
        mail.drafts = [{scope: "local", draftId: "d", revision: "3", subject: "Print",
            to: "to@example.test", attachmentCount: 1, updatedUtcMs: 1710000000000}];
        mail.draftFinished("cancelOutbox", "local", {revision: "3"}, "");
        tryCompare(window.view, "showDrafts", true);
        tryCompare(draftControl(window, "List"), "count", 1);
        verify(!mail.writes.some(change => change.operation === "sendOutbox"));
    }

    function test_undoSendExpiresOnce() {
        const window = draftWindow();
        window.preferences.undoSendSeconds = 30;
        const mail = window.mail;
        const undo = startUndoSend(window, "Fastmail");
        window.preferences.undoSendSeconds = 0;
        compare(mail.sendCountdown, 30);
        mail.expirePendingSend();
        verify(!undo.visible);
        verify(!findChild(window, "emailSendCountdown").visible);
        verify(findChild(window, "emailOutboxNotice").text.includes("Sending with Fastmail"));
        keyClick(Qt.Key_Z, Qt.ControlModifier);
        mail.expirePendingSend();
        compare(mail.writes.length, 3);
        compare(mail.writes[2], {scope: "local", operation: "sendOutbox", values: {outboxId: "first", confirmation: "nonce"}});
        mail.draftFinished("sendOutbox", "local", {outboxId: "first", state: "unknown"}, "");
        compare(mail.writes[3].operation, "outbox");
        verify(findChild(window, "emailSubmissionNotice").text.includes("unconfirmed"));
        mail.draftFinished("outbox", "local", {items: [], hasMore: false}, "");
        tryVerify(() => findChild(window, "emailOutboxError").text.includes("unconfirmed"));
        verify(!undo.visible);
    }

    function test_unconfirmedSubmission_data() {
        return [
            {tag: "lost", result: {}, error: "Check the Outbox and Sent before sending again."},
            {tag: "empty", result: {}},
            {tag: "other-entry", result: {outboxId: "other", state: "retryable"}},
            {tag: "retryable", result: {outboxId: "first", state: "retryable"}}
        ];
    }

    function test_unconfirmedSubmission(data) {
        const window = draftWindow();
        window.preferences.undoSendSeconds = 0;
        const row = providerOutbox(window, "SMTP");
        const dialog = reviewForSend(window, row);
        findChild(dialog, "emailSendNow").click();
        tryCompare(dialog, "visible", false);
        const mail = window.mail;
        mail.draftFinished("sendOutbox", "local", data.result, data.error || "");
        const banner = findChild(window, "emailSubmissionNotice");
        const retryable = data.tag === "retryable";
        const text = retryable ? "The message was not sent. Retry checks it again without sending." : "Outbox and Sent";
        tryVerify(() => banner.visible && banner.text.includes(text));
        compare(banner.text.includes("not sent"), retryable);
        mail.draftFinished("outbox", "local", {items: [row], hasMore: false}, "");
        const label = findChild(window, "emailOutboxError");
        tryVerify(() => label.visible && label.text.includes(text));
        compare(label.text.includes("not sent"), retryable);
        compare(mail.writes.filter(entry => entry.operation === "sendOutbox").length, 1);
    }

    function test_submitLeavesDraftsUsable_data() {
        return ["sendOutbox", "checkSubmission"].map(operation => ({tag: operation, operation}));
    }

    function test_submitLeavesDraftsUsable(data) {
        const window = draftWindow();
        const mail = window.mail;
        const list = findChild(window, "emailOutboxList");
        window.preferences.undoSendSeconds = 0;
        if (data.operation === "sendOutbox") {
            const row = providerOutbox(window, "SMTP");
            const dialog = reviewForSend(window, row);
            findChild(dialog, "emailSendNow").click();
            tryCompare(dialog, "visible", false);
        } else {
            providerOutbox(window, "SMTP", "unknown");
            tryVerify(() => !!findChild(list, "emailOutboxCheck-0")?.visible);
            findChild(list, "emailOutboxCheck-0").click();
        }
        verify(!window.view.requestClose());
        window.view.selectLocalDrafts();
        tryCompare(window.view, "showDrafts", true);
        window.view.selectLocalOutbox();
        tryCompare(window.view, "showOutbox", true);
        tryVerify(() => mail.writes[mail.writes.length - 1].operation === "outbox");
        mail.draftFinished("outbox", "local", {items: [{outboxId: "first", state: "unknown", canCheck: true}], hasMore: false}, "");
        tryVerify(() => !!findChild(list, "emailOutboxCheck-0"));
        verify(!findChild(list, "emailOutboxCheck-0").visible);
        window.view.selectLocalDrafts();
        compose(window);
        draftControl(window, "Body").text = "Edit";
        verify(!window.view.requestClose());
        const notice = findChild(window, "emailSubmissionNotice");
        tryVerify(() => notice.visible && notice.text.includes("Closing"));
        compare(draftControl(window, "Body").text, "Edit");
        mail.draftFinished(data.operation, "local", {outboxId: "first", state: "complete"}, "");
        tryVerify(() => notice.visible && notice.text.includes("Sent"));
        compare(draftControl(window, "Body").text, "Edit");
        compare(mail.writes.filter(entry => entry.operation === data.operation).length, 1);
    }

    function test_undoSendFailedRestore() {
        const window = draftWindow();
        const mail = window.mail;
        startUndoSend(window, "SMTP").click();
        compare(mail.writes[2].operation, "cancelOutbox");
        mail.draftFinished("cancelOutbox", "local", {unconfirmed: true}, "Check Local drafts and the Outbox");
        verify(window.view.showOutbox);
        verify(findChild(window, "emailOutboxError").text.includes("Local drafts"));
        verify(!findChild(window, "emailUndoSend").visible);
        mail.expirePendingSend();
        verify(!mail.writes.some(change => change.operation === "sendOutbox"));
    }

    function test_undoSendInvalidated_data() {
        return ["scope", "provider", "owner", "unavailable", "disabled"].map(tag => ({tag, change: tag}));
    }

    function test_undoSendInvalidated(data) {
        const window = draftWindow();
        const mail = window.mail;
        const undo = startUndoSend(window, "Gmail");
        if (data.change === "owner") {
            // The native client may already have dropped the countdown when
            // the service owner changes and the window observes disconnection.
            verify(mail.stopPendingSend());
            mail.available = false;
            mail.draftFinished("sendOutbox", "local", {}, "Send stopped.");
        } else if (data.change === "unavailable")
            mail.available = false;
        else if (data.change === "disabled")
            window.view.lifecycleBlocked = true;
        else
            mail.profiles = [Object.assign({}, mail.profiles[0], data.change === "scope"
                ? {draftScope: "other"} : {sendingProvider: "Microsoft"})];
        tryCompare(mail, "sendCountdown", 0);
        verify(!undo.visible);
        verify(findChild(window, "emailSubmissionNotice").text.includes("Send stopped"));
        mail.available = true;
        window.view.lifecycleBlocked = false;
        mail.expirePendingSend();
        tryVerify(() => mail.writes.length === 3);
        compare(mail.writes[2], {scope: data.change === "scope" ? "other" : "local",
            operation: "outbox", values: {offset: 0}});
        verify(!mail.pendingSend);
    }

    function test_graphReviewWithoutBlindRecipients() {
        const window = draftWindow({width: 480, height: 480});
        const row = providerOutbox(window, "Microsoft");
        const dialog = reviewForSend(window, row, "");
        verify(!findChild(dialog, "emailReviewBcc").visible);
        findChild(dialog, "emailReviewBack").click();
        tryCompare(dialog, "visible", false);
        verify(!window.mail.writes.some(change => change.operation === "sendOutbox"));
    }

    function test_reviewClosesOnProviderChange() {
        const window = draftWindow();
        const mail = window.mail;
        const row = providerOutbox(window, "Gmail");
        const dialog = reviewForSend(window, row);
        mail.profiles = [{profileId: "one", accountName: "Personal", draftScope: "local", sendingProvider: "Fastmail"}];
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        dialog.sendRequested();
        tryVerify(() => mail.writes.length === 3);
        compare(mail.writes[2].operation, "outbox");
        verify(!mail.writes.some(change => change.operation === "sendOutbox"));
    }

    function test_reviewClosesOnScopeChange_data() {
        return submissionProviders();
    }

    function test_reviewClosesOnScopeChange(data) {
        const window = draftWindow();
        const mail = window.mail;
        const row = providerOutbox(window, data.provider);
        const dialog = reviewForSend(window, row);
        mail.profiles = [{profileId: "one", draftScope: "other", accountName: "Other"}];
        tryCompare(dialog, "visible", false);
        compare(dialog.draft, {});
        dialog.sendRequested();
        tryVerify(() => mail.writes.length === 3);
        compare(mail.writes[2], {scope: "other", operation: "outbox", values: {offset: 0}});
        mail.draftFinished("outbox", "other", {items: [row], hasMore: false}, "");
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => !!findChild(list, "emailOutboxReview-0"));
        verify(!findChild(list, "emailOutboxReview-0").visible);
    }

    function test_engineSubmissionShowsActivityOnlyWhileRunning() {
        const window = draftWindow();
        const mail = window.mail;
        const row = providerOutbox(window, "SMTP", "unknown");
        const list = findChild(window, "emailOutboxList");
        const state = () => findChild(list, "emailOutboxState-0");
        tryVerify(() => state()?.text === "Status unknown");
        compare(String(state().color), String(ShellTheme.error));
        for (const activity of ["sending", "checking", ""]) {
            const count = mail.writes.length;
            mail.outboxChanged();
            tryVerify(() => mail.writes.length === count + 1);
            mail.draftFinished("outbox", "local", {items: [Object.assign({}, row, {activity})], hasMore: false}, "");
            const label = activity === "sending" ? "Sending…" : activity === "checking" ? "Checking…" : "Status unknown";
            tryVerify(() => state()?.text === label);
            compare(String(state().color), String(activity ? ShellTheme.accentText : ShellTheme.error));
            compare(findChild(list, "emailOutboxAdvice-0").visible, !activity);
            compare(findChild(list, "emailOutboxCheck-0").visible, !activity);
        }
    }

    function test_recoveryNeverResends_data() {
        return submissionProviders();
    }

    function test_recoveryNeverResends(data) {
        const window = draftWindow();
        const mail = window.mail;
        const row = providerOutbox(window, data.provider, "unknown");
        const list = findChild(window, "emailOutboxList");
        for (const state of ["unknown", "accepted", "delivery-failed", "complete"]) {
            tryVerify(() => !!findChild(list, "emailOutboxCheck-0")?.visible);
            for (const suffix of ["Retry", "Cancel", "Review"])
                verify(!findChild(list, "emailOutbox" + suffix + "-0").visible);
            findChild(list, "emailOutboxCheck-0").click();
            verify(findChild(window, "emailOutboxNotice").text.includes(data.provider));
            compare(mail.writes[mail.writes.length - 1], {scope: "local", operation: "checkSubmission", values: {outboxId: "first"}});
            mail.draftFinished("checkSubmission", "local", {state, outboxId: "first"}, "");
            compare(mail.writes[mail.writes.length - 1].operation, "outbox");
            const entry = Object.assign({}, row, {state: state === "unknown" ? "unknown" : "accepted",
                deliveryFailed: state === "delivery-failed"});
            mail.draftFinished("outbox", "local", {items: state === "complete" ? [] : [entry], hasMore: false}, "");
            if (state === "delivery-failed")
                tryVerify(() => findChild(window, "emailOutboxError").text.includes("recipients"));
        }
        compare(list.count, 0);
        verify(!mail.writes.some(change => change.operation === "sendOutbox"));
    }

    function test_outboxPagingUnknownAndStaleAccount() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        window.view.selectLocalOutbox();
        const list = findChild(window, "emailOutboxList");
        tryVerify(() => mail.writes.length === 1);
        const rows = Array.from({length: 50}, (_, index) => ({draftId: "d" + index, outboxId: "o" + index,
            revision: "1", subject: "Page " + index, to: "", attachmentCount: 0,
            state: index ? "queued" : "unknown", issue: ""}));
        mail.draftFinished("outbox", "local", {items: rows, hasMore: true}, "");
        tryCompare(list, "count", 50);
        tryVerify(() => !!findChild(list, "emailOutboxCancel-0"));
        verify(!findChild(list, "emailOutboxCancel-0").visible);
        verify(!findChild(list, "emailOutboxRetry-0").visible);
        findChild(window, "emailOutboxNext").click();
        compare(mail.writes[1].values.offset, 50);
        mail.profiles = [{profileId: "one", draftScope: "other", accountName: "Other"}];
        tryCompare(list, "count", 0);
        mail.draftFinished("outbox", "local", {items: [rows[0]], hasMore: false}, "");
        tryVerify(() => mail.writes.length === 3);
        compare(mail.writes[2].scope, "other");
        compare(mail.writes[2].values.offset, 0);
        compare(list.count, 0);
        mail.draftFinished("outbox", "other", {}, "Cannot list");
        compare(findChild(window, "emailOutboxError").text, "Cannot list");
        window.view.refresh();
        compare(mail.writes[3].scope, "other");
        mail.draftFinished("outbox", "other", {items: [rows[3]], hasMore: false}, "");
        tryCompare(list, "count", 1);
        mail.available = false;
        tryCompare(list, "count", 0);
    }

    function test_duplicateWaitsForAutosaveAndKeepsTheOriginal() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        compose(window);
        const button = draftControl(window, "Actions");
        verify(!button.enabled);
        mail.delaySave = true;
        draftControl(window, "To").text = "unfinished@";
        draftControl(window, "Bcc").text = "private@example.test";
        const body = draftControl(window, "Body");
        body.text = "First";
        tryVerify(() => mail.writes.length === 1);
        body.text = "Latest";
        keyClick(Qt.Key_D, Qt.ControlModifier);
        tryCompare(button, "enabled", false);
        verify(!window.view.requestClose());
        verify(body.readOnly);
        compare(mail.writes.length, 1);
        mail.acknowledge();
        compare(mail.writes[1].operation, "save");
        compare(mail.writes[1].values.interrupted, false);
        compare(mail.writes[1].values.plainBody, "Latest");
        mail.acknowledge();
        compare(mail.writes[2].operation, "duplicate");
        compare(mail.writes[2].values.revision, "2");
        mail.acknowledge();
        tryCompare(draftControl(window, "Title"), "text", "Draft copy");
        verify(!body.readOnly);
        compare(mail.drafts.length, 2);
        const source = mail.drafts[1];
        verify(mail.drafts[0].draftId !== source.draftId);
        compare(mail.drafts[0].bcc, "private@example.test");
        compare(mail.drafts[0].to, "unfinished@");
        mail.delaySave = false;
        body.text = "Only the copy";
        waitForRendering(draftControl(window, "Done"));
        mouseClick(draftControl(window, "Done"));
        tryCompare(draftControl(window, "List"), "count", 2);
        compare(mail.drafts[0].plainBody, "Only the copy");
        compare(mail.drafts[1].plainBody, "Latest");
        compare(mail.drafts[1].draftId, source.draftId);
    }

    function test_duplicateFailureAndRecoveredDraft() {
        const window = draftWindow();
        const mail = window.mail;
        const list = draftRows(window, 1);
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        mail.delaySave = true;
        const more = draftControl(window, "Actions");
        waitForRendering(more);
        mouseClick(more);
        const menu = draftControl(window, "Menu");
        tryCompare(menu, "opened", true);
        const duplicate = draftControl(window, "Duplicate");
        waitForRendering(duplicate);
        mouseClick(duplicate);
        tryCompare(menu, "visible", false);
        compare(mail.writes.length, 1);
        compare(mail.writes[0].operation, "duplicate");
        mail.draftFinished("duplicate", "local", {}, "Uncertain outcome");
        verify(draftControl(window, "Notice").text.includes("Check Local drafts"));
        compare(mail.drafts.length, 1);
        verify(mail.drafts[0].interrupted);
        draftControl(window, "Body").text = "Still the original";
        keyClick(Qt.Key_S, Qt.ControlModifier);
        compare(mail.writes[1].values.draftId, mail.drafts[0].draftId);
        mail.draftFinished("save", "local", {conflict: true}, "Conflict");
        verify(!more.enabled);
        compare(mail.writes.length, 2);
    }

    function test_exportReviewPreservesBccAndCancelsOnPause() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const mail = window.mail;
        const store = mail.attachmentStore;
        const to = draftControl(window, "To");
        const bcc = draftControl(window, "Bcc");
        const review = draftControl(window, "ExportReview");
        to.text = "incomplete@";
        bcc.text = "hidden@";
        keyClick(Qt.Key_E, Qt.ControlModifier | Qt.ShiftModifier);
        verify(!review.visible);
        verify(draftControl(window, "Notice").text.includes("To address"));
        to.text = '"Bell, Casey" <casey@example.test>; sam@example.test';
        draftControl(window, "Cc").text = "avery@example.test";
        draftControl(window, "Subject").text = "Plan";
        draftControl(window, "Body").text = "At noon";
        keyClick(Qt.Key_E, Qt.ControlModifier | Qt.ShiftModifier);
        tryCompare(review, "opened", true);
        verify(!window.view.requestClose());
        const choose = draftControl(window, "ExportChoose");
        verify(choose.activeFocus);
        keyClick(Qt.Key_Escape);
        tryCompare(review, "visible", false);
        compare(store.savedMessage, null);
        const button = draftControl(window, "Actions");
        waitForRendering(button);
        mouseClick(button);
        tryCompare(draftControl(window, "Menu"), "opened", true);
        const save = draftControl(window, "Export");
        waitForRendering(save);
        mouseClick(save);
        tryCompare(review, "opened", true);
        waitForRendering(choose);
        mouseClick(choose);
        const picker = draftControl(window, "ExportFile");
        tryCompare(picker, "visible", true);
        picker.accept();
        tryVerify(() => !!store.savedMessage);
        const saved = store.savedMessage;
        compare(saved.scope, "local");
        compare(saved.draftId, "draft-1");
        compare(Object.keys(saved.fields).sort(), ["cc", "plainBody", "subject", "to"]);
        compare(saved.fields.to, '"Bell, Casey" <casey@example.test>,sam@example.test');
        compare(saved.fields.cc, "avery@example.test");
        compare(saved.fields.subject, "Plan");
        compare(saved.fields.plainBody, "At noon");
        compare(bcc.text, "hidden@");
        const conflict = findChild(window, "emailAttachmentConflict");
        tryCompare(conflict, "opened", true);
        mail.available = false;
        tryCompare(conflict, "visible", false);
        verify(!store.exporting);
        verify(!button.enabled);
        compare(store.choice, "");
    }

    function test_autosaveReopenAndConfirmDiscard() {
        const window = draftWindow();
        compose(window);
        const mail = window.mail;
        const to = draftControl(window, "To");
        to.text = "mara@example.test";
        mouseClick(draftControl(window, "Copies"));
        draftControl(window, "Cc").text = "alex@example.test";
        draftControl(window, "Bcc").text = "sam@example.test";
        draftControl(window, "Subject").text = "A walk";
        const body = "Hi!\n\n<b>Just text</b> ✓";
        draftControl(window, "Body").text = body;
        verify(window.view.unsavedChanges);
        tryCompare(window.view, "unsavedChanges", false);
        compare(mail.writes.length, 1);
        verify(mail.writes[0].values.interrupted);
        mouseClick(draftControl(window, "Done"));
        tryCompare(draftControl(window, "List"), "count", 1);
        compare(mail.writes.length, 2);
        verify(!mail.drafts[0].interrupted);
        const list = draftControl(window, "List");
        list.forceActiveFocus();
        list.currentIndex = 0;
        keyClick(Qt.Key_Return);
        tryVerify(() => findChild(window, "emailDraftBody") !== null);
        compare(draftControl(window, "To").text, "mara@example.test");
        compare(draftControl(window, "Cc").text, "alex@example.test");
        compare(draftControl(window, "Bcc").text, "sam@example.test");
        compare(draftControl(window, "Subject").text, "A walk");
        compare(draftControl(window, "Body").text, body);
        verify(!window.view.unsavedChanges);
        waitForRendering(draftControl(window, "Discard"));
        mouseClick(draftControl(window, "Discard"));
        const dialog = draftControl(window, "Confirm");
        tryCompare(dialog, "opened", true);
        verify(!window.view.requestClose());
        waitForRendering(dialog.standardButton(Dialog.Cancel));
        mouseClick(dialog.standardButton(Dialog.Cancel));
        tryCompare(dialog, "visible", false);
        compare(mail.drafts.length, 1);
        mouseClick(draftControl(window, "Discard"));
        tryCompare(dialog, "opened", true);
        waitForRendering(dialog.standardButton(Dialog.Cancel));
        mouseClick(dialog.standardButton(Dialog.Discard));
        tryCompare(list, "count", 0);
        compare(mail.writes.length, 3);
        compare(mail.writes[2].values.revision, "2");
    }

    Component {
        id: spellingFixture
        TestSpelling {}
    }

    function spellingDraft(options = {}) {
        const window = draftWindow({width: 480, height: 480});
        const spelling = createTemporaryObject(spellingFixture, window, options);
        window.mail.spelling = spelling;
        compose(window);
        return {window, spelling, subject: draftControl(window, "Subject"), body: draftControl(window, "Body"),
            menu: findChild(window, "emailSpellingMenu"), dialog: findChild(window, "emailSpellingDialog")};
    }

    function spellingAction(menu, name) {
        tryCompare(menu, "opened", true);
        const action = () => findChild(menu.contentItem, "emailSpelling" + name);
        tryVerify(() => action()?.visible && action().enabled);
        // Suggestions arrive asynchronously and change the menu's height.
        waitForPolish(menu.contentItem);
        return action();
    }

    function test_spellingCorrections() {
        const {window, spelling, subject, body, menu} = spellingDraft();
        draftControl(window, "Bcc").text = "private@example.test";
        subject.text = "Print workshp";
        body.text = "📦 Bring the sampels.";
        tryCompare(spelling, "checkedBody", body.text);
        compare(spelling.checkedSubject, subject.text);
        subject.forceActiveFocus();
        subject.cursorPosition = 0;
        keyClick(Qt.Key_F7);
        const replacement = spellingAction(menu, "Suggestion0");
        tryVerify(() => replacement.activeFocus);
        keyClick(Qt.Key_Return);
        tryCompare(subject, "text", "Print workshop");
        tryCompare(menu, "visible", false);
        tryCompare(spelling, "checkedSubject", subject.text);
        const rect = body.positionToRectangle(body.text.indexOf("sampels") + 2);
        mouseClick(body, rect.x, rect.y + rect.height / 2, Qt.RightButton);
        mouseClick(spellingAction(menu, "Suggestion0"));
        tryCompare(body, "text", "📦 Bring the samples.");
        body.undo();
        compare(body.text, "📦 Bring the sampels.");
        body.redo();
        compare(body.text, "📦 Bring the samples.");
        subject.undo();
        compare(subject.text, "Print workshp");
        subject.redo();
        compare(subject.text, "Print workshop");
        tryCompare(window.view, "unsavedChanges", false);
        const saved = window.mail.drafts[0];
        compare(saved.subject, subject.text);
        compare(saved.plainBody, body.text);
        compare(saved.bcc, "private@example.test");
    }

    function test_spellingScrolledSubject() {
        const {window, spelling, subject, menu} = spellingDraft();
        subject.text = "Details of the 2026 exhibition and open studio for our print workshp";
        subject.forceActiveFocus();
        subject.cursorPosition = subject.length;
        tryCompare(spelling, "checkedSubject", subject.text);
        const cursor = subject.cursorRectangle;
        mouseClick(subject, cursor.x - 3, cursor.y + cursor.height / 2, Qt.RightButton);
        mouseClick(spellingAction(menu, "Suggestion0"));
        tryVerify(() => subject.text.endsWith("print workshop"));
        subject.undo();
        compare(subject.text, "Details of the 2026 exhibition and open studio for our print workshp");
    }

    function test_spellingAddAndIgnore() {
        const {window, spelling, subject, body, menu, dialog} = spellingDraft();
        subject.text = "Print workshp";
        body.text = "New workshp sampels";
        tryCompare(spelling, "checkedBody", body.text);
        subject.forceActiveFocus();
        subject.cursorPosition = 8;
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        mouseClick(spellingAction(menu, "Ignore"));
        tryCompare(menu, "visible", false);
        compare(spelling.addedWord, "");
        body.forceActiveFocus();
        body.cursorPosition = 0;
        keyClick(Qt.Key_F7);
        mouseClick(spellingAction(menu, "Add"));
        tryCompare(spelling, "addedWord", "sampels");
        tryCompare(menu, "visible", false);
        keyClick(Qt.Key_F7);
        tryCompare(dialog, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(draftControl(window, "Body").text, "New workshp sampels");
        compare(subject.text, "Print workshp");
    }

    function test_spellingStaleResults() {
        const {window, spelling, body, menu} = spellingDraft({delaySuggestions: true});
        body.text = "workshp";
        tryCompare(spelling, "checkedBody", body.text);
        body.forceActiveFocus();
        keyClick(Qt.Key_F7);
        tryCompare(menu, "opened", true);
        const oldRequest = spelling.suggestionRequest;
        verify(oldRequest > 0);
        keyClick(Qt.Key_Escape);
        tryCompare(menu, "visible", false);
        compare(draftControl(window, "Body").text, "workshp");
        body.text = "sampels";
        tryCompare(spelling, "checkedBody", body.text);
        keyClick(Qt.Key_F7);
        tryCompare(menu, "opened", true);
        verify(spelling.suggestionRequest > oldRequest);
        spelling.suggested(spelling.suggestionRequest, ["samples"]);
        spelling.suggested(oldRequest, ["workshop"]);
        compare(spellingAction(menu, "Suggestion0").text, "samples");
        window.mail.available = false;
        tryCompare(menu, "visible", false);
        verify(body.readOnly);
        verify(!findChild(window, "emailSpellingButton").enabled);
        compare(body.text, "sampels");
    }

    function test_spellingLanguages_data() {
        return [{tag: "installed", languages: ["en_US", "de_DE"]}, {tag: "missing", languages: []}];
    }

    function test_spellingLanguages(data) {
        const {window, spelling, dialog, body} = spellingDraft({languages: data.languages,
            language: data.languages[0] || ""});
        mouseClick(findChild(window, "emailSpellingButton"));
        tryCompare(dialog, "opened", true);
        const picker = findChild(dialog, "emailSpellingLanguage");
        if (data.languages.length) {
            compare(picker.currentIndex, 1);
            picker.activated(2);
            compare(spelling.language, "de_DE");
            picker.activated(0);
            compare(spelling.language, "");
        } else {
            verify(!picker.visible || !picker.enabled);
        }
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        verify(!window.view.unsavedChanges);
        body.text = "Save workshp anyway";
        tryVerify(() => window.mail.drafts.length === 1);
        compare(window.mail.drafts[0].plainBody, body.text);
        verify(!spelling.inspected || !spelling.checkedBody);
    }

    Component {
        id: contactBook
        QtObject {
            property string scope: ""
            property bool suggesting: false
            property bool granted: false
            property bool busy: false
            property string error: ""
            property var candidates: []
            property var reviewed: []
            signal picked(string rawMailbox)
            function bindProfile(profile, label, loadSuggestions) {
                scope = profile;
                suggesting = loadSuggestions;
                busy = false;
                granted = false;
                candidates = [];
            }
            function requestAccess() {
                granted = true;
                candidates = ["Saved Alex <alex@example.test>", "Alex <alex+work@example.test>"];
                return true;
            }
            function revoke() {
                granted = false;
                candidates = [];
            }
            function pick() { busy = true; return true; }
            function review(address, mode) { reviewed = [address, mode]; return true; }
        }
    }

    function test_contactsPreferencesAreIndependent() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const book = createTemporaryObject(contactBook, window);
        window.view.contactBook = book;
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncEligible: true}),
            {profileId: "two", accountName: "Studio", draftScope: "work", syncEligible: true}];
        mail.recent = {local: ["Recent <recent@example.test>"]};
        const preferences = window.view.preferencesEditor;
        preferences.showPreferences();
        tryCompare(preferences, "opened", true);
        findChild(preferences.contentItem, "emailRecipientManage").click();
        const dialog = findChild(window, "emailRecipientPreferences");
        tryCompare(dialog, "opened", true);
        const access = findChild(dialog, "emailRecipientContacts");
        tryCompare(access, "visible", true);
        compare(book.scope, "local");
        verify(book.suggesting && !book.granted);
        access.click();
        verify(book.granted);
        access.click();
        verify(!book.granted);
        const recents = findChild(dialog, "emailRecipientList");
        compare(recents.count, 1);
        tryVerify(() => recents.height >= 56, 1000, "Room for one recent recipient");
        compare(mail.historyRequests, [{scope: "local", action: "load", address: ""}]);
        access.click();
        dialog.select("work");
        compare(book.scope, "work");
        verify(!book.granted);
        dialog.close();
        tryCompare(book, "scope", "");
    }

    function test_contactSuggestionsAndOneOffPicking() {
        const window = draftWindow({width: 480, height: 540});
        const mail = window.mail;
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncEligible: true})];
        mail.recent = {local: ["Recent <ALEX@example.test>", "Alba <alba@example.test>"]};
        const book = createTemporaryObject(contactBook, window);
        window.view.contactBook = book;
        window.view.selectLocalDrafts();
        tryCompare(window.view, "showDrafts", true);
        compose(window);
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        tryCompare(input, "activeFocus", true);
        compare(book.scope, "local");
        verify(book.suggesting);
        book.requestAccess();
        draftControl(window, "Bcc").text = "ALBA@example.test";
        keyClick(Qt.Key_A);
        tryCompare(to, "suggestionsOpen", true);
        compare(to.suggestions.map(item => item.raw), book.candidates);
        verify(to.suggestions[0].fromContacts);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(to.text, "Saved Alex <alex@example.test>");
        keyClick(Qt.Key_A);
        compare(to.suggestions.length, 1);
        book.revoke();
        tryCompare(to, "suggestionsOpen", false);
        compare(input.text, "a");
        const picker = draftControl(window, "ToPick");
        picker.click();
        verify(book.busy);
        book.busy = false;
        book.picked("alba@example.test");
        compare(to.text, "Saved Alex <alex@example.test>, a");
        verify(draftControl(window, "Notice").text.includes("already"));
        picker.click();
        book.busy = false;
        book.picked("Chosen <picked@example.test>");
        compare(to.text, "Saved Alex <alex@example.test>, Chosen <picked@example.test>, a");
        compare(input.text, "a");
        picker.click();
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncEligible: false})];
        tryCompare(book, "scope", "");
        book.picked("stale@example.test");
        verify(!to.text.includes("stale"));
        verify(!picker.visible);
    }

    function test_messageContactsUseOnlyCurrentVisibleHeaders() {
        const window = openWindow({}, false);
        const mail = window.mail;
        const book = createTemporaryObject(contactBook, window);
        window.view.contactBook = book;
        mail.profiles = [{profileId: "one", draftScope: "local", accountName: "Personal", syncEligible: true}];
        mail.folders = [{profileId: "one", folderId: "in", role: "inbox", name: "Inbox"}];
        mail.messages = [{profileId: "one", folderId: "in", messageId: "one",
            recipients: "wrong@example.test", metadataOnly: true}];
        tryCompare(window.view, "selectedFolderId", "in");
        window.view.selectMessage("one");
        const button = findChild(findChild(window, "emailWideReader"), "emailReaderContacts");
        verify(!button.visible);
        mail.reading = {messageId: "one", state: "loaded", sourceScope: "local", replyReady: true,
            plainText: "wrong@example.test", contactMailboxes: ["From <from@example.test>", "to@example.test"]};
        tryCompare(button, "visible", true);
        verify(!book.suggesting);
        button.click();
        const dialog = findChild(window, "emailContactDialog");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailContactAction-view").click();
        compare(book.reviewed, ["From <from@example.test>", "view"]);
        const addresses = findChild(dialog, "emailContactAddresses");
        addresses.forceActiveFocus();
        keyClick(Qt.Key_Down);
        findChild(dialog, "emailContactAction-add").click();
        compare(book.reviewed, ["to@example.test", "add"]);
        mail.reading = Object.assign({}, mail.reading, {messageId: "other"});
        tryCompare(dialog, "visible", false);
        compare(book.scope, "");
    }

    function test_recentRecipientsKeyboardAndPrivacy() {
        const window = draftWindow({width: 480, height: 540});
        const mail = window.mail;
        const row = '"Rivera, Alex" <alex@example.test>';
        mail.recent = {local: [row, "Alba <alba@example.test>", "Alix <alix@example.test>"],
            work: ["Alicia <alicia@work.test>"]};
        compose(window);
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        tryCompare(input, "activeFocus", true);
        draftControl(window, "Bcc").text = "ALBA@example.test";
        draftControl(window, "Cc").text = "alix@example.test";
        verify(!draftControl(window, "Bcc").visible);
        keyClick(Qt.Key_A);
        tryCompare(to, "suggestionsOpen", true);
        compare(to.suggestions.map(item => item.raw), [row]);
        compare(to.highlightedIndex, -1);
        keyClick(Qt.Key_Down);
        compare(to.highlightedIndex, 0);
        keyClick(Qt.Key_Escape);
        tryCompare(to, "suggestionsOpen", false);
        compare(input.text, "a");
        verify(input.activeFocus);
        keyClick(Qt.Key_L);
        tryCompare(to, "suggestionsOpen", true);
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Return);
        tryCompare(to, "chipCount", 1);
        compare(to.text, row);
        compare(input.text, "");
        keyClick(Qt.Key_A);
        compare(to.suggestions.length, 0);
        keyClick(Qt.Key_Backspace);
        mouseClick(draftControl(window, "Copies"));
        const cc = draftControl(window, "Cc");
        const bcc = draftControl(window, "Bcc");
        cc.text = "";
        bcc.text = "";
        const blind = draftControl(window, "BccInput");
        blind.forceActiveFocus();
        keyClick(Qt.Key_A);
        tryCompare(bcc, "suggestionsOpen", true);
        compare(bcc.suggestions.map(item => item.address), ["alba@example.test", "alix@example.test"]);
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Tab);
        tryCompare(bcc, "chipCount", 1);
        compare(bcc.text, "Alix <alix@example.test>");
        compare(mail.historyRequests, [{scope: "local", action: "load", address: ""}]);
        draftControl(window, "Done").click();
        tryVerify(() => !findChild(window, "emailDraftBody"));
        compare(mail.drafts[0].to, row);
        compare(mail.drafts[0].bcc, "Alix <alix@example.test>");
        compare(mail.recipientHistory, {});
    }

    function test_recentRecipientsMouseAndStaleScope() {
        const window = draftWindow();
        const mail = window.mail;
        mail.recent = {local: ["Avery <avery@example.test>", "Ada <ada@example.test>"]};
        compose(window);
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        tryCompare(input, "activeFocus", true);
        keyClick(Qt.Key_A);
        tryCompare(to, "suggestionsOpen", true);
        const menu = draftControl(window, "ToSuggestions");
        tryCompare(menu, "opened", true);
        tryVerify(() => !!menu.contentItem.itemAtIndex(1));
        const choice = menu.contentItem.itemAtIndex(1);
        window.update();
        verify(waitForRendering(choice));
        mouseClick(choice);
        tryCompare(to, "text", "Ada <ada@example.test>");
        compare(to.chipCount, 1);
        input.forceActiveFocus();
        keyClick(Qt.Key_A);
        tryCompare(to, "suggestionsOpen", true);
        keyClick(Qt.Key_Down);
        draftControl(window, "Body").forceActiveFocus();
        tryCompare(to, "suggestionsOpen", false);
        compare(to.chipCount, 1);
        compare(input.text, "a");
        input.forceActiveFocus();
        keyClick(Qt.Key_V);
        tryCompare(to, "suggestionsOpen", true);
        mail.recipientHistory = {scope: "other", enabled: true, recipients: ["avery@other.test"]};
        tryCompare(to, "suggestionsOpen", false);
        compare(to.text, "Ada <ada@example.test>, av");
        compare(mail.historyRequests.length, 1);
    }

    function test_mailboxOptionsConfirmAndPersist() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncEligible: true}),
            {profileId: "two", accountName: "Studio", draftScope: "work", syncEligible: true}];
        const preferences = window.view.preferencesEditor;
        preferences.showPreferences();
        tryCompare(preferences, "opened", true);
        const manage = findChild(preferences.contentItem, "emailMailboxOptions");
        manage.click();
        const dialog = findChild(window, "emailMailboxOptionsDialog");
        tryCompare(dialog, "opened", true);
        const control = name => findChild(dialog, "emailMailbox" + name);
        const save = control("Save");
        verify(!save.enabled);
        control("Account").activated(1);
        compare(mail.mailboxOptions.scope, "work");
        findChild(dialog.contentItem, "emailMailboxColor-companion").click();
        control("Alias").text = "  Project  ";
        control("Muted").click();
        verify(!control("Account").enabled);
        control("Folder").activated(1);
        compare(control("Alias").text, "Proofs");
        verify(control("Muted").checked);
        control("Folder").activated(0);
        compare(control("Alias").text, "Project");
        control("Quiet").click();
        control("QuietStart").text = "26:00";
        verify(!save.enabled);
        control("QuietStart").text = "21:30";
        control("QuietEnd").text = "21:30";
        verify(!save.enabled);
        control("QuietEnd").text = "06:00";
        control("Limit").activated(0);
        verify(save.enabled);
        save.click();
        const confirm = control("Confirm");
        tryCompare(confirm, "opened", true);
        findChild(confirm, "emailMailboxConfirmCancel").click();
        tryCompare(confirm, "opened", false);
        compare(mail.optionSaves.length, 0);
        control("ClearCache").click();
        save.click();
        tryCompare(confirm, "opened", true);
        findChild(confirm, "emailMailboxConfirmAction").click();
        tryCompare(dialog, "opened", false);
        compare(mail.optionSaves, [{scope: "work", revision: 3, values: {
            colorSlot: "companion", cacheLimit: 16, clearCache: true, quietStart: 1290, quietEnd: 360,
            folders: [{folderId: "one", alias: "Project", muted: true}]}}]);
        compare(mail.mailboxOptions, {});
    }

    function test_recentRecipientPreferences() {
        const window = draftWindow({width: 480, height: 540});
        const mail = window.mail;
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncEligible: true}),
            {profileId: "two", accountName: "Studio", draftScope: "work", syncEligible: true}];
        mail.recent = {local: ["Avery <avery@example.test>", "Blair <blair@example.test>"],
            work: ["Avery <avery@example.test>"]};
        const preferences = window.view.preferencesEditor;
        preferences.showPreferences();
        tryCompare(preferences, "opened", true);
        const manage = findChild(preferences.contentItem, "emailRecipientManage");
        verify(manage.enabled);
        manage.click();
        const dialog = findChild(window, "emailRecipientPreferences");
        tryCompare(dialog, "opened", true);
        const control = name => findChild(dialog, "emailRecipient" + name);
        const list = control("List");
        tryCompare(list, "count", 2);
        control("Filter").text = "AvErY";
        tryCompare(list, "count", 1);
        list.forceActiveFocus();
        keyClick(Qt.Key_Delete);
        tryCompare(list, "count", 0);
        compare(mail.historyRequests[1], {scope: "local", action: "forget", address: "avery@example.test"});
        control("Filter").text = "";
        tryCompare(list, "count", 1);
        control("Enabled").click();
        tryCompare(list, "count", 0);
        verify(!mail.recipientHistory.enabled);
        control("Enabled").click();
        tryCompare(list, "count", 1);
        mail.failHistory = true;
        control("Account").activated(1);
        tryCompare(control("Retry"), "visible", true);
        compare(list.count, 0);
        mail.failHistory = false;
        control("Retry").click();
        tryCompare(list, "count", 1);
        compare(dialog.matches[0].address, "avery@example.test");
        control("Clear").click();
        const confirm = control("ClearDialog");
        tryCompare(confirm, "opened", true);
        control("CancelClear").click();
        tryCompare(confirm, "visible", false);
        compare(list.count, 1);
        control("Clear").click();
        tryCompare(confirm, "opened", true);
        control("ConfirmClear").click();
        tryCompare(list, "count", 0);
        compare(mail.recent.local, ["Blair <blair@example.test>"]);
        compare(mail.recent.work, []);
        control("Account").activated(0);
        tryCompare(list, "count", 1);
        mail.profiles = [mail.profiles[1]];
        tryCompare(list, "count", 0);
        verify(!control("Clear").enabled);
        control("Done").click();
        tryCompare(dialog, "visible", false);
        compare(mail.recipientHistory, {});
    }

    function test_recipientPasteAndReviewAcrossFields() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const input = draftControl(window, "ToInput");
        const to = draftControl(window, "To");
        const first = '"Stone, Alex" <alex@example.test>';
        input.insert(0, first + "; taylor@example.test\r\nunfinished@");
        compare(to.chipCount, 2);
        compare(input.text, "unfinished@");
        compare(to.text, first + ", taylor@example.test, unfinished@");
        mouseClick(draftControl(window, "Copies"));
        const cc = draftControl(window, "Cc");
        cc.text = "Other <ALEX@example.test>, different+label@example.test";
        const bcc = draftControl(window, "Bcc");
        bcc.text = "taylor@example.test";
        const review = findChild(window, "emailRecipientReview");
        tryCompare(review, "visible", true);
        verify(!!cc.warnings[0]);
        verify(!cc.warnings[1]);
        verify(!!bcc.warnings[0]);
        verify(!!to.warnings[2]);
        verify(!review.text.includes("@"));
        // Hidden copy fields must still participate in duplicate checks.
        input.insert(input.length, "example.test");
        draftControl(window, "Body").forceActiveFocus();
        compare(to.chipCount, 3);
        mouseClick(draftControl(window, "Copies"));
        verify(!cc.visible);
        mouseClick(review);
        tryCompare(cc, "visible", true);
        tryVerify(() => !!findChild(window.contentItem, "emailDraftCcChip-0")?.activeFocus);
        keyClick(Qt.Key_Delete);
        compare(cc.text, "different+label@example.test");
        verify(!!bcc.warnings[0]);
        mouseClick(review);
        tryVerify(() => !!findChild(window.contentItem, "emailDraftBccChip-0")?.activeFocus);
        keyClick(Qt.Key_Backspace);
        compare(bcc.text, "");
        tryCompare(review, "visible", false);
        compare(to.text, first + ", taylor@example.test, unfinished@example.test");
    }

    function test_recipientEditingDuringAutosave() {
        const window = draftWindow();
        compose(window);
        const mail = window.mail;
        mail.delaySave = true;
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        const original = "one@example.test; Two <two@example.test>; three@";
        to.text = original;
        const chip = i => findChild(window.contentItem, "emailDraftToChip-" + i);
        chip(1).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(to, "editing", true);
        compare(input.selectedText, "Two <two@example.test>");
        input.text = "revised@";
        compare(to.text, "one@example.test, revised@, three@");
        tryVerify(() => mail.writes.length === 1);
        compare(mail.writes[0].values.to, to.text);
        keyClick(Qt.Key_Escape);
        tryCompare(to, "editing", false);
        compare(to.text, original);
        compare(input.text, "three@");
        tryVerify(() => !!chip(1)?.activeFocus);
        keyClick(Qt.Key_F2);
        input.text = "replacement@example.test";
        keyClick(Qt.Key_Return);
        tryCompare(to, "editing", false);
        compare(to.chipCount, 2);
        compare(to.text, "one@example.test, replacement@example.test, three@");
        verify(!window.view.requestClose());
        mail.acknowledge();
        compare(mail.writes.length, 2);
        compare(mail.writes[1].values.to, to.text);
        mail.acknowledge();
        compare(window.closeRequestCount, 1);
    }

    function test_recipientPagingRemovalAndLimits() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        const chip = i => findChild(window.contentItem, "emailDraftToChip-" + i);
        const list = Array.from({length: 100}, (_, i) => "writer" + i + "@example.test");
        input.insert(0, list.join("\n"));
        compare(to.chipCount, 100);
        compare(input.text, "");
        input.forceActiveFocus();
        keyClick(Qt.Key_Backspace);
        tryVerify(() => !!chip(99)?.activeFocus);
        compare(to.chipCount, 100);
        keyClick(Qt.Key_Home);
        tryVerify(() => !!chip(0)?.activeFocus);
        keyClick(Qt.Key_Right);
        tryVerify(() => !!chip(1)?.activeFocus);
        keyClick(Qt.Key_Delete);
        tryVerify(() => !!chip(1)?.activeFocus);
        compare(to.chipCount, 99);
        compare(to.chips[1].raw, list[2]);
        keyClick(Qt.Key_End);
        tryCompare(input, "activeFocus", true);
        const before = to.text;
        input.insert(0, "z".repeat(4096));
        verify(!!to.entryError);
        compare(to.text, before);
        compare(input.text, "");
        input.insert(0, "bad\u0007entry");
        verify(!!to.entryError);
        compare(to.text, before);
        compare(input.text, "");
        input.insert(0, "last@");
        verify(!to.entryError);
        compare(to.text, before + ", last@");
    }

    function test_recipientKeyboardCommitAndIncompleteRecovery() {
        const window = draftWindow();
        compose(window);
        const input = draftControl(window, "ToInput");
        const to = draftControl(window, "To");
        tryCompare(input, "activeFocus", true);
        const first = '"Ellis, Mara" <mara@example.test>';
        for (const c of first)
            input.insert(input.length, c);
        compare(to.chipCount, 0);
        keyClick(Qt.Key_Comma);
        compare(to.chipCount, 1);
        compare(input.text, "");
        for (const c of "theo@example.test")
            input.insert(input.length, c);
        keyClick(Qt.Key_Return);
        compare(to.chipCount, 2);
        input.insert(0, "bad address;");
        compare(to.chipCount, 3);
        verify(!to.chips[2].valid);
        input.insert(0, "sam@");
        mouseClick(draftControl(window, "Done"));
        const list = draftControl(window, "List");
        tryCompare(list, "count", 1);
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryVerify(() => findChild(window, "emailDraftToInput") !== null);
        const reopened = draftControl(window, "To");
        compare(reopened.chipCount, 3);
        compare(reopened.chips[0].label, "Ellis, Mara");
        compare(draftControl(window, "ToInput").text, "sam@");
        compare(reopened.text, first + ", theo@example.test, bad address, sam@");
        verify(findChild(window, "emailRecipientReview").visible);
    }

    function test_recipientReplacementAndPause() {
        const window = draftWindow();
        compose(window);
        const to = draftControl(window, "To");
        const input = draftControl(window, "ToInput");
        to.text = "original@example.test, other@example.test, guest@";
        const first = findChild(window.contentItem, "emailDraftToChip-0");
        window.update();
        verify(waitForRendering(first));
        mouseClick(first);
        tryCompare(to, "editing", true);
        input.text = "a@example.test\r\nb@example.test";
        keyClick(Qt.Key_Return);
        compare(to.chipCount, 3);
        compare(to.text, "a@example.test, b@example.test, other@example.test, guest@");
        compare(input.text, "guest@");
        window.mail.profiles = [];
        tryCompare(input, "readOnly", true);
        const saved = to.text;
        keyClick(Qt.Key_Backspace);
        compare(to.text, saved);
        verify(!findChild(window.contentItem, "emailDraftToRemove-0").enabled);
    }

    function test_attachmentOnlyDraftPreviewAndRemovalDuringSave() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const mail = window.mail;
        mail.delaySave = true;
        const files = mail.attachmentStore;
        files.items = [{id: "one", name: "first.txt", size: 32}, {id: "two", name: "second.txt", size: 14}];
        files.edited();
        tryVerify(() => mail.writes.length === 1);
        verify(mail.writes[0].values.includeAttachments);
        const previous = findChild(window, "emailPreviousAttachment");
        tryCompare(previous, "enabled", true);
        mouseClick(previous);
        tryCompare(previous, "enabled", false);
        const preview = findChild(window.contentItem, "emailAttachmentPreview-0");
        verify(preview !== null);
        window.update();
        verify(waitForRendering(preview));
        mouseClick(preview);
        const dialog = findChild(window, "emailAttachmentDialog");
        tryCompare(dialog, "opened", true);
        const content = findChild(window, "emailAttachmentText");
        compare(content.textFormat, TextEdit.PlainText);
        compare(content.text, "<b>literal</b>");
        verify(content.readOnly);
        dialog.close();
        tryCompare(dialog, "visible", false);
        mouseClick(findChild(window.contentItem, "emailAttachmentRemove-0"));
        compare(files.items.length, 1);
        compare(files.items[0].id, "two");
        verify(!window.view.requestClose());
        mail.acknowledge();
        compare(mail.writes.length, 2);
        verify(mail.writes[1].values.includeAttachments);
        verify(!mail.writes[1].values.interrupted);
        mail.acknowledge();
        compare(window.closeRequestCount, 1);
        compare(files.items.length, 0);
    }

    function test_attachmentKeyboardNavigation() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const files = window.mail.attachmentStore;
        files.items = [{id: "pdf", name: "guide.pdf", size: 32}, {id: "two", name: "notes.txt", size: 14}];
        const entry = i => findChild(window.contentItem, "emailAttachmentPreview-" + i);
        entry(0).forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        tryVerify(() => !!entry(1)?.activeFocus);
        keyClick(Qt.Key_Home);
        tryVerify(() => !!entry(0)?.activeFocus);
        keyClick(Qt.Key_Return);
        const dialog = findChild(window, "emailAttachmentDialog");
        tryCompare(dialog, "opened", true);
        const save = findChild(window, "emailAttachmentSaveAs");
        tryCompare(save, "activeFocus", true);
        compare(dialog.page, 0);
        keyClick(Qt.Key_PageDown);
        compare(dialog.page, 1);
        keyClick(Qt.Key_End);
        compare(dialog.page, 2);
        verify(!findChild(window, "emailAttachmentNextPage").enabled);
        keyClick(Qt.Key_Left);
        compare(dialog.page, 1);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !!entry(0)?.activeFocus);
        keyClick(Qt.Key_Delete);
        compare(files.items.length, 1);
        tryVerify(() => !!entry(0)?.activeFocus);
        keyClick(Qt.Key_Delete);
        tryCompare(findChild(window, "emailAttachFiles"), "activeFocus", true);
        compare(files.items.length, 0);
    }

    function test_attachmentWarningDraft() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const files = window.mail.attachmentStore;
        files.items = [{id: "one", name: "notes.txt", size: 32},
            {id: "two", name: "update.sh", size: 81, warning: "This script could run commands."}];
        findChild(window.contentItem, "emailAttachmentPreview-0").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Right);
        tryVerify(() => !!findChild(window.contentItem, "emailAttachmentPreview-1")?.activeFocus);
        keyClick(Qt.Key_Return);
        const viewer = findChild(window, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        compare(findChild(viewer, "emailAttachmentWarning").text, files.items[1].warning);
        keyClick(Qt.Key_Escape);
        tryCompare(viewer, "visible", false);
        keyClick(Qt.Key_S, Qt.ControlModifier | Qt.ShiftModifier);
        const review = findChild(window, "emailAttachmentWarnings");
        tryCompare(review, "opened", true);
        compare(review.warnings.length, 1);
        compare(review.warnings[0].id, "two");
        verify(!findChild(window, "emailAttachmentSaveFolder").visible);
        keyClick(Qt.Key_Escape);
        tryCompare(review, "visible", false);
        verify(!files.exporting);
    }

    function test_attachmentSavePickers() {
        const window = draftWindow();
        compose(window);
        const files = window.mail.attachmentStore;
        files.items = [{id: "one", name: "notes.txt", size: 32}];
        const file = findChild(window, "emailAttachmentSaveFile");
        const folder = findChild(window, "emailAttachmentSaveFolder");
        const conflict = findChild(window, "emailAttachmentConflict");
        findChild(window.contentItem, "emailAttachmentPreview-0").forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        const dialog = findChild(window, "emailAttachmentDialog");
        tryCompare(dialog, "opened", true);
        keyClick(Qt.Key_S, Qt.ControlModifier);
        tryCompare(file, "visible", true);
        tryCompare(file, "selectedFile", Qt.resolvedUrl("tst_email.qml"));
        file.accept();
        // The offscreen platform has no window manager to reactivate the editor.
        window.requestActivate();
        tryCompare(file, "visible", false);
        tryCompare(conflict, "opened", true);
        tryCompare(findChild(window, "emailAttachmentCancel"), "activeFocus", true);
        compare(files.selectedId, "one");
        keyClick(Qt.Key_Escape);
        tryCompare(conflict, "visible", false);
        verify(dialog.opened);
        tryCompare(findChild(window, "emailAttachmentSaveAs"), "activeFocus", true);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        folder.currentFolder = Qt.resolvedUrl(".");
        keyClick(Qt.Key_S, Qt.ControlModifier | Qt.ShiftModifier);
        tryCompare(folder, "visible", true);
        folder.accept();
        window.requestActivate();
        tryCompare(folder, "visible", false);
        tryCompare(conflict, "opened", true);
        tryCompare(findChild(window, "emailAttachmentCancel"), "activeFocus", true);
        compare(conflict.names.length, 2);
        keyClick(Qt.Key_Escape);
        tryCompare(conflict, "visible", false);
        compare(window.mail.writes.length, 0);
    }

    function test_attachmentOverwriteChoices() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        const files = window.mail.attachmentStore;
        files.items = [{id: "one", name: "notes.txt", size: 32}];
        const conflict = findChild(window, "emailAttachmentConflict");
        const cancel = findChild(window, "emailAttachmentCancel");
        const replace = findChild(window, "emailAttachmentReplace");
        const keep = findChild(window, "emailAttachmentKeep");
        files.saveAll("");
        tryCompare(conflict, "opened", true);
        verify(cancel.activeFocus);
        verify(!draftControl(window, "Done").enabled);
        verify(!window.view.requestClose());
        keyClick(Qt.Key_Escape);
        tryCompare(files, "exporting", false);
        compare(files.choice, "");
        tryCompare(findChild(window, "emailAttachmentSaveAll"), "activeFocus", true);
        files.exporting = true;
        files.confirmExport(["link", "<b>name</b>"], false);
        tryCompare(conflict, "opened", true);
        verify(!replace.visible);
        keep.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryCompare(files, "choice", "keep");
        files.saveAll("");
        tryCompare(conflict, "opened", true);
        verify(replace.visible);
        replace.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryCompare(files, "choice", "replace");
        files.saveAll("");
        window.mail.profiles = [];
        tryCompare(conflict, "visible", false);
        verify(!files.exporting);
        compare(files.choice, "");
        compare(window.mail.writes.length, 0);
    }

    function test_importBlocksClosingAndStopsOnPause() {
        const window = draftWindow();
        compose(window);
        const files = window.mail.attachmentStore;
        files.importing = true;
        verify(!draftControl(window, "Done").enabled);
        verify(!draftControl(window, "Discard").enabled);
        verify(!window.view.requestClose());
        window.mail.profiles = [];
        tryCompare(files, "importing", false);
        verify(!findChild(window, "emailAttachFiles").enabled);
        compare(window.mail.writes.length, 0);
    }

    function test_closeQueuesFinalTextBehindAutosave() {
        const window = draftWindow();
        compose(window);
        const mail = window.mail;
        mail.delaySave = true;
        const body = draftControl(window, "Body");
        body.text = "Earlier";
        tryVerify(() => mail.writes.length === 1);
        body.text = "Last edit";
        verify(!window.view.requestClose());
        compare(window.closeRequestCount, 0);
        mail.acknowledge();
        compare(mail.writes.length, 2);
        compare(mail.writes[1].values.plainBody, "Last edit");
        compare(mail.writes[1].values.revision, "1");
        verify(!mail.writes[1].values.interrupted);
        compare(window.closeRequestCount, 0);
        mail.acknowledge();
        compare(window.closeRequestCount, 1);
    }

    function test_pauseOrReplacementNeverRedirectsEdits() {
        const window = draftWindow();
        compose(window);
        const mail = window.mail;
        const body = draftControl(window, "Body");
        body.text = "Personal";
        const original = mail.profiles;
        mail.profiles = [];
        tryCompare(body, "readOnly", true);
        mail.profiles = [{profileId: "one", accountName: "Other", draftScope: "different"}];
        wait(720);
        compare(mail.writes.length, 0);
        verify(!window.view.requestClose());
        compare(window.closeRequestCount, 0);
        verify(body.visible && body.readOnly);
        compare(body.text, "Personal");
        mail.profiles = original;
        tryCompare(body, "readOnly", false);
        tryCompare(window.view, "unsavedChanges", false);
        compare(mail.writes[0].scope, "local");
    }

    function test_failedSaveAndConflictKeepLocalEdits() {
        const window = draftWindow();
        compose(window);
        const mail = window.mail;
        mail.delaySave = true;
        const body = draftControl(window, "Body");
        body.text = "Save me";
        mouseClick(draftControl(window, "Done"));
        compare(mail.writes.length, 1);
        mail.draftFinished("save", "local", {}, "Storage is full");
        verify(!body.readOnly);
        compare(window.closeRequestCount, 0);
        verify(window.view.unsavedChanges);
        mouseClick(draftControl(window, "Done"));
        mail.draftFinished("save", "local", {conflict: true}, "Conflict");
        verify(!window.view.requestClose());
        compare(body.text, "Save me");
        mail.delaySave = false;
        mouseClick(draftControl(window, "Done"));
        compare(mail.drafts.length, 1);
        compare(mail.drafts[0].plainBody, "Save me");
        verify(mail.drafts[0].draftId !== mail.writes[0].values.draftId);
    }

    function test_uncertainFirstSaveDoesNotPromiseDeletion() {
        const window = draftWindow();
        compose(window);
        window.mail.delaySave = true;
        draftControl(window, "Body").text = "Unconfirmed";
        keyClick(Qt.Key_S, Qt.ControlModifier);
        compare(window.mail.writes.length, 1);
        window.mail.draftFinished("save", "local", {}, "No acknowledgement");
        const leave = draftControl(window, "Discard");
        compare(leave.text, "Leave editor");
        mouseClick(leave);
        const dialog = draftControl(window, "Confirm");
        tryCompare(dialog, "opened", true);
        verify(dialog.localOnly);
        waitForRendering(dialog.standardButton(Dialog.Discard));
        mouseClick(dialog.standardButton(Dialog.Discard));
        tryCompare(findChild(window, "emailCompose"), "visible", true);
        compare(window.mail.writes.length, 1);
    }

    function test_cancelDiscardResumesAutosave() {
        const window = draftWindow();
        compose(window);
        draftControl(window, "Subject").text = "Keep";
        mouseClick(draftControl(window, "Discard"));
        const dialog = draftControl(window, "Confirm");
        tryCompare(dialog, "opened", true);
        wait(700);
        compare(window.mail.writes.length, 0);
        waitForRendering(dialog.standardButton(Dialog.Cancel));
        mouseClick(dialog.standardButton(Dialog.Cancel));
        tryCompare(window.view, "unsavedChanges", false);
        compare(window.mail.writes.length, 1);
        compare(window.mail.drafts[0].subject, "Keep");
    }

    function test_emptyDraftAndMinimumWindow() {
        const window = draftWindow({width: 480, height: 480});
        compose(window);
        mouseClick(draftControl(window, "Copies"));
        waitForRendering(window.view);
        for (const name of ["To", "Cc", "Bcc", "Subject", "Body", "Discard", "Done"]) {
            const field = draftControl(window, name);
            verify(field.visible, name);
            const p = field.mapToItem(window.view, 0, 0);
            verify(p.y >= 0 && p.y + field.height <= 480.5 && p.x >= 0 && p.x + field.width <= 480.5, name);
        }
        mouseClick(draftControl(window, "Done"));
        compare(window.mail.writes.length, 0);
        compare(window.mail.drafts.length, 0);
        tryCompare(findChild(window, "emailCompose"), "visible", true);
    }

    function test_emptyStateNeedsExplicitAccountActivation() {
        const window = openWindow({}, false);
        compare(window.view.profiles.length, 0);
        compare(window.view.selectedProfileId, "");
        const banner = findChild(window, "emailFoundationBanner");
        verify(banner !== null);
        let bottom = 0;
        for (const objectName of ["emailFoundationIcon", "emailStateHeading", "emailFoundationCopy",
                                  "emailFoundationOpenAccounts"]) {
            const child = findChild(window, objectName);
            verify(child !== null);
            const position = child.mapToItem(banner, 0, 0);
            verify(position.x >= -0.5, objectName + " starts before the banner");
            verify(position.y >= -0.5, objectName + " starts above the banner");
            verify(position.x + child.width <= banner.width + 0.5,
                   objectName + " extends past the banner width");
            verify(position.y + child.height <= banner.height + 0.5,
                   objectName + " extends past the banner height");
            verify(position.y >= bottom - 0.5, objectName + " overlaps the previous control");
            bottom = position.y + child.height;
            verify(Math.abs(position.x + child.width / 2 - banner.width / 2) <= 1,
                   objectName + " is not centered in the setup panel");
        }
        const openAccounts = findChild(window, "emailFoundationOpenAccounts");
        verify(openAccounts !== null);
        mouseClick(openAccounts);
        compare(window.mail.accountsOpenCount, 1);
    }

    function managementWindow(properties = {}) {
        const window = openWindow(properties, false);
        const mail = window.mail;
        mail.profiles = [{profileId: "all", unified: true, accountName: "All Inboxes", syncEligible: true}]
            .concat(sampleProfiles().map(row => Object.assign({}, row, {syncEligible: true, draftScope: row.profileId})));
        mail.folders = [{profileId: "all", folderId: "all", name: "All Inboxes", role: "inbox"}].concat(sampleFolders());
        mail.messages = sampleMessages().slice(0, 2).map((row, i) => Object.assign({}, row, {
            profileId: "all", folderId: "all", accountName: mail.profiles[i + 1].accountName, metadataOnly: true
        }));
        window.view.selectFolder("all", "all");
        tryCompare(window.view, "selectedFolderId", "all");
        waitForRendering(window.view);
        return window;
    }

    function snoozeWindow(snoozed, compact = false) {
        const window = openWindow({width: compact ? 480 : 1160, height: compact ? 480 : 820}, false);
        const mail = window.mail;
        const profiles = [
            {profileId: "unified-inbox", role: "inbox", accountName: "All Inboxes", unified: true, syncEligible: true},
            {profileId: "unified-snoozed", role: "snoozed", accountName: "Snoozed", unified: true, syncEligible: false}
        ];
        mail.profiles = profiles.concat(sampleProfiles().map(row =>
            Object.assign({}, row, {syncEligible: true, draftScope: row.profileId})));
        mail.folders = profiles.map(row => Object.assign({}, row, {folderId: row.profileId, name: row.accountName}));
        const id = profiles[snoozed ? 1 : 0].profileId;
        mail.messages = sampleMessages().slice(0, 2).map((row, index) => Object.assign({}, row, {
            profileId: id, folderId: id, accountName: mail.profiles[index + 2].accountName, metadataOnly: true,
            canSnooze: true, snoozedUntilUtcMs: snoozed ? Date.UTC(2027, 2, 12, 14, 30) : 0
        }));
        tryCompare(window.view, "selectedFolderId", "unified-inbox");
        const sidebar = findChild(window, compact ? "emailCompactSidebar" : "emailWideSidebar");
        tryVerify(() => !!findChild(sidebar, "emailProfile-" + id));
        findChild(sidebar, "emailProfile-" + id).click();
        tryCompare(window.view, "selectedFolderId", id);
        const list = findChild(window, "emailMessageList");
        tryVerify(() => !!findChild(list, "emailSnooze-0")?.enabled);
        return window;
    }

    function test_snoozeInbox() {
        const window = snoozeWindow(false, true);
        const mail = window.mail;
        const list = findChild(window, "emailMessageList");
        const button = findChild(list, "emailSnooze-0");
        mouseClick(button);
        const dialog = findChild(window, "emailSnoozeDialog");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailSnoozeSubject").text, "Design notes");
        compare(findChild(dialog, "emailSnoozeSubject").textFormat, Text.PlainText);
        verify(findChild(dialog, "emailSnoozeHint").text.includes("count"));
        const confirm = findChild(dialog, "emailSnoozeConfirm");
        const day = findChild(dialog, "emailScheduleDate");
        day.text = "2027-02-29";
        verify(!confirm.enabled);
        day.text = "2027-03-12";
        findChild(dialog, "emailScheduleZoneSearch").text = "tokyo";
        verify(!confirm.enabled);
        findChild(dialog, "emailScheduleZone").activated(0);
        verify(confirm.enabled);
        waitForRendering(confirm);
        const position = confirm.mapToItem(window.contentItem, 0, 0);
        verify(position.y >= 0 && position.y + confirm.height <= window.height);
        mouseClick(confirm);
        dialog.submit(false);
        verify(!window.view.requestClose());
        compare(mail.snoozes, [["message-1", Date.UTC(2027, 2, 12, 0, 30)]]);
        mail.finishSnooze();
        tryCompare(dialog, "visible", false);
        compare(mail.moveRequests.length, 0);
        compare(mail.syncRequests.length, 0);
        compare(mail.writes.length, 0);
    }

    function test_snoozeReschedule() {
        const window = snoozeWindow(true);
        const mail = window.mail;
        const list = findChild(window, "emailMessageList");
        compare(findChild(window, "emailRefresh").text, "Reload");
        verify(!findChild(window, "emailSelectMessages").visible);
        verify(findChild(list, "emailSnoozeUntil-0").text.includes("Returns"));
        const reschedule = findChild(list, "emailSnooze-0");
        compare(reschedule.text, "Reschedule…");
        reschedule.click();
        const dialog = findChild(window, "emailSnoozeDialog");
        tryCompare(dialog, "opened", true);
        const confirm = findChild(dialog, "emailSnoozeConfirm");
        verify(!confirm.enabled);
        verify(findChild(dialog, "emailScheduleSummary").text.includes("new return time"));
        findChild(dialog, "emailScheduleTime").text = "10:30";
        tryCompare(confirm, "enabled", true);
        confirm.click();
        compare(mail.snoozes, [["message-1", Date.UTC(2027, 2, 12, 15, 30)]]);
        mail.finishSnooze("Check the current snooze time.");
        tryCompare(findChild(dialog, "emailSnoozeError"), "visible", true);
        verify(dialog.opened);
        confirm.click();
        mail.finishSnooze();
        tryCompare(dialog, "visible", false);
        compare(mail.snoozes.length, 2);
        compare(mail.moveRequests.length, 0);
    }

    function test_snoozeEarlyReturn() {
        const window = snoozeWindow(true, true);
        const mail = window.mail;
        const list = findChild(window, "emailMessageList");
        const action = findChild(list, "emailReturnNow-0");
        action.click();
        compare(mail.snoozes, [["message-1", 0]]);
        verify(!action.enabled);
        mail.finishSnooze("Not saved");
        const dialog = findChild(window, "emailSnoozeDialog");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailSnoozeError").text, "Not saved");
        findChild(dialog, "emailSnoozeReturn").click();
        mail.finishSnooze();
        tryCompare(dialog, "visible", false);
        compare(mail.snoozes, [["message-1", 0], ["message-1", 0]]);
        compare(mail.syncRequests.length, 0);
        compare(mail.moveRequests.length, 0);
    }

    function test_snoozeStaleKeyboard() {
        const window = snoozeWindow(true);
        const mail = window.mail;
        const list = findChild(window, "emailMessageList");
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_S, Qt.ControlModifier | Qt.AltModifier);
        const dialog = findChild(window, "emailSnoozeDialog");
        tryCompare(dialog, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        findChild(list, "emailSnooze-0").click();
        tryCompare(dialog, "opened", true);
        // A timer or account refresh removed this entry while it was being edited.
        mail.messages = mail.messages.slice(1);
        tryCompare(dialog, "visible", false);
        dialog.submit(true);
        compare(mail.snoozes.length, 0);
    }

    function test_snoozeReader() {
        const window = snoozeWindow(false);
        const mail = window.mail;
        window.view.selectMessage("message-1");
        const reader = findChild(window, "emailWideReader");
        const snooze = findChild(reader, "emailSnoozeMessage");
        tryVerify(() => snooze.visible && !snooze.enabled);
        mail.reading = {messageId: "message-1", state: "loaded", sourceScope: "profile-1", replyReady: true};
        tryCompare(snooze, "enabled", true);
        snooze.click();
        const dialog = findChild(window, "emailSnoozeDialog");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailSnoozeConfirm").click();
        mail.finishSnooze();
        tryCompare(dialog, "visible", false);
        tryCompare(window.view, "selectedMessageId", "");
        compare(mail.snoozes.length, 1);
    }

    function openOrganization(window, button) {
        verify(button.visible && button.enabled);
        button.click();
        const dialog = findChild(window, "emailOrganization");
        tryCompare(dialog, "opened", true);
        const options = findChild(dialog, "emailOrganizationOptions");
        tryVerify(() => !!options.itemAtIndex(0));
        return options;
    }

    function test_readerOrganization_data() {
        return [{tag: "wide", width: 900}, {tag: "compact", width: 480}, {tag: "dialog", width: 1160}];
    }

    function test_readerOrganization(data) {
        const window = managementWindow({width: data.width, height: 480});
        const mail = window.mail;
        if (data.tag === "dialog")
            window.preferences.readingPane = "hidden";
        window.view.selectMessage("message-1");
        const panel = findChild(window, data.tag === "dialog" ? "emailDialogReader"
            : window.view.compact ? "emailCompactReader" : "emailWideReader");
        const button = findChild(panel, "emailOrganizeMessage");
        tryVerify(() => button.visible && !button.enabled);
        mail.reading = {messageId: "message-1", state: "loaded", replyReady: true, sourceScope: "profile-1"};
        tryVerify(() => button.enabled);
        const options = openOrganization(window, button);
        compare(options.count, 3);
        const dialog = findChild(window, "emailOrganization");
        tryVerify(() => !!options.itemAtIndex(1));
        options.itemAtIndex(1).click();
        const search = findChild(dialog, "emailDestinationSearch");
        tryVerify(() => search.visible && search.activeFocus);
        search.text = "missing";
        tryCompare(options, "count", 0);
        search.text = "woRK";
        tryCompare(options, "count", 1);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "opened", false);
        compare(mail.moveRequests.length, 1);
        compare(mail.moveRequests[0].ids, ["message-1"]);
        compare(mail.moveRequests[0].action, "move");
        compare(mail.moveRequests[0].destination, "work");
        verify(!window.view.requestClose());
        window.view.selectFolder("profile-2", "inbox-2");
        compare(window.view.selectedFolderId, "all");
        mail.finishMove();
        tryCompare(window.view, "selectedMessageId", "");
        if (window.view.compact)
            compare(window.view.compactPage, 1);
        window.view.selectFolder("profile-2", "inbox-2");
        const undo = findChild(window, "emailUndoOrganization");
        tryVerify(() => undo.visible && undo.enabled);
        undo.click();
        compare(mail.moveRequests[1].action, "undo");
        verify(!undo.enabled || !undo.visible);
        mail.finishMove();
        tryVerify(() => !undo.visible);
        compare(mail.messages.length, 2);
    }

    function test_bulkOrganizationKeepsOnlyFailedRows() {
        const window = managementWindow({width: 480, height: 480});
        const mail = window.mail;
        const panel = findChild(window, "emailCompactMessages");
        panel.selectPage();
        const options = openOrganization(window, findChild(panel, "emailOrganizeSelection"));
        compare(options.count, 2);
        compare(options.itemAtIndex(0).text, "Archive");
        tryVerify(() => !!options.itemAtIndex(1));
        compare(options.itemAtIndex(1).text, "Move to Trash");
        options.itemAtIndex(1).click();
        compare(mail.moveRequests[0].ids, ["message-1", "message-2"]);
        compare(mail.moveRequests[0].action, "trash");
        verify(!findChild(panel, "emailSelectMessages").enabled);
        const outbox = findChild(window, "emailOutbox");
        outbox.remember(mail.profiles[1], "Check the Outbox and Sent.");
        mail.finishMove(["message-2"], "Check mailbox permissions.", true);
        tryCompare(panel, "selecting", true);
        compare(panel.selection, ["message-2"]);
        const retry = findChild(window, "emailRetryOrganization");
        tryVerify(() => retry.visible && retry.enabled);
        verify(findChild(window, "emailMailboxNotice").text.includes("permissions"));
        const banner = findChild(window, "emailSubmissionNotice");
        verify(banner.visible && banner.text.includes("Outbox"));
        tryVerify(() => banner.mapToItem(retry, 0, banner.height).y < 0);
        retry.click();
        compare(mail.moveRequests[1].action, "trash");
        compare(mail.moveRequests[1].ids, ["message-2"]);
        mail.finishMove();
        verify(!panel.selecting && !retry.visible);
        compare(mail.messages.length, 0);
        const undo = findChild(window, "emailUndoOrganization");
        tryVerify(() => undo.visible && undo.enabled);
        tryVerify(() => banner.visible && banner.mapToItem(undo, 0, banner.height).y < 0);
        undo.click();
        mail.finishMove(["message-2"], "Check access.", true);
        verify(undo.visible && undo.enabled);
        undo.click();
        mail.finishMove();
        compare(mail.messages[0].messageId, "message-2");
        verify(!undo.visible);
    }

    function chooseJunk(options) {
        const index = options.model.findIndex(row => row.action === "junk");
        verify(index >= 0);
        tryVerify(() => !!options.itemAtIndex(index));
        options.itemAtIndex(index).click();
    }

    function test_junkReviewBulkAndRetry() {
        const window = managementWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.classification = {"message-1": "gmail", "message-2": "microsoft"};
        const panel = findChild(window, "emailCompactMessages");
        panel.selectPage();
        const button = findChild(panel, "emailOrganizeSelection");
        const options = openOrganization(window, button);
        const dialog = findChild(window, "emailOrganization");
        const confirm = findChild(dialog, "emailJunkConfirm");
        const disclosure = findChild(dialog, "emailJunkDisclosure");
        const cancel = findChild(dialog, "emailOrganizeCancel");
        compare(options.count, 3);
        options.forceActiveFocus();
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        tryCompare(cancel, "activeFocus", true);
        verify(dialog.title.includes("2 messages") && confirm.visible && disclosure.visible);
        verify(disclosure.text.includes("Gmail") && disclosure.text.includes("junk to Microsoft"));
        verify(!disclosure.text.includes("Fastmail"));
        compare(mail.moveRequests.length, 0);
        verify(dialog.height <= 480 && dialog.width <= 480);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        compare(mail.moveRequests.length, 0);
        compare(panel.selection.length, 2);

        chooseJunk(openOrganization(window, button));
        tryCompare(cancel, "activeFocus", true);
        keyClick(Qt.Key_Tab);
        tryCompare(confirm, "activeFocus", true);
        keyClick(Qt.Key_Space);
        tryCompare(dialog, "opened", false);
        compare(mail.moveRequests[0], {action: "junk", ids: ["message-1", "message-2"], destination: ""});
        mail.finishMove(["message-2"], "Could not connect.", true);
        compare(panel.selection, ["message-2"]);
        verify(!findChild(window, "emailUndoOrganization").visible);
        const retry = findChild(window, "emailRetryOrganization");
        tryVerify(() => retry.visible && retry.enabled);
        retry.click();
        tryCompare(dialog, "opened", true);
        verify(confirm.visible && disclosure.text.includes("Microsoft") && !disclosure.text.includes("Gmail"));
        compare(mail.moveRequests.length, 1);
        confirm.click();
        compare(mail.moveRequests[1].ids, ["message-2"]);
        mail.finishMove();
        verify(!panel.selecting && !retry.visible);
        verify(!findChild(window, "emailUndoOrganization").visible);
        verify(findChild(window, "emailMailboxNotice").text.includes("moved to Junk"));
    }

    function test_junkReaderRestoresToInbox() {
        const window = managementWindow();
        const mail = window.mail;
        mail.folders = [{profileId: "all", folderId: "all", role: "junk", name: "All Junk"}];
        mail.messages = [Object.assign({}, mail.messages[0], {messageId: "junked"})];
        mail.classification = {junked: "fastmail"};
        window.view.selectMessage("junked");
        mail.reading = {messageId: "junked", state: "loaded", sourceScope: "profile-1"};
        const reader = findChild(window, "emailWideReader");
        const button = findChild(reader, "emailOrganizeMessage");
        tryVerify(() => button.enabled);
        const options = openOrganization(window, button);
        const dialog = findChild(window, "emailOrganization");
        verify(options.itemAtIndex(0).text.includes("Not junk"));
        options.itemAtIndex(0).click();
        const confirm = findChild(dialog, "emailJunkConfirm");
        verify(confirm.visible && confirm.text.includes("Inbox"));
        const text = findChild(dialog, "emailJunkDisclosure").text;
        verify(text.includes("Fastmail") && text.includes("not junk") && text.includes("Inbox"));
        confirm.click();
        compare(mail.moveRequests[0].action, "not-junk");
        mail.finishMove();
        tryCompare(window.view, "selectedMessageId", "");
        verify(!findChild(window, "emailUndoOrganization").visible);
        verify(findChild(window, "emailMailboxNotice").text.includes("restored to Inbox"));
    }

    function test_junkReviewStaleAndUncertain() {
        const window = managementWindow();
        const mail = window.mail;
        mail.classification = {"message-1": "move"};
        const panel = findChild(window, "emailWideMessages");
        const button = findChild(panel, "emailOrganizeSelection");
        const dialog = findChild(window, "emailOrganization");
        const confirm = findChild(dialog, "emailJunkConfirm");
        panel.toggle(0);
        chooseJunk(openOrganization(window, button));
        const text = findChild(dialog, "emailJunkDisclosure").text;
        verify(text.includes("IMAP") && !text.includes("report"));
        mail.classification = {"message-1": "microsoft"};
        confirm.click();
        compare(mail.moveRequests.length, 0);
        verify(findChild(window, "emailMailboxNotice").text.includes("changed"));
        mail.canClassify = false;
        const options = openOrganization(window, button);
        verify(!options.model.some(row => row.action === "junk"));
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        mail.canClassify = true;
        chooseJunk(openOrganization(window, button));
        mail.canClassify = false;
        confirm.click();
        compare(mail.moveRequests.length, 0);
        mail.canClassify = true;
        chooseJunk(openOrganization(window, button));
        confirm.click();
        mail.finishMove(["message-1"], "Sync before trying again.");
        compare(mail.moveRequests.length, 1);
        verify(!findChild(window, "emailRetryOrganization").visible);
        verify(!findChild(window, "emailUndoOrganization").visible);
    }

    function test_organizationUnknownOutcomeAndRestore() {
        const window = managementWindow();
        const mail = window.mail;
        const panel = findChild(window, "emailWideMessages");
        mail.folders = [{profileId: "all", folderId: "all", role: "trash", name: "All Trash"}];
        mail.messages = [Object.assign({}, mail.messages[0], {messageId: "trashed"})];
        panel.selectPage();
        const options = openOrganization(window, findChild(panel, "emailOrganizeSelection"));
        compare(options.count, 1);
        compare(options.itemAtIndex(0).text, "Restore to Inbox");
        options.itemAtIndex(0).click();
        compare(mail.moveRequests[0].action, "restore");
        mail.finishMove(["trashed"], "Sync before trying again.");
        verify(!findChild(window, "emailRetryOrganization").visible);
        verify(!findChild(window, "emailUndoOrganization").visible);
        verify(findChild(window, "emailMailboxNotice").text.includes("Sync"));
        compare(mail.moveRequests.length, 1);
    }

    function test_organizationKeyboardAndStaleSelection() {
        const window = managementWindow();
        const mail = window.mail;
        const panel = findChild(window, "emailWideMessages");
        panel.toggle(0);
        const dialog = findChild(window, "emailOrganization");
        keyClick(Qt.Key_M, Qt.ControlModifier | Qt.ShiftModifier);
        tryCompare(dialog, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        compare(mail.moveRequests.length, 0);

        const button = findChild(panel, "emailOrganizeSelection");
        const options = openOrganization(window, button);
        tryVerify(() => !!options.itemAtIndex(1));
        options.itemAtIndex(1).click();
        tryVerify(() => dialog.choosingFolder);
        mail.destinations = mail.destinations.slice(1);
        dialog.choose(dialog.matches[0]);
        compare(mail.moveRequests.length, 0);
        verify(findChild(window, "emailMailboxNotice").text.includes("changed"));
        openOrganization(window, button);
        mail.profiles = mail.profiles.map(row => row.profileId === "profile-1"
            ? Object.assign({}, row, {draftScope: "other"}) : row);
        tryCompare(dialog, "opened", false);
        verify(!panel.selecting);
        compare(mail.moveRequests.length, 0);

        panel.selectPage();
        openOrganization(window, button);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "opened", false);
        compare(mail.moveRequests[0].action, "archive");
        mail.available = false;
        mail.finishMove(["message-1", "message-2"], "Access lost.", true);
        mail.available = true;
        verify(!findChild(window, "emailRetryOrganization").visible);
        verify(!panel.selecting);
    }

    function test_visibleMessageAcrossLayouts_data() {
        return [{tag: "wide", width: 1160}, {tag: "compact", width: 480}, {tag: "dialog", width: 1160}];
    }

    function test_visibleMessageAcrossLayouts(data) {
        const window = managementWindow({width: data.width, height: 640});
        window.requestActivate();
        tryCompare(window, "active", true);
        if (data.tag === "dialog")
            window.preferences.readingPane = "hidden";
        const mail = window.mail;
        window.view.selectMessage("message-1");
        mail.reading = {messageId: "message-1", state: "unavailable"};
        mail.reading = {messageId: "message-2", state: "loaded", plainText: "Previous message"};
        compare(mail.visibilityRequests.length, 0);
        mail.reading = {messageId: "message-1", state: "cached", plainText: "Opened here"};
        tryCompare(window.view, "visibleMessageId", "message-1");
        mail.reading = Object.assign({}, mail.reading, {state: "loaded"});
        mail.messages = mail.messages.slice();
        compare(mail.visibilityRequests, ["message-1"]);

        if (data.tag === "compact")
            findChild(window, "emailCompactBack").click();
        else if (data.tag === "dialog")
            findChild(window, "emailReadingDialog").close();
        else
            window.view.selectMessage("message-2");
        tryCompare(window.view, "visibleMessageId", "");
        compare(mail.visibilityRequests, ["message-1", ""]);
        compare(mail.flagRequests.length, 0);
    }

    function test_visibleMessageRequiresFocusedUncoveredWindow() {
        const window = replyWindow({width: 1160, height: 760});
        const view = window.view;
        tryCompare(view, "visibleMessageId", "message-1");
        const preferences = view.preferencesEditor;
        preferences.showPreferences();
        tryCompare(preferences, "opened", true);
        compare(view.visibleMessageId, "");
        preferences.close();
        tryCompare(view, "visibleMessageId", "message-1");
        keyClick(Qt.Key_R, Qt.ControlModifier);
        const reply = findChild(window, "emailReplyDialog");
        tryCompare(reply, "opened", true);
        compare(view.visibleMessageId, "");
        findChild(reply, "emailReplyCancel").click();
        tryCompare(view, "visibleMessageId", "message-1");
        // Two transient windows with the same test parent can both be active.
        const other = openWindow({transientParent: null}, false);
        other.requestActivate();
        tryCompare(other, "active", true);
        tryCompare(window, "active", false);
        tryCompare(view, "visibleMessageId", "");
        window.requestActivate();
        tryCompare(view, "visibleMessageId", "message-1");
        window.hide();
        tryCompare(view, "visibleMessageId", "");
        compare(window.mail.flagRequests.length, 0);
    }

    function test_explicitReaderFlags_data() {
        return [{tag: "wide", width: 900}, {tag: "compact", width: 480}, {tag: "dialog", width: 1160}];
    }

    function test_explicitReaderFlags(data) {
        const window = managementWindow({width: data.width, height: 480});
        if (data.tag === "dialog")
            window.preferences.readingPane = "hidden";
        const mail = window.mail;
        window.view.selectMessage("message-1");
        const panel = findChild(window, data.tag === "dialog" ? "emailDialogReader"
            : window.view.compact ? "emailCompactReader" : "emailWideReader");
        const read = findChild(panel, "emailToggleRead");
        const star = findChild(panel, "emailToggleStar");
        tryVerify(() => read.visible && !read.enabled);
        compare(mail.flagRequests.length, 0);
        mail.reading = {messageId: "message-1", state: "loaded", plainText: "Keep this open.",
            replyReady: true, sourceScope: "profile-1"};
        tryVerify(() => read.enabled);
        compare(read.text, "Mark as read");
        compare(star.text, "Unstar");
        compare(mail.flagRequests.length, 0);
        read.click();
        compare(mail.flagRequests[0].action, "read");
        compare(mail.flagRequests[0].ids, ["message-1"]);
        verify(!star.enabled);
        verify(!window.view.requestClose());
        window.view.selectMessage("message-2");
        compare(mail.requestedMessageId, "message-1");
        mail.finishFlags();
        compare(read.text, "Mark as unread");
        compare(mail.reading.plainText, "Keep this open.");
        read.click();
        compare(mail.flagRequests[1].action, "unread");
        mail.finishFlags();
        verify(window.view.selectedMessage.unread);
        star.click();
        compare(mail.flagRequests[2].action, "unstar");
        mail.finishFlags(["message-1"], "Check permissions in Online Accounts.");
        verify(window.view.selectedMessage.flagged);
        const error = findChild(panel, "emailReaderFlagError");
        tryVerify(() => error.visible && error.text.includes("Online Accounts"));
        findChild(panel, "emailRetryReaderFlag").click();
        compare(mail.flagRequests[3].action, "unstar");
        mail.finishFlags();
        verify(!error.visible);
        compare(star.text, "Star");
        star.click();
        compare(mail.flagRequests[4].action, "star");
        mail.finishFlags();
        verify(window.view.selectedMessage.flagged);
        compare(mail.reading.plainText, "Keep this open.");
    }

    function conversationWindow(width = 1160, truncated = false) {
        const window = managementWindow({width, height: 740});
        const [anchor, other] = window.mail.messages;
        const incoming = Object.assign({}, anchor, {conversationId: anchor.messageId, folderName: "Inbox",
            conversationContext: false, conversationTruncated: truncated, conversationSent: false,
            conversationPreview: "Meet at <studio> & bring paper",
            receivedAtUtcMs: 1740020000000});
        const first = Object.assign({}, incoming, {messageId: "first", receivedAtUtcMs: 1740000000000});
        const sent = Object.assign({}, incoming, {messageId: "answer", receivedAtUtcMs: 1740010000000,
            senderName: "Alex", senderAddress: "alex@example.test", folderName: "Sent", conversationSent: true,
            recipients: "avery@example.test", conversationContext: true, unread: false});
        window.mail.messages = [incoming, Object.assign({}, other, {subject: incoming.subject}), first, sent];
        const list = findChild(window, "emailMessageList");
        tryCompare(list, "count", 2);
        tryVerify(() => !!list.itemAtIndex(0)?.summary);
        return window;
    }

    function test_conversationNavigation() {
        const window = conversationWindow();
        const list = findChild(window, "emailMessageList");
        const summary = list.itemAtIndex(0);
        verify(summary.sender.includes("You"));
        compare(summary.snippet, "Meet at <studio> & bring paper");
        window.preferences.density = "compact";
        compare(summary.snippet, "");
        window.preferences.density = "comfortable";
        verify(summary.context.includes("3 messages") && summary.context.includes("2 unread"));
        verify(!list.itemAtIndex(1).summary);
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_Right);
        tryCompare(list, "count", 5);
        compare(list.currentIndex, 0);
        tryVerify(() => !!list.itemAtIndex(2));
        compare(list.itemAtIndex(1).modelData.messageId, "message-1");
        compare(list.itemAtIndex(2).sender, "To avery@example.test");
        verify(list.itemAtIndex(2).context.includes("Sent"));
        compare(list.itemAtIndex(3).modelData.messageId, "first");
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Left);
        tryCompare(list, "count", 2);
        compare(window.mail.requestedMessageId, "");
        compare(list.currentIndex, 0);
        keyClick(Qt.Key_Return);
        tryCompare(list, "count", 5);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        tryCompare(window.mail, "requestedMessageId", "answer");
        window.mail.reading = {messageId: "answer", state: "loaded", plainText: "From Sent"};
        const reader = findChild(window, "emailWideReader");
        tryVerify(() => findChild(reader, "emailReaderAccount").text.includes("Sent"));
        const star = findChild(reader, "emailToggleStar");
        tryVerify(() => star.visible && star.enabled);
        star.click();
        compare(window.mail.flagRequests[0].ids, ["answer"]);
        window.mail.finishFlags();
        tryCompare(list, "count", 5);
    }

    function test_conversationActions() {
        const window = conversationWindow(480);
        const panel = findChild(window, "emailCompactMessages");
        const list = findChild(panel, "emailMessageList");
        mouseClick(list.itemAtIndex(0));
        tryCompare(list, "count", 5);
        tryVerify(() => !!list.itemAtIndex(0)?.modelData.opened);
        const select = findChild(list.itemAtIndex(0), "emailSelectConversation-0");
        tryVerify(() => select.visible && select.enabled);
        mouseClick(select);
        compare(list.currentIndex, 0);
        compare(panel.selection, ["message-1", "answer", "first"]);
        compare(window.mail.requestedMessageId, "");
        findChild(panel, "emailBulk-read").click();
        compare(window.mail.flagRequests[0].ids, ["message-1", "answer", "first"]);
        window.mail.finishFlags(["answer"], "One reply needs access.");
        compare(panel.selection, ["answer"]);
        findChild(window, "emailRetryFlags").click();
        compare(window.mail.flagRequests[1].ids, ["answer"]);
        window.mail.finishFlags();
        verify(!panel.selecting);
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_Space, Qt.ControlModifier);
        compare(panel.selection, ["message-1", "answer", "first"]);
        const options = openOrganization(window, findChild(panel, "emailOrganizeSelection"));
        options.itemAtIndex(0).click();
        compare(window.mail.moveRequests[0].ids, ["message-1", "answer", "first"]);
        window.mail.finishMove();
        tryCompare(list, "count", 1);
        verify(!panel.selecting);
        compare(window.mail.messages[0].messageId, "message-2");
    }

    function test_conversationTruncationAndPage() {
        const window = conversationWindow(900, true);
        const panel = findChild(window, "emailWideMessages");
        const list = findChild(panel, "emailMessageList");
        panel.selectPage();
        compare(panel.selection, ["message-2"]);
        panel.clearSelection();
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_Right);
        tryCompare(list, "count", 5);
        tryVerify(() => !!list.itemAtIndex(0)?.modelData.opened);
        verify(!findChild(list.itemAtIndex(0), "emailSelectConversation-0").visible);
        keyClick(Qt.Key_Space, Qt.ControlModifier);
        verify(!panel.selection.length);
        keyClick(Qt.Key_A, Qt.ControlModifier);
        compare(panel.selection, ["message-1", "first", "message-2"]);
        keyClick(Qt.Key_Left);
        tryCompare(list, "count", 2);
        compare(panel.selection, ["message-2"]);
        window.mail.messages = [window.mail.messages[1]];
        tryCompare(list, "count", 1);
        verify(!panel.selecting);
        compare(window.mail.flagRequests.length, 0);
    }

    function test_conversationReveal() {
        const window = conversationWindow(480);
        const list = findChild(window, "emailMessageList");
        window.view.selectMessage("first");
        tryCompare(window.view, "compactPage", 2);
        findChild(window, "emailCompactBack").click();
        tryCompare(list, "count", 5);
        tryCompare(list, "currentIndex", 3);
        compare(window.view.selectedMessage.messageId, "first");
        window.mail.messages = window.mail.messages.map(message => Object.assign({}, message, {conversationId: ""}));
        tryCompare(list, "count", 4);
        tryCompare(list, "currentIndex", 2);
        compare(window.view.selectedMessage.messageId, "first");
    }

    function test_bulkFlagsKeepOnlyUnconfirmedMessages() {
        const window = managementWindow({width: 480, height: 480});
        const mail = window.mail;
        const panel = findChild(window, "emailCompactMessages");
        const list = findChild(panel, "emailMessageList");
        const start = findChild(panel, "emailSelectMessages");
        start.click();
        tryCompare(panel, "selecting", true);
        list.currentIndex = 0;
        list.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(panel.selection, ["message-1"]);
        keyClick(Qt.Key_A, Qt.ControlModifier);
        compare(panel.selection, ["message-1", "message-2"]);
        const action = findChild(panel, "emailBulk-unread");
        action.click();
        verify(!action.enabled);
        verify(!start.enabled);
        compare(mail.requestedMessageId, "");
        compare(mail.flagRequests[0].ids, ["message-1", "message-2"]);
        compare(mail.flagRequests[0].action, "unread");
        mail.finishFlags(["message-2"], "One message needs permission. Open Online Accounts.");
        compare(panel.selection, ["message-2"]);
        const retry = findChild(window, "emailRetryFlags");
        tryVerify(() => retry.visible && retry.enabled);
        verify(findChild(window, "emailMailboxNotice").text.includes("permission"));
        retry.click();
        compare(mail.flagRequests[1].action, "unread");
        compare(mail.flagRequests[1].ids, ["message-2"]);
        mail.finishFlags();
        verify(mail.messages.every(message => message.unread));
        verify(!retry.visible && !panel.selecting);
        compare(panel.selection.length, 0);
        compare(mail.flagRequests.length, 2);
    }

    function test_bulkFlagsBoundToFilterPageAndAccount() {
        const window = managementWindow();
        const mail = window.mail;
        const panel = findChild(window, "emailWideMessages");
        const list = findChild(panel, "emailMessageList");
        list.forceActiveFocus();
        keyClick(Qt.Key_A, Qt.ControlModifier);
        compare(panel.selection.length, 2);
        panel.query = "Morgan";
        verify(!panel.selecting);
        panel.selectPage();
        compare(panel.selection, ["message-2"]);
        findChild(panel, "emailBulk-star").click();
        compare(mail.flagRequests[0].ids, ["message-2"]);
        mail.finishFlags(["message-2"], "Check access.");
        verify(!!window.view.failedFlags);
        mail.profiles = mail.profiles.map(row => row.profileId === "profile-2"
            ? Object.assign({}, row, {draftScope: "replacement"}) : row);
        verify(!panel.selecting && !window.view.failedFlags);
        panel.query = "";
        panel.selectPage();
        mail.messages = [Object.assign({}, mail.messages[0], {messageId: "other-page"})];
        verify(!panel.selecting);
        panel.selectPage();
        findChild(panel, "emailBulk-read").click();
        mail.available = false;
        mail.finishFlags(["other-page"], "Connection lost.");
        verify(!panel.selecting && !window.view.failedFlags);
        mail.available = true;
        window.view.retryFlags();
        compare(mail.flagRequests.length, 2);
    }

    function test_messageSelectionMouseAndKeys() {
        const window = managementWindow();
        const panel = findChild(window, "emailWideMessages");
        const list = findChild(panel, "emailMessageList");
        tryVerify(() => !!list.itemAtIndex(0));
        const first = list.itemAtIndex(0);
        mouseClick(first, first.width / 2, first.height / 2, Qt.LeftButton, Qt.ControlModifier);
        compare(panel.selection, ["message-1"]);
        compare(window.mail.requestedMessageId, "");
        const second = list.itemAtIndex(1);
        mouseClick(second);
        compare(panel.selection, ["message-1", "message-2"]);
        mouseClick(findChild(second, "emailMessageCheck-1"));
        compare(panel.selection, ["message-1"]);
        const page = findChild(panel, "emailSelectPage");
        page.click();
        compare(panel.selection.length, 2);
        page.click();
        compare(panel.selection.length, 0);
        list.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        verify(!panel.selecting);
        keyClick(Qt.Key_Space, Qt.ControlModifier);
        compare(panel.selection.length, 1);
        window.view.selectFolder("profile-1", "inbox-1");
        verify(!panel.selecting && !panel.selection.length);
        compare(window.mail.flagRequests.length, 0);
    }

    function test_messageSelectionAcrossFullPage() {
        const window = managementWindow();
        const mail = window.mail;
        const panel = findChild(window, "emailWideMessages");
        const page = [];
        for (let i = 0; i < 100; ++i)
            page.push(Object.assign({}, mail.messages[i % 2], {messageId: "item-" + i}));
        mail.messages = page;
        panel.selectPage();
        compare(panel.selection.length, 100);
        findChild(panel, "emailBulk-unstar").click();
        compare(mail.flagRequests[0].action, "unstar");
        compare(mail.flagRequests[0].ids.length, 100);
        mail.finishFlags(["item-0", "item-99"], "Check connection.");
        compare(panel.selection, ["item-0", "item-99"]);
        compare(mail.flagRequests.length, 1);
        findChild(panel, "emailSelectMessages").click();
        verify(!window.view.failedFlags);
    }

    function test_selectionSearchAndRefresh() {
        const window = openWindow();
        compare(window.view.visibleMessages.length, 2);
        window.view.selectMessage("message-1");
        compare(window.view.selectedMessage.messageId, "message-1");
        compare(window.mail.requestedMessageId, "message-1");

        const list = findChild(window, "emailWideMessages");
        verify(list !== null);
        list.query = "weekend";
        compare(list.visibleMessages.length, 1);
        compare(list.visibleMessages[0].messageId, "message-2");
        list.query = "not downloaded";
        compare(list.visibleMessages.length, 0);

        mouseClick(findChild(window, "emailRefresh"));
        compare(window.mail.refreshCount, 1);
        compare(findChild(window, "emailRefresh").text, "Reload status");
        window.view.selectFolder("profile-1", "sent-1");
        compare(window.view.selectedMessageId, "");
        compare(window.view.visibleMessages.length, 1);
        compare(window.mail.requestedFolderId, "sent-1");
    }

    function test_connectedProfileKeepsOnlineAccountsRoute() {
        const window = openWindow();
        const manageAccounts = findChild(window, "emailManageAccounts");
        verify(manageAccounts !== null);
        verify(manageAccounts.visible);
        mouseClick(manageAccounts);
        compare(window.mail.accountsOpenCount, 1);
    }

    function test_manualSyncBeforeInventoryAndWhileBusy() {
        const window = openWindow({}, false);
        const account = {profileId: "one", accountName: "Personal", draftScope: "local", syncEligible: true};
        window.mail.profiles = [account];
        tryCompare(window.view, "selectedProfileId", "one");
        verify(findChild(window, "emailAccountState").visible);
        const sync = findChild(window, "emailRefresh");
        compare(sync.text, "Sync inbox");
        compare(window.mail.syncRequests, []);
        sync.click();
        compare(window.mail.syncRequests, ["one"]);
        compare(window.mail.refreshCount, 0);
        window.mail.profiles = [Object.assign({}, account, {syncing: true})];
        verify(!sync.enabled);
        window.view.refresh();
        window.mail.profiles = [account];
        window.mail.available = false;
        verify(!sync.enabled);
        window.view.refresh();
        window.mail.available = true;
        window.view.lifecycleBlocked = true;
        window.view.refresh();
        compare(window.mail.syncRequests, ["one"]);
        window.view.lifecycleBlocked = false;
        window.mail.profiles = [Object.assign({}, account, {syncEligible: false})];
        compare(sync.text, "Reload status");
        sync.click();
        compare(window.mail.refreshCount, 1);
        compare(window.mail.syncRequests, ["one"]);
    }

    function test_localDraftsStaySeparateFromServerFolders() {
        const window = openWindow({}, false);
        const mail = window.mail;
        mail.profiles = [{profileId: "one", draftScope: "local", accountName: "Personal", syncEligible: true}];
        mail.folders = [
            {profileId: "one", folderId: "root", name: "All", selectable: false},
            {profileId: "one", folderId: "server", role: "drafts", name: "Drafts", totalKnown: true, total: 9},
            {profileId: "one", folderId: "in", role: "inbox", name: "Inbox"}
        ];
        tryCompare(window.view, "selectedFolderId", "in");
        const sidebar = findChild(window, "emailWideSidebar");
        tryVerify(() => !!findChild(sidebar, "emailFolder-root"));
        verify(!findChild(sidebar, "emailFolder-root").enabled);
        window.view.selectFolder("one", "root");
        compare(mail.requestedFolderId, "");
        findChild(sidebar, "emailFolder-server").click();
        compare(mail.requestedFolderId, "server");
        verify(!window.view.showDrafts);
        const panel = findChild(window, "emailWideMessages");
        compare(panel.total, 9);
        compare(findChild(window, "emailRefresh").text, "Sync folder");
        verify(!findChild(window, "emailWideReader").visible);
        verify(findChild(panel, "emailEmptyFolder").text.includes("server"));
        findChild(sidebar, "emailLocalDrafts").click();
        tryCompare(window.view, "showDrafts", true);
        compare(mail.requestedFolderId, "server");
        mail.folders = mail.folders.slice(1);
        waitForRendering(window.view);
        verify(window.view.showDrafts);
        compare(window.view.selectedFolderId, "");
        verify(findChild(window, "emailCompose").enabled);
        window.view.refresh();
        compare(mail.syncRequests.length, 0);
        findChild(sidebar, "emailFolder-in").click();
        compare(mail.requestedFolderId, "in");
        verify(!window.view.showDrafts);
    }

    function test_compactMailboxRetainsLocalDraftsDuringSync() {
        const window = openWindow({width: 480, height: 480}, false);
        const mail = window.mail;
        mail.profiles = [{profileId: "one", draftScope: "local", accountName: "Personal",
            syncEligible: true, syncing: true}];
        tryCompare(window.view, "selectedProfileId", "one");
        compare(window.view.compactPage, 0);
        const sidebar = findChild(window, "emailCompactSidebar");
        tryVerify(() => !!findChild(sidebar, "emailLocalDrafts"));
        findChild(sidebar, "emailLocalDrafts").click();
        verify(window.view.showDrafts);
        compare(window.view.compactPage, 1);
        mail.profiles = [Object.assign({}, mail.profiles[0], {syncing: false})];
        mail.folders = [{profileId: "one", folderId: "in", role: "inbox", name: "Inbox"}];
        waitForRendering(window.view);
        verify(window.view.showDrafts);
        findChild(window, "emailCompactBack").click();
        tryVerify(() => !!findChild(sidebar, "emailFolder-in"));
        findChild(sidebar, "emailFolder-in").click();
        compare(mail.requestedFolderId, "in");
        verify(findChild(window, "emailCompactMessages").visible);
        verify(!window.view.showDrafts);
    }

    function test_unifiedInboxShowsSourceAndNeverRendersPreviewAsBody() {
        const window = openWindow({}, false);
        const unified = {profileId: "unified-inbox", accountName: "Unified Inbox", unified: true, syncEligible: true};
        window.mail.profiles = [unified].concat(sampleProfiles());
        window.mail.folders = [{profileId: "unified-inbox", folderId: "unified-inbox", role: "inbox", name: "Unified Inbox"}];
        window.mail.messages = [Object.assign({}, sampleMessages()[0], {
            profileId: "unified-inbox", folderId: "unified-inbox", accountName: "<b>Studio</b>",
            metadataOnly: true, receivedAtUtcMs: 1720000000000
        })];
        tryCompare(window.view, "selectedFolderId", "unified-inbox");
        const sync = findChild(window, "emailRefresh");
        compare(sync.text, "Sync all");
        sync.click();
        compare(window.mail.syncRequests, ["unified-inbox"]);
        const panel = findChild(window, "emailWideMessages");
        panel.query = "layout";
        compare(panel.visibleMessages.length, 0);
        panel.query = "studio";
        compare(panel.visibleMessages.length, 1);
        window.view.selectMessage("message-1");
        const reader = findChild(window, "emailWideReader");
        compare(findChild(reader, "emailReaderSafetyLabel").text, "Headers only");
        verify(findChild(reader, "emailReaderMetadataCopy").visible);
        compare(findChild(reader, "emailReaderAccount").text, "<b>Studio</b>");
        compare(findChild(reader, "emailReaderAccount").textFormat, Text.PlainText);
        verify(!findChild(reader, "emailBody").visible);
        compare(findChild(reader, "emailBody").text, "");
    }

    function test_onDemandReadingRetryAndLiteralBody() {
        const window = openWindow();
        const mail = window.mail;
        mail.profiles = sampleProfiles().map(profile => Object.assign({}, profile, {syncEligible: true}));
        mail.messages = sampleMessages().map(header => Object.assign({}, header, {metadataOnly: true}));
        mail.canFetchOlder = true;
        const reader = findChild(window, "emailWideReader");
        const body = findChild(reader, "emailBody");
        const copy = findChild(reader, "emailReaderMetadataCopy");
        const retry = findChild(reader, "emailReadMessage");
        const status = findChild(reader, "emailReaderSafetyLabel");
        compare(mail.requestedMessageId, "");
        window.view.selectMessage("message-1");
        verify(copy.text.includes("Loading"));
        verify(!findChild(window, "emailRefresh").enabled);
        verify(!findChild(window, "emailOlderMessages").enabled);
        verify(window.view.canClose);
        window.view.selectMessage("message-2");
        compare(mail.requestedMessageId, "message-2");
        mail.reading = {messageId: "message-1", state: "loaded", plainText: "old reply"};
        compare(body.text, "");
        for (const state of ["busy", "unavailable", "cancelled"]) {
            mail.reading = {messageId: "message-2", state, plainText: "never render"};
            verify(copy.visible);
            verify(retry.visible);
            compare(body.text, "");
            retry.click();
            compare(mail.reading.state, "loading");
        }
        const text = "<b>Literal text</b>\n<img src='https://example.test/pixel'>\nhttps://example.test";
        mail.reading = {messageId: "message-2", state: "cached", plainText: text};
        verify(body.visible);
        verify(body.readOnly && body.selectByMouse && body.activeFocusOnTab);
        compare(body.textFormat, TextEdit.PlainText);
        compare(body.text, text);
        compare(status.text, "Offline copy");
        verify(!retry.visible && !copy.visible);
        mail.reading = {messageId: "message-2", state: "cached", plainText: text, htmlText: "<p>Formatted</p>"};
        verify(findChild(reader, "emailFormatStatus").text.includes("unavailable"));
        verify(!findChild(reader, "emailFormatSwitch").visible);
        verify(body.visible);
        compare(body.text, text);
        compare(findChild(reader, "emailFormattedPanel").item, null);
        verify(findChild(window, "emailRefresh").enabled);
        verify(findChild(window, "emailOlderMessages").enabled);
        window.view.selectMessage("message-1");
        compare(body.text, "");
        for (const state of ["needs-sync", "no-plain-text", "too-large"]) {
            mail.reading = {messageId: "message-1", state, plainText: "never render"};
            verify(copy.visible && !!copy.text);
            compare(body.text, "");
            verify(!retry.visible);
        }
        mail.reading = {messageId: "message-1", state: "loaded", plainText: ""};
        verify(copy.text.includes("empty"));
        compare(status.text, "Plain text");
        verify(mail.messages[0].unread);
        window.view.selectFolder("profile-1", "sent-1");
        compare(mail.requestedMessageId, "");
        compare(body.text, "");
    }

    function receivedWindow(properties, separate) {
        const window = openWindow(properties);
        const mail = window.mail;
        mail.messages = sampleMessages().map(header => Object.assign({}, header, {metadataOnly: true}));
        if (separate)
            window.preferences.readingPane = "hidden";
        window.view.selectMessage("message-1");
        if (separate)
            tryCompare(findChild(window, "emailReadingDialog"), "opened", true);
        mail.reading = {messageId: "message-1", state: "loaded", plainText: "Here are the files.",
            attachments: [
                {id: "pdf", name: "<b>notes</b>.pdf", mimeType: "application/pdf", size: 4501, downloadable: true},
                {id: "photo", name: "photo.png", mimeType: "image/png", size: 87435, encodedSize: true, downloadable: true}
            ]};
        tryVerify(() => !!findChild(window, "emailReceivedAttachments")?.visible);
        return window;
    }

    function replyWindow(properties, separate = false) {
        const window = receivedWindow(properties, separate);
        const mail = window.mail;
        mail.profiles = sampleProfiles().map((row, i) => Object.assign({}, row,
            {syncEligible: true, draftScope: i === 0 ? "personal" : "studio"}));
        mail.reading = Object.assign({}, mail.reading, {sourceScope: "personal", replyReady: true});
        window.requestActivate();
        tryCompare(window, "active", true);
        return window;
    }

    function withSenders(profile, chosen = "") {
        const ids = ["primary", "proofs"].map(name => ({
            id: profile.draftScope + "-" + name,
            address: name + "@" + profile.draftScope + ".test", preferred: name === "primary"
        }));
        return Object.assign({}, profile, {syncEligible: true, identities: ids, identityState: "ready",
            defaultIdentityId: chosen, suggestedIdentityId: chosen || ids[0].id});
    }

    function test_replyIdentityTracksAccountAndStaleChoices() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        const [personal, studio] = mail.profiles.map(row => withSenders(row));
        mail.profiles = [personal, studio];
        mail.reading = Object.assign({}, mail.reading, {replyIdentityId: "personal-proofs"});
        keyClick(Qt.Key_R, Qt.ControlModifier | Qt.ShiftModifier);
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        const identity = findChild(dialog, "emailReplyIdentity");
        const create = findChild(dialog, "emailReplyCreate");
        compare(identity.displayText, "proofs@personal.test");
        compare(identity.currentIndex, 1);
        keyClick(Qt.Key_Down);
        compare(identity.displayText, "primary@studio.test");
        identity.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(identity.displayText, "proofs@studio.test");
        mail.profiles = [withSenders(studio, "studio-primary"), personal];
        compare(identity.displayText, "proofs@studio.test");
        mail.profiles = [Object.assign({}, studio, {identities: [studio.identities[0]]}), personal];
        verify(!create.enabled);
        compare(identity.displayText, "proofs@studio.test");
        verify(findChild(dialog, "emailReplyStatus").text.includes("unavailable"));
        identity.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(identity.displayText, "primary@studio.test");
        verify(create.enabled);
        create.click();
        compare(mail.writes[0].scope, "studio");
        compare(mail.writes[0].values.identityId, "studio-primary");
        verify(!("identityAddress" in mail.writes[0].values));
        mail.draftFinished("replyAll", "studio", {draftId: "reply", revision: "1",
            interrupted: true, identityId: "studio-primary", identityAddress: "primary@studio.test",
            to: "friend@example.test", cc: "", bcc: "", plainBody: "Original"}, "");
        tryCompare(dialog, "visible", false);
        compare(draftControl(window, "Identity").displayText, "primary@studio.test");
    }

    function test_forwardIdentityUsesDefault() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.profiles = [withSenders(mail.profiles[0])];
        mail.reading = Object.assign({}, mail.reading, {replyIdentityId: "personal-proofs"});
        keyClick(Qt.Key_F, Qt.ControlModifier | Qt.ShiftModifier);
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailReplyIdentity").displayText, "primary@personal.test");
        const create = findChild(dialog, "emailReplyCreate");
        waitForRendering(create);
        verify(create.mapToItem(window.contentItem, 0, create.height).y <= window.height);
        create.click();
        compare(mail.writes[0].values.identityId, "personal-primary");
    }

    function signatureDraft(automatic = true, saved = null) {
        const window = draftWindow({width: 480, height: 480});
        const profile = withSenders(window.mail.profiles[0]);
        profile.identities.forEach((sender, i) => {
            sender.signature = {text: i ? "CoastLine\nProofs" : "Alex Rivera", newMessages: automatic,
                replies: true, placement: i ? "afterQuote" : "beforeQuote"};
        });
        window.mail.profiles = [profile];
        window.view.selectLocalDrafts();
        if (saved) {
            window.view.editCreatedDraft(profile.profileId, Object.assign({
                draftId: "draft-1", identityId: "local-primary", revision: "1"
            }, saved));
        } else {
            compose(window);
        }
        return {window, mail: window.mail, body: draftControl(window, "Body"),
            identity: draftControl(window, "Identity"), toggle: draftControl(window, "Signature")};
    }

    function templateControl(window, name) {
        const item = findChild(window, "emailTemplate" + name);
        verify(item !== null, name);
        return item;
    }

    function templateEntry() {
        return {templateId: "entry", revision: "9007199254740993", name: "Workshop",
            subject: "Studio 🎨", plainBody: "Hello,\n\n<b>Welcome</b> to the studio!"};
    }

    function showTemplates(window, rows) {
        const button = draftControl(window, "Templates");
        tryCompare(button, "enabled", true);
        button.click();
        const dialog = findChild(window, "emailTemplates");
        tryCompare(dialog, "opened", true);
        const request = window.mail.writes[window.mail.writes.length - 1];
        compare(request.operation, "templates");
        compare(request.values, {});
        verify(!window.view.requestClose());
        verify(!window.view.canRespond);
        window.mail.draftFinished("templates", request.scope, {templates: rows}, "");
        return dialog;
    }

    function test_templatesManage() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const dialog = showTemplates(window, []);
        const item = name => templateControl(window, name);
        item("First").click();
        verify(item("Name").activeFocus);
        item("Name").text = "  Workshop  ";
        verify(!item("Save").enabled);
        item("Subject").text = "x".repeat(999);
        verify(!item("Save").enabled);
        const row = templateEntry();
        item("Subject").text = row.subject;
        item("Body").text = "x".repeat(32769);
        verify(!item("Save").enabled);
        item("Body").text = row.plainBody;
        verify(window.view.unsavedChanges);
        verify(item("Save").enabled);
        keyClick(Qt.Key_S, Qt.ControlModifier);
        tryCompare(dialog, "pending", "saveTemplate");
        compare(mail.writes[mail.writes.length - 1].values, Object.assign({}, row, {templateId: "", revision: "0"}));
        verify(!item("Save").enabled);
        mail.draftFinished("saveTemplate", "local", {templates: [row], savedId: row.templateId}, "");
        verify(!window.view.unsavedChanges);
        compare(item("Picker").currentText, row.name);
        compare(item("Body").text, row.plainBody);
        verify(item("Body").readOnly);
        item("Edit").click();
        item("Name").text = "Updated";
        item("Body").text = "New body";
        item("Save").click();
        const edit = Object.assign({}, row, {name: "Updated", plainBody: "New body"});
        compare(mail.writes[mail.writes.length - 1].values, edit);
        edit.revision = "9007199254740994";
        mail.draftFinished("saveTemplate", "local", {templates: [edit], savedId: row.templateId}, "");
        item("Delete").click();
        tryCompare(item("Confirm"), "opened", true);
        item("Keep").click();
        compare(mail.writes.length, 3);
        item("Delete").click();
        item("ConfirmAction").click();
        compare(mail.writes[mail.writes.length - 1], {scope: "local", operation: "deleteTemplate",
            values: {templateId: row.templateId, revision: edit.revision}});
        mail.draftFinished("deleteTemplate", "local", {templates: []}, "");
        tryCompare(item("First"), "visible", true);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        verify(!mail.drafts.length);
    }

    function test_templatesConflictsAndDiscard() {
        const window = draftWindow();
        const mail = window.mail;
        const row = templateEntry();
        const dialog = showTemplates(window, [row]);
        const item = name => templateControl(window, name);
        item("Edit").click();
        item("Name").text = "New name";
        item("Save").click();
        mail.draftFinished("saveTemplate", "local", {}, "Duplicate name");
        compare(item("Hint").text, "Duplicate name");
        compare(item("Name").text, "New name");
        item("Name").text = "Copy";
        item("Save").click();
        mail.draftFinished("saveTemplate", "local", {conflict: true}, "Conflict");
        compare(item("Save").text, "Save as new");
        item("Save").click();
        compare(mail.writes[mail.writes.length - 1].values.templateId, "");
        compare(mail.writes[mail.writes.length - 1].values.revision, "0");
        mail.draftFinished("saveTemplate", "local", {}, "Disk full");
        keyClick(Qt.Key_Escape);
        tryCompare(item("Confirm"), "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(item("Confirm"), "visible", false);
        compare(item("Name").text, "Copy");
        item("Cancel").click();
        item("ConfirmAction").click();
        compare(dialog.pending, "templates");
        mail.draftFinished("templates", "local", {templates: [row]}, "");
        item("New").click();
        compare(item("Name").text, "");
        item("Cancel").click();
        compare(item("Body").text, row.plainBody);
        item("Delete").click();
        item("ConfirmAction").click();
        mail.draftFinished("deleteTemplate", "local", {conflict: true}, "Deleted elsewhere");
        verify(!item("Use").visible);
        item("Reload").click();
        mail.draftFinished("templates", "local", {templates: []}, "");
        verify(item("First").visible);
    }

    function test_templatesScopeLoss() {
        const window = draftWindow();
        const mail = window.mail;
        const dialog = showTemplates(window, [templateEntry()]);
        templateControl(window, "Edit").click();
        templateControl(window, "Name").text = "Pending edit";
        templateControl(window, "Save").click();
        mail.profiles = [{profileId: "one", accountName: "Other", draftScope: "other"}];
        tryCompare(dialog, "visible", false);
        mail.draftFinished("saveTemplate", "local", {templates: [templateEntry()]}, "");
        compare(dialog.entries.length, 0);
        compare(templateControl(window, "Body").text, "");
        showTemplates(window, []);
        compare(mail.writes[mail.writes.length - 1].scope, "other");
        verify(templateControl(window, "First").visible);
        mail.available = false;
        tryCompare(dialog, "visible", false);
    }

    function test_templatesUseCurrentSender() {
        const window = draftWindow();
        const mail = window.mail;
        const profile = withSenders(mail.profiles[0], "local-proofs");
        profile.identities[1].signature = {text: "Alex", newMessages: true, placement: "afterQuote", replies: false};
        mail.profiles = [profile];
        window.view.selectLocalDrafts();
        const row = templateEntry();
        const dialog = showTemplates(window, [Object.assign({}, row, {templateId: "other", name: "Other", subject: "Other"}), row]);
        const picker = templateControl(window, "Picker");
        picker.currentIndex = 1;
        picker.activated(1);
        compare(templateControl(window, "Subject").text, row.subject);
        mail.attachmentStore.items = [{name: "unrelated.pdf", id: "other", size: 512}];
        templateControl(window, "Use").click();
        tryCompare(dialog, "visible", false);
        const body = draftControl(window, "Body");
        compare(draftControl(window, "Subject").text, row.subject);
        compare(body.text, row.plainBody + "\n\n-- \nAlex");
        compare(mail.attachmentStore.items.length, 0);
        for (const field of ["To", "Cc", "Bcc"])
            compare(draftControl(window, field).text, "");
        tryVerify(() => mail.drafts.length === 1);
        const draft = mail.drafts[0];
        verify(draft.interrupted);
        compare(draft.identityId, "local-proofs");
        compare(draft.signatureRange.start, row.plainBody.length);
        verify(!draft.templateId && !draft.reply && !draft.bcc);
        draftControl(window, "Identity").activated(0);
        compare(body.text, row.plainBody);
        draftControl(window, "Identity").activated(1);
        compare(body.text, draft.plainBody);
    }

    function test_templatesLimitAndRetry() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const rows = Array.from({length: 64}, (_, i) => Object.assign({}, templateEntry(),
            {name: "Workshop " + i, templateId: String(i)}));
        const dialog = showTemplates(window, rows);
        verify(!templateControl(window, "New").enabled);
        verify(templateControl(window, "Edit").enabled);
        templateControl(window, "Cancel").click();
        draftControl(window, "Templates").click();
        mail.draftFinished("templates", "local", {}, "Unavailable");
        verify(!templateControl(window, "Use").visible);
        templateControl(window, "Reload").click();
        mail.draftFinished("templates", "local", {templates: rows}, "");
        tryCompare(templateControl(window, "Picker"), "count", 64);
        templateControl(window, "Edit").click();
        templateControl(window, "Subject").text = "Private";
        window.view.lifecycleBlocked = true;
        tryCompare(dialog, "visible", false);
        compare(templateControl(window, "Subject").text, "");
    }

    function test_templatesTrackedReply() {
        const block = "\n\n-- \nAlex Rivera";
        const quote = "\n\nOn Friday, Avery wrote:\n> See my private notes.";
        const {window, body, identity} = signatureDraft(false, {
            fresh: "reply", plainBody: block + quote, to: "avery@example.test",
            signatureRange: {start: 0, length: block.length, quote: 0}
        });
        const reply = "Thanks for your question.";
        body.insert(0, reply);
        identity.activated(1);
        compare(body.text, reply + quote + "\n\n-- \nCoastLine\nProofs");
        draftControl(window, "Actions").click();
        tryCompare(draftControl(window, "Menu"), "opened", true);
        const option = draftControl(window, "SaveTemplate");
        verify(waitForRendering(option));
        mouseClick(option);
        const dialog = findChild(window, "emailTemplates");
        tryCompare(dialog, "opened", true);
        compare(templateControl(window, "Body").text, reply);
        templateControl(window, "Cancel").click();
        tryCompare(dialog, "visible", false);
        compare(body.text, reply + quote + "\n\n-- \nCoastLine\nProofs");
    }

    function test_templatesCopyFromDraft() {
        const {window, mail, body} = signatureDraft();
        mail.delaySave = true;
        const row = templateEntry();
        draftControl(window, "To").text = "visitor@example.test";
        draftControl(window, "Cc").text = "studio@example.test";
        draftControl(window, "Bcc").text = "private@example.test";
        draftControl(window, "Subject").text = row.subject;
        body.insert(0, "First");
        const files = mail.attachmentStore;
        files.items = [{name: "private.pdf", id: "receipt", size: 11}];
        files.edited();
        tryVerify(() => mail.writes.length === 1);
        body.remove(0, 5);
        body.insert(0, row.plainBody);
        draftControl(window, "Actions").click();
        tryCompare(draftControl(window, "Menu"), "opened", true);
        const option = draftControl(window, "SaveTemplate");
        verify(waitForRendering(option));
        mouseClick(option);
        mail.acknowledge();
        compare(mail.writes.length, 2);
        mail.acknowledge();
        const dialog = findChild(window, "emailTemplates");
        tryCompare(dialog, "opened", true);
        verify(!window.view.requestClose());
        compare(templateControl(window, "Body").text, row.plainBody);
        templateControl(window, "Name").text = row.name;
        templateControl(window, "Save").click();
        compare(mail.writes[mail.writes.length - 1], {operation: "saveTemplate", scope: "local",
            values: Object.assign({}, row, {templateId: "", revision: "0"})});
        mail.draftFinished("saveTemplate", "local", {templates: [row], savedId: row.templateId}, "");
        tryCompare(dialog, "visible", false);
        compare(body.text, row.plainBody + "\n\n-- \nAlex Rivera");
        compare(files.items.length, 1);
        compare(mail.drafts[0].bcc, "private@example.test");
        compare(mail.drafts.length, 1);
    }

    function test_signatureUntouched() {
        const {window, mail, body} = signatureDraft();
        compare(body.text, "\n\n-- \nAlex Rivera");
        compare(body.cursorPosition, 0);
        verify(!window.view.unsavedChanges);
        wait(750);
        compare(mail.writes.length, 0);
        draftControl(window, "Done").click();
        tryVerify(() => !findChild(window, "emailDraftBody"));
        compare(mail.drafts.length, 0);
    }

    function test_signatureSwitchAndRecovery() {
        const {window, mail, body, identity} = signatureDraft();
        const note = "🎨 Saturday workshop";
        body.insert(0, note);
        identity.activated(1);
        const expected = note + "\n\n-- \nCoastLine\nProofs";
        compare(body.text, expected);
        tryVerify(() => mail.drafts.length === 1);
        compare(mail.drafts[0].plainBody, expected);
        compare(mail.drafts[0].identityId, "local-proofs");
        compare(mail.drafts[0].signatureRange, {start: note.length, length: expected.length - note.length, quote: -1});
        draftControl(window, "Done").click();
        tryVerify(() => !findChild(window, "emailDraftBody"));
        // A preferences change does not rewrite a saved signature.
        const account = mail.profiles[0];
        const senders = account.identities.map(row => Object.assign({}, row, {
            signature: Object.assign({}, row.signature, row.id === "local-proofs" ? {text: "New default"} : {})
        }));
        mail.profiles = [Object.assign({}, account, {identities: senders})];
        const list = draftControl(window, "List");
        tryCompare(list, "count", 1);
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        const reopened = draftControl(window, "Body");
        compare(reopened.text, expected);
        verify(!window.view.unsavedChanges);
        const sender = draftControl(window, "Identity");
        compare(sender.currentIndex, 1);
        sender.activated(0);
        compare(sender.currentIndex, 0);
        compare(reopened.text, note + "\n\n-- \nAlex Rivera");
    }

    function test_signatureReplyPlacement() {
        const block = "\n\n-- \nAlex Rivera";
        const quote = "\n\nOn Friday, Avery wrote:\n> Are we meeting tomorrow?";
        const {body, identity} = signatureDraft(false, {
            fresh: "reply", plainBody: block + quote, to: "avery@example.test",
            signatureRange: {start: 0, length: block.length, quote: 0}
        });
        compare(body.text, block + quote);
        const answer = "Yes, at noon.";
        body.insert(0, answer);
        identity.activated(1);
        compare(body.text, answer + quote + "\n\n-- \nCoastLine\nProofs");
        body.insert(answer.length, " See you then!");
        identity.activated(0);
        compare(body.text, answer + " See you then!" + block + quote);
    }

    function test_signatureExtended() {
        const {body, identity} = signatureDraft();
        body.insert(body.length, "\nAdditional details");
        const extended = body.text;
        identity.activated(1);
        compare(body.text, extended);
    }

    function test_signatureUnmarkedBody() {
        const plainBody = "See you soon\n\n-- \nAlex Rivera";
        const {window, body, identity, toggle} = signatureDraft(true, {plainBody});
        compare(body.text, plainBody);
        toggle.click();
        compare(body.text, plainBody);
        verify(draftControl(window, "Notice").text.includes("already"));
        verify(!window.view.unsavedChanges);
        identity.activated(1);
        compare(body.text, plainBody);
    }

    function test_signatureManualControl() {
        const {body, identity, toggle} = signatureDraft(false);
        compare(body.text, "");
        verify(toggle.visible && toggle.enabled);
        body.insert(0, "See you soon");
        waitForPolish(toggle);
        mouseClick(toggle);
        compare(body.text, "See you soon\n\n-- \nAlex Rivera");
        toggle.click();
        compare(body.text, "See you soon");
        identity.activated(1);
        compare(body.text, "See you soon");
        toggle.click();
        compare(body.text, "See you soon\n\n-- \nCoastLine\nProofs");
    }

    function test_signatureEdited_data() {
        return [{tag: "custom", replacement: "Thanks,\nAlex"}, {tag: "deleted", replacement: ""}];
    }

    function test_signatureEdited(data) {
        const {window, mail, body, identity} = signatureDraft();
        const note = "See you soon";
        body.insert(0, note);
        if (data.replacement) {
            body.remove(body.text.indexOf("Alex Rivera"), body.length);
            body.insert(body.length, data.replacement);
        } else {
            body.remove(note.length, body.length);
        }
        const edited = body.text;
        identity.activated(1);
        compare(body.text, edited);
        draftControl(window, "Done").click();
        tryVerify(() => mail.drafts.length === 1);
        compare(mail.drafts[0].plainBody, edited);
        verify(!mail.drafts[0].signatureRange);
    }

    function test_newDraftIdentitySurvivesAutosaveAndDuplication() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const account = withSenders(mail.profiles[0], "local-proofs");
        mail.profiles = [account];
        window.view.selectLocalDrafts();
        compose(window);
        const identity = draftControl(window, "Identity");
        compare(identity.displayText, "proofs@local.test");
        verify(!window.view.unsavedChanges);
        draftControl(window, "Body").text = "New study";
        tryVerify(() => mail.writes.length === 1);
        compare(mail.writes[0].values.identityId, "local-proofs");
        identity.forceActiveFocus();
        keyClick(Qt.Key_Up);
        verify(window.view.unsavedChanges);
        tryVerify(() => mail.writes.length === 2);
        compare(mail.writes[1].values.identityId, "local-primary");
        mail.profiles = [Object.assign({}, account, {identities: [account.identities[1], account.identities[0]]})];
        compare(identity.displayText, "primary@local.test");
        keyClick(Qt.Key_D, Qt.ControlModifier);
        tryCompare(draftControl(window, "Title"), "text", "Draft copy");
        compare(mail.writes[mail.writes.length - 1].operation, "duplicate");
        compare(mail.writes[mail.writes.length - 1].values.identityId, "local-primary");
        compare(mail.drafts[0].identityId, "local-primary");
    }

    function test_recoveredIdentityPreservesRemovedAddress() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const account = withSenders(mail.profiles[0]);
        mail.profiles = [account];
        window.view.selectLocalDrafts();
        const list = draftRows(window, 1);
        Object.assign(mail.drafts[0], {identityId: "retired", identityAddress: "retired@example.test"});
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        const identity = draftControl(window, "Identity");
        compare(identity.displayText, "retired@example.test");
        compare(identity.currentIndex, -1);
        verify(draftControl(window, "Notice").text.includes("From address is unavailable"));
        draftControl(window, "Body").text = "Keep working";
        tryVerify(() => mail.writes.length === 1);
        compare(mail.writes[0].values.identityId, "retired");
        identity.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(identity.displayText, "primary@local.test");
        verify(!draftControl(window, "Notice").text.includes("From address is unavailable"));
        draftControl(window, "Done").click();
        compare(mail.writes[1].values.identityId, "local-primary");
    }

    function test_reopenedUnpinnedDraftKeepsAccountFallback() {
        const window = draftWindow();
        const mail = window.mail;
        mail.profiles = [withSenders(mail.profiles[0])];
        window.view.selectLocalDrafts();
        const list = draftRows(window, 1);
        list.forceActiveFocus();
        keyClick(Qt.Key_Return);
        tryVerify(() => !!findChild(window, "emailDraftBody"));
        compare(draftControl(window, "Identity").currentIndex, -1);
        draftControl(window, "Body").text = "Keep unpinned";
        draftControl(window, "Done").click();
        verify(!("identityId" in mail.writes[0].values));
    }

    function graphProfile(profile, ready) {
        const primary = {id: "primary", address: "primary@example.test", preferred: true};
        return Object.assign({}, profile, {syncEligible: true, sendingProvider: "Microsoft",
            identityState: ready ? "ready" : "unavailable", identities: ready ? [primary] : [],
            suggestedIdentityId: ready ? primary.id : "", defaultIdentityId: ""});
    }

    function test_graphPrimaryAddressAndRecoveryHelp() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const profile = mail.profiles[0];
        mail.profiles = [graphProfile(profile, false)];
        window.view.selectLocalDrafts();
        tryCompare(window.view, "showDrafts", true);
        compose(window);
        const notice = draftControl(window, "Notice");
        verify(notice.text.includes("Reauthorize Email"));
        const sender = draftControl(window, "Identity");
        verify(!sender.visible);
        mail.profiles = [graphProfile(profile, true)];
        tryCompare(sender, "visible", true);
        compare(sender.displayText, "primary@example.test");
        verify(!notice.text.includes("Reauthorize Email"));
        draftControl(window, "Body").text = "Proof";
        draftControl(window, "Done").click();
        tryVerify(() => mail.writes.length === 1);
        compare(mail.writes[0].values.identityId, "primary");
        verify(!("identityAddress" in mail.writes[0].values));
    }

    function test_graphPreferencesShowOneVerifiedPrimaryAddress() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const profile = mail.profiles[0];
        mail.profiles = [graphProfile(profile, false)];
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const info = () => findChild(dialog.contentItem, "emailDefaultIdentityInfo-0");
        tryVerify(() => !!info()?.visible);
        verify(info().text.includes("Reauthorize Email"));
        mail.profiles = [graphProfile(profile, true)];
        tryVerify(() => !!info()?.text.includes("primary@example.test"));
        verify(!findChild(dialog.contentItem, "emailDefaultIdentity-0").visible);
        verify(!dialog.dirty);
    }

    function test_smtpPrimaryAddress_data() {
        return submissionProviders().filter(row => row.tag === "smtp" || row.tag === "bridge");
    }

    function test_smtpPrimaryAddress(data) {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const profile = mail.profiles[0];
        const account = ready => Object.assign({}, graphProfile(profile, ready), {sendingProvider: data.provider});
        mail.profiles = [account(false)];
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const info = () => findChild(dialog.contentItem, "emailDefaultIdentityInfo-0");
        tryVerify(() => !!info()?.visible);
        verify(info().text.includes(data.tag === "bridge" ? "Proton Mail Bridge" : "full email address"));
        mail.profiles = [account(true)];
        tryVerify(() => !!info()?.text.includes("primary@example.test"));
        verify(!findChild(dialog.contentItem, "emailDefaultIdentity-0").visible);
        verify(!dialog.dirty);
    }

    function test_lateIdentityDirectoryAppliesOnceToNewDraft() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const account = mail.profiles[0];
        window.view.selectLocalDrafts();
        compose(window);
        const identity = draftControl(window, "Identity");
        verify(!identity.visible);
        mail.profiles = [withSenders(account, "local-proofs")];
        tryCompare(identity, "visible", true);
        compare(identity.displayText, "proofs@local.test");
        mail.profiles = [withSenders(account, "local-primary")];
        compare(identity.displayText, "proofs@local.test");
        verify(!window.view.unsavedChanges);
        draftControl(window, "Done").click();
        compare(mail.writes.length, 0);
    }

    function test_replyAllUsesExplicitScopeAndSavesEdits() {
        const window = replyWindow({width: 900, height: 600});
        const mail = window.mail;
        const [personal, studio] = mail.profiles;
        mail.profiles = [studio, personal, {profileId: "all", accountName: "All", unified: true,
            syncEligible: true}, {profileId: "disabled", draftScope: "paused", syncEligible: false}];
        const reader = findChild(window, "emailWideReader");
        const button = findChild(reader, "emailRespond-replyAll");
        verify(button.visible && button.enabled);
        keyClick(Qt.Key_R, Qt.ControlModifier | Qt.ShiftModifier);
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.operation, "replyAll");
        const account = findChild(dialog, "emailReplyFrom");
        compare(account.count, 2);
        compare(account.currentIndex, 1);
        compare(account.displayText, "CoastLine");
        keyClick(Qt.Key_Up);
        compare(account.displayText, "Studio");
        mail.profiles = [personal, studio];
        tryCompare(account, "currentIndex", 1);
        compare(account.displayText, "Studio");
        verify(!findChild(dialog.contentItem, "emailForwardFile-0"));
        const create = findChild(dialog, "emailReplyCreate");
        create.click();
        verify(!create.enabled && !account.enabled && !button.enabled);
        verify(!window.view.requestClose() && !window.view.canOpenMessage);
        compare(mail.writes.length, 1);
        const request = mail.writes[0];
        compare(request.operation, "replyAll");
        compare(request.scope, "studio");
        compare(Object.keys(request.values).sort().join(), "fileIds,messageId");
        compare(request.values.fileIds.length, 0);
        compare(request.values.messageId, "message-1");
        const draft = {draftId: "reply-1", revision: "1", interrupted: true,
            subject: "Re: Design notes", to: "avery@example.test", cc: "morgan@example.test",
            bcc: "", plainBody: "\n\nAvery wrote:\n> Here are the files."};
        mail.draftFinished("replyAll", "personal", draft, "");
        verify(!findChild(window, "emailDraftBody"));
        mail.draftFinished("replyAll", "studio", draft, "");
        tryCompare(dialog, "visible", false);
        compare(window.view.selectedProfileId, "profile-2");
        compare(mail.requestedProfileId, "profile-2");
        compare(draftControl(window, "From").text, "From  Studio");
        compare(draftControl(window, "Title").text, "Reply All");
        compare(draftControl(window, "To").text, draft.to);
        compare(draftControl(window, "Cc").text, draft.cc);
        compare(draftControl(window, "Bcc").text, "");
        compare(findChild(window, "emailSaveStatus").text, "Saved locally");
        const body = draftControl(window, "Body");
        tryCompare(body, "activeFocus", true);
        compare(body.text, draft.plainBody);
        compare(body.cursorPosition, 0);
        keyClick(Qt.Key_Y);
        tryVerify(() => mail.writes.length === 2);
        compare(mail.writes[1].scope, "studio");
        compare(mail.writes[1].values.interrupted, true);
        compare(mail.writes[1].values.plainBody, "y" + draft.plainBody);
        compare(mail.writes[1].values.bcc, "");
        draftControl(window, "Done").click();
        tryCompare(draftControl(window, "List"), "count", 1);
        verify(!mail.drafts[0].interrupted);
    }

    function test_replyFromUnifiedInboxWithoutReplyAddress() {
        const window = openWindow({width: 480, height: 520}, false);
        const mail = window.mail;
        const all = {profileId: "all", accountName: "All Inboxes", syncEligible: true, unified: true};
        mail.profiles = [all].concat(sampleProfiles().map(row => Object.assign({}, row,
            {syncEligible: true, draftScope: row.profileId})));
        mail.folders = [{profileId: "all", folderId: "inbox", role: "inbox", name: "All Inboxes"}];
        mail.messages = [Object.assign({}, sampleMessages()[0], {profileId: "all", folderId: "inbox",
            senderName: "", senderAddress: "", accountName: "Studio", metadataOnly: true})];
        tryCompare(window.view, "selectedFolderId", "inbox");
        window.view.selectMessage("message-1");
        mail.reading = {messageId: "message-1", state: "no-plain-text", sourceScope: "profile-2", replyReady: true};
        const reader = findChild(window, "emailCompactReader");
        findChild(reader, "emailRespond-reply").click();
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailReplyFrom").displayText, "Studio");
        findChild(dialog, "emailReplyCreate").click();
        compare(mail.writes[0].scope, "profile-2");
        mail.draftFinished("reply", "profile-2", {draftId: "r", revision: "1", interrupted: true,
            to: "", cc: "", bcc: "", subject: "Re: Design notes", plainBody: "\n\nOriginal message"}, "");
        tryCompare(window.view, "selectedProfileId", "profile-2");
        tryCompare(draftControl(window, "ToInput"), "activeFocus", true);
        verify(draftControl(window, "Notice").text.includes("No reply address"));
        compare(draftControl(window, "To").text, "");
        compare(draftControl(window, "Body").text, "\n\nOriginal message");
    }

    function test_replyRequiresCurrentHeadersAndAccount() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        const reader = findChild(window, "emailCompactReader");
        const button = findChild(reader, "emailRespond-reply");
        const loaded = mail.reading;
        mail.reading = {messageId: loaded.messageId, state: "loaded", plainText: loaded.plainText};
        verify(!button.visible && findChild(reader, "emailReplySyncNotice").visible);
        mail.reading = Object.assign({}, loaded, {state: "cached"});
        button.click();
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.operation, "reply");
        const create = findChild(dialog, "emailReplyCreate");
        create.click();
        const profiles = mail.profiles;
        mail.profiles = [Object.assign({}, profiles[0], {draftScope: "replaced"}), profiles[1]];
        mail.draftFinished("reply", "personal", {draftId: "reply-1", revision: "1"}, "");
        verify(!create.enabled && !findChild(window, "emailDraftBody"));
        compare(findChild(dialog, "emailReplyFrom").currentIndex, -1);
        verify(findChild(dialog, "emailReplyStatus").text.includes("Account access changed"));
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(mail.writes.length, 1);
    }

    function test_forwardWithoutFilesSurvivesResize() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        window.preferences.readingPane = "hidden";
        mail.reading = Object.assign({}, mail.reading, {attachments: Array.from({length: 10}, (_, i) =>
            ({id: "item-" + i, name: "file-" + i + ".txt", size: 500, downloadable: true, mimeType: "text/plain"}))});
        keyClick(Qt.Key_F, Qt.ControlModifier | Qt.ShiftModifier);
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        const create = findChild(dialog, "emailReplyCreate");
        waitForRendering(create);
        verify(create.mapToItem(window.contentItem, 0, create.height).y <= window.height);
        window.width = 1000;
        tryCompare(window.view, "compact", false);
        const separate = findChild(window, "emailReadingDialog");
        verify(dialog.visible && !separate.visible);
        keyClick(Qt.Key_Escape);
        tryCompare(separate, "opened", true);
        findChild(findChild(window, "emailDialogReader"), "emailRespond-forward").click();
        tryCompare(dialog, "opened", true);
        create.click();
        compare(mail.writes[0].values.fileIds.length, 0);
        verify(window.view.unsavedChanges);
        mail.draftFinished("forward", "personal", {}, "Couldn’t create draft");
        verify(!window.view.unsavedChanges && create.enabled);
        compare(mail.downloads.length, 0);
        compare(mail.writes.length, 1);
    }

    function test_forwardChoosesFilesAndWaitsForCommit() {
        const window = replyWindow({width: 1024, height: 740}, true);
        const mail = window.mail;
        const reader = findChild(window, "emailDialogReader");
        const button = findChild(reader, "emailRespond-forward");
        mail.reading = Object.assign({}, mail.reading, {attachments: mail.reading.attachments.concat(
            {id: "big", name: "large.zip", size: 28000000, downloadable: false})});
        button.click();
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.operation, "forward");
        const pdf = findChild(dialog.contentItem, "emailForwardFile-0");
        const photo = findChild(dialog.contentItem, "emailForwardFile-1");
        verify(!pdf.checked && !photo.checked && !findChild(dialog.contentItem, "emailForwardFile-2").enabled);
        compare(findChild(dialog.contentItem, "emailForwardName-0").textFormat, Text.PlainText);
        pdf.forceActiveFocus();
        keyClick(Qt.Key_Space);
        verify(pdf.checked);
        findChild(dialog, "emailReplyCancel").click();
        compare(mail.writes.length, 0);
        button.click();
        tryCompare(dialog, "opened", true);
        verify(!findChild(dialog.contentItem, "emailForwardFile-0").checked);
        const chosen = findChild(dialog.contentItem, "emailForwardFile-1");
        chosen.click();
        const create = findChild(dialog, "emailReplyCreate");
        create.click();
        compare(mail.writes[0].operation, "forward");
        compare(mail.writes[0].values.fileIds.join(), "photo");
        mail.transfer = {id: "photo", state: "downloading", progress: 62, index: 1, total: 1};
        compare(findChild(dialog, "emailReplyProgress").value, 0.62);
        verify(!chosen.enabled && !create.enabled);
        keyClick(Qt.Key_Escape);
        verify(dialog.opened);
        findChild(dialog, "emailReplyCancel").click();
        compare(mail.transfer.state, "cancelled");
        mail.draftFinished("forward", "personal", {}, "Download cancelled.");
        verify(create.enabled && chosen.checked);
        compare(findChild(dialog, "emailReplyStatus").text, "Download cancelled.");
        create.click();
        compare(mail.writes[1].values.fileIds.join(), "photo");
        mail.attachmentStore.items = [mail.reading.attachments[1]];
        mail.draftFinished("forward", "personal", {draftId: "fwd-1", revision: "1", interrupted: true,
            to: "", cc: "", bcc: "", subject: "Fwd: Design notes", plainBody: "\n\nForwarded message\nHere are the files."}, "");
        tryVerify(() => !dialog.visible && !findChild(window, "emailReadingDialog").visible);
        compare(draftControl(window, "Title").text, "Forward");
        tryCompare(draftControl(window, "ToInput"), "activeFocus", true);
        compare(mail.attachmentStore.items.length, 1);
        compare(mail.attachmentStore.items[0].id, "photo");
    }

    function test_reviewDestinationsBeforeLeavingMail() {
        const window = receivedWindow({width: 480, height: 480});
        const mail = window.mail;
        const links = [
            {label: "<b>Other.test</b>", host: "example.test", url: "https://example.test/",
             warning: "The link text names a different site.", canOpen: false},
            {label: "Project", host: "example.test", url: "https://example.test/read", canOpen: true}
        ];
        mail.reading = Object.assign({}, mail.reading, {links});
        const button = findChild(window, "emailReviewLinks");
        tryCompare(button, "visible", true);
        button.click();
        const dialog = findChild(window, "emailLinkReview");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailLinkLabel").textFormat, Text.PlainText);
        compare(findChild(dialog, "emailLinkWarning").text, links[0].warning);
        const open = findChild(dialog, "emailLinkOpen");
        verify(!open.enabled);
        keyClick(Qt.Key_Right);
        tryCompare(open, "enabled", true);
        compare(findChild(dialog, "emailLinkDestination").text, links[1].url);
        compare(mail.linkRequests.length, 0);
        open.click();
        tryCompare(findChild(dialog, "emailLinkError"), "visible", true);
        compare(mail.linkRequests[0], ["message-1", 1, links[1].url]);
        mail.browserAvailable = true;
        open.click();
        tryCompare(dialog, "visible", false);
        compare(mail.linkRequests.length, 2);
        button.click();
        tryCompare(dialog, "opened", true);
        mail.reading = Object.assign({}, mail.reading, {links: links.slice(1)});
        tryCompare(dialog, "visible", false);
        compare(mail.linkRequests.length, 2);
        button.click();
        tryCompare(dialog, "opened", true);
        mail.reading = {};
        tryCompare(dialog, "visible", false);
        compare(mail.linkRequests.length, 2);
    }

    function test_calendarSuggestion_data() {
        return [{tag: "wide", width: 900}, {tag: "compact", width: 480}, {tag: "dialog", width: 1160}];
    }

    function test_calendarSuggestion(data) {
        const window = receivedWindow({width: data.width, height: 480}, data.tag === "dialog");
        const mail = window.mail;
        const reader = findChild(window, data.tag === "dialog" ? "emailDialogReader"
            : window.view.compact ? "emailCompactReader" : "emailWideReader");
        const field = name => findChild(reader, "emailCalendarSuggestion" + name);
        verify(!field("").visible);
        const calendarSuggestion = {title: "<b>Saturday workshop</b>", location: "42 Main St, Detroit",
            when: "January 16, 2027 · 10:00 AM – 11:00 AM EST", estimatedEnd: true, external: false};
        const reading = {messageId: "message-1", state: "loaded", calendarEligible: true, calendarSuggestion,
            plainText: "Your registration is confirmed."};
        const status = findChild(reader, "emailCalendarStatus");
        const automatic = Object.assign({}, reading, {calendarSuggestion: null, calendarBusy: true,
            calendarStatus: "Checking the local calendar…"});
        for (const values of [{messageId: "previous"}, {state: "loading"}, {state: "unavailable"}, {calendarEligible: false}]) {
            mail.reading = Object.assign({}, reading, values);
            verify(!field("").visible);
            mail.reading = Object.assign({}, automatic, values);
            verify(!status.visible);
        }
        mail.reading = automatic;
        verify(status.visible && !field("").visible);
        compare(status.text, automatic.calendarStatus);
        window.view.lifecycleBlocked = true;
        verify(!status.visible);
        window.view.lifecycleBlocked = false;
        mail.reading = Object.assign({}, automatic, {calendarBusy: false, state: "cached", calendarStatus: "Added to the local calendar."});
        compare(status.text, "Added to the local calendar.");
        compare(status.textFormat, Text.PlainText);
        mail.reading = Object.assign({}, automatic, {calendarSuggestion});
        const add = field("Add");
        verify(!status.visible && add.visible && !add.enabled);
        compare(add.text, "Checking…");
        mail.reading = reading;
        tryVerify(() => add.visible && add.enabled);
        compare(field("Title").textFormat, Text.PlainText);
        compare(field("Title").text, calendarSuggestion.title);
        compare(field("Time").text, calendarSuggestion.when);
        compare(field("Location").textFormat, Text.PlainText);
        compare(field("Actions").destination, calendarSuggestion.location);
        verify(field("Actions").visible && field("Estimate").visible);
        compare(add.text, "Add to Calendar");
        for (const [action, added, expected] of [["cancel", true, "Review Cancellation"],
                ["update", false, "Review Changes"], ["", true, "View Event"]]) {
            mail.reading = Object.assign({}, reading, {calendarSuggestion: Object.assign({}, calendarSuggestion, {action, added})});
            compare(add.text, expected);
        }
        mail.reading = reading;
        compare(mail.calendarRequests.length, 0);
        window.view.lifecycleBlocked = true;
        verify(!add.enabled && !field("Dismiss").enabled && !field("Actions").enabled);
        reader.calendarRequested("message-1", false);
        window.view.lifecycleBlocked = false;
        reader.calendarRequested("previous", false);
        compare(mail.calendarRequests.length, 0);
        add.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(mail.calendarRequests, [["review", "message-1"]]);
        verify(!add.enabled && !field("Dismiss").enabled);
        compare(add.text, "Opening…");
        mail.reading = Object.assign({}, reading, {state: "cached", calendarError: "Calendar unavailable",
            calendarSuggestion: Object.assign({}, calendarSuggestion, {external: true, estimatedEnd: false, location: ""})});
        tryVerify(() => add.enabled && field("Error").visible);
        compare(add.text, "Open in Default Calendar");
        verify(!field("Actions").visible && !field("Estimate").visible);
        compare(field("Error").text, "Calendar unavailable");
        field("Dismiss").click();
        compare(mail.calendarRequests, [["review", "message-1"], ["dismiss", "message-1"]]);
        verify(!field("").visible);
        compare(findChild(reader, "emailBody").text, reading.plainText);
    }

    function rsvpWindow(single, separate = false) {
        const window = replyWindow({width: separate ? 1160 : 480, height: 500}, separate);
        const mail = window.mail;
        mail.profiles = mail.profiles.map(row => withSenders(row));
        mail.invitationIdentities = mail.profiles[0].identities.slice(single ? 1 : 0);
        const file = {id: "calendar", mimeType: "text/calendar", name: "invite.ics", downloadable: true, size: 280};
        mail.reading = Object.assign({}, mail.reading, {calendarEligible: true, attachments: [file]});
        mail.receivedStore.items = [file];
        const panel = findChild(window, "emailReceivedAttachments");
        const preview = findChild(panel, "emailReceivedPreview-0");
        tryVerify(() => preview.visible && preview.enabled);
        preview.click();
        const viewer = findChild(panel, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        return {window, mail, viewer, dialog: findChild(window, "emailRsvpDialog")};
    }

    function test_calendarReply_data() {
        return ["accept", "tentative", "decline"].map(decision => ({tag: decision, decision}));
    }

    function test_calendarReply(data) {
        const single = data.decision === "decline";
        const {window, mail, viewer, dialog} = rsvpWindow(single, data.decision === "tentative");
        const action = findChild(viewer, "emailInvitation-" + data.decision);
        tryVerify(() => action.visible && action.enabled);
        action.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailRsvpTitle").textFormat, Text.PlainText);
        compare(findChild(dialog, "emailRsvpTitle").text, "<b>Workshop</b>");
        verify(findChild(dialog, "emailRsvpOrganizer").text.includes("team@example.test"));
        const identity = findChild(dialog, "emailRsvpIdentity");
        const create = findChild(dialog, "emailRsvpCreate");
        if (single) {
            verify(!identity.enabled);
        } else {
            verify(!create.enabled && identity.enabled);
            identity.activated(1);
        }
        compare(identity.displayText, "proofs@personal.test");
        compare(mail.calendarReplyRequests.length, 0);
        verify(create.enabled);
        create.click();
        compare(mail.calendarReplyRequests, [{fileId: "calendar", identityId: "personal-proofs", decision: data.decision}]);
        verify(!create.enabled && !findChild(dialog, "emailRsvpCancel").enabled);
        verify(!findChild(viewer, "emailAttachmentClose").enabled);
        verify(!window.view.requestClose());
        keyClick(Qt.Key_Escape);
        verify(dialog.opened && viewer.opened);
        mail.draftFinished("calendarReply", "studio", {}, "Other account");
        verify(dialog.saving);
        mail.draftFinished("calendarReply", "", {}, "Unable to prepare reply");
        tryVerify(() => create.enabled && findChild(dialog, "emailRsvpError").visible);
        compare(findChild(dialog, "emailRsvpError").text, "Unable to prepare reply");
        create.click();
        compare(mail.calendarReplyRequests.length, 2);
        compare(mail.receivedStore.eventRequest, "");
        compare(mail.receivedStore.dayRequests, 0);
        mail.draftFinished("calendarReply", "personal", {draftId: "rsvp", revision: "1", interrupted: true,
            identityId: "personal-proofs", identityAddress: "proofs@personal.test", to: "team@example.test",
            cc: "", bcc: "", subject: "Workshop response", plainBody: "Meeting reply"}, "");
        tryCompare(dialog, "visible", false);
        compare(window.view.selectedProfileId, "profile-1");
        compare(draftControl(window, "Identity").displayText, "proofs@personal.test");
        compare(draftControl(window, "To").text, "team@example.test");
        compare(draftControl(window, "Body").text, "Meeting reply");
        compare(mail.sendConfirmations, 0);
    }

    function test_calendarReplyLosesAuthorization() {
        const {window, mail, viewer, dialog} = rsvpWindow(true);
        const choice = findChild(viewer, "emailInvitation-accept");
        tryVerify(() => choice.visible && choice.enabled);
        choice.click();
        tryCompare(dialog, "opened", true);
        const create = findChild(dialog, "emailRsvpCreate");
        const original = mail.profiles;
        mail.profiles = [Object.assign({}, original[0], {identities: [original[0].identities[0]]}), original[1]];
        verify(!create.enabled);
        mail.profiles = original;
        tryCompare(create, "enabled", true);
        create.click();
        mail.profiles = [Object.assign({}, original[0], {draftScope: "replacement"}), original[1]];
        mail.draftFinished("calendarReply", "personal", {draftId: "rsvp", identityId: "personal-proofs"}, "");
        verify(findChild(dialog, "emailRsvpError").text.includes("Account access changed"));
        verify(!create.enabled && !findChild(window, "emailDraftBody"));
        findChild(dialog, "emailRsvpCancel").click();
        tryCompare(dialog, "visible", false);
        compare(mail.calendarReplyRequests.length, 1);
    }

    function test_receivedInvitationIsExplicit() {
        const window = receivedWindow({width: 480, height: 480});
        const mail = window.mail;
        const file = {id: "calendar", mimeType: "text/calendar", name: "invite.ics", downloadable: true, size: 206};
        mail.reading = Object.assign({}, mail.reading, {calendarEligible: true, attachments: [file]});
        const store = mail.receivedStore;
        store.items = [file];
        const panel = findChild(window, "emailReceivedAttachments");
        const preview = findChild(panel, "emailReceivedPreview-0");
        preview.click();
        const viewer = findChild(panel, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        compare(store.dayRequests, 0);
        compare(store.eventRequest, "");
        verify(!findChild(viewer, "emailInvitation-accept").visible);
        const add = findChild(viewer, "emailInvitationAdd");
        verify(add.visible && add.enabled);
        add.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(store.eventRequest, "calendar");
        const title = findChild(viewer, "emailInvitationTitle");
        compare(title.textFormat, Text.PlainText);
        compare(title.text, "<b>Workshop</b>");
        const open = findChild(viewer, "emailInvitationOpenDay");
        verify(open.visible && open.enabled);
        open.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(store.dayRequests, 1);
        store.calendarBusy = true;
        verify(!open.enabled);
        store.calendarBusy = false;
        store.calendarError = "Calendar unavailable";
        tryCompare(findChild(viewer, "emailInvitationError"), "text", "Calendar unavailable");
        verify(findChild(viewer, "emailAttachmentSaveAs").enabled);
        store.previewReady(file.id, {kind: "calendar", date: "", time: "Unresolved local time"});
        verify(!open.enabled);
        keyClick(Qt.Key_Escape);
        tryCompare(viewer, "opened", false);
        compare(store.dayRequests, 1);
    }

    function test_receivedDownloadAndPreview() {
        const window = receivedWindow({width: 900, height: 600});
        const mail = window.mail;
        const panel = findChild(window, "emailReceivedAttachments");
        const download = findChild(panel, "emailReceivedDownload-0");
        const preview = findChild(panel, "emailReceivedPreview-0");
        const progress = findChild(panel, "emailReceivedProgress-0");
        const status = findChild(panel, "emailReceivedStatus-0");
        const name = findChild(panel, "emailReceivedName-0");
        compare(name.textFormat, Text.PlainText);
        compare(name.text, "<b>notes</b>.pdf");
        verify(findChild(panel, "emailReceivedDetail-1").text.includes("encoded"));
        compare(mail.downloads.length, 0);
        verify(download.enabled && !preview.visible && !progress.visible);
        download.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(mail.downloads.join(), "pdf");
        verify(progress.visible && progress.indeterminate);
        verify(!findChild(panel, "emailReceivedDownload-1").enabled);
        verify(!findChild(window, "emailRefresh").enabled && !window.view.canOpenMessage);
        mail.transfer = {id: "pdf", state: "downloading", progress: 45};
        compare(progress.value, 0.45);
        verify(status.text.includes("45%"));
        compare(download.text, "Cancel");
        download.click();
        compare(mail.transfer.state, "cancelled");
        verify(!progress.visible && status.text.includes("cancelled"));
        compare(download.text, "Retry");
        download.click();
        mail.transfer = {id: "pdf", state: "failed"};
        verify(status.text.includes("try again"));
        compare(download.text, "Retry");
        download.click();
        compare(mail.downloads.length, 3);
        mail.receivedStore.items = [mail.reading.attachments[0]];
        mail.transfer = {id: "pdf", state: "ready"};
        verify(!download.visible && preview.visible && preview.enabled);
        compare(mail.attachmentStore.items.length, 0);
        const viewer = findChild(panel, "emailAttachmentDialog");
        verify(!viewer.visible);
        preview.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(viewer, "opened", true);
        verify(!window.view.requestClose());
        keyClick(Qt.Key_PageDown);
        compare(viewer.page, 1);
        keyClick(Qt.Key_Escape);
        tryCompare(preview, "activeFocus", true);
        findChild(panel, "emailReceivedRelease-0").click();
        compare(mail.receivedStore.items.length, 0);
        verify(download.visible && download.enabled && !preview.visible);
        download.click();
        window.view.lifecycleBlocked = true;
        compare(mail.transfer.state, "cancelled");
        tryVerify(() => !findChild(window, "emailReceivedAttachments"));
    }

    function test_inlinePreviewFollowsExplicitLocalCopy() {
        const window = receivedWindow({width: 1096, height: 634});
        const mail = window.mail;
        const panel = findChild(window, "emailReceivedAttachments");
        const image = findChild(panel, "emailReceivedImage-1");
        verify(!image.visible);
        mail.receivedStore.items = [mail.reading.attachments[1]];
        verify(!image.visible);
        findChild(panel, "emailReceivedPreview-1").click();
        const viewer = findChild(panel, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(viewer, "visible", false);
        tryCompare(image, "status", Image.Ready);
        verify(image.visible && !image.cache);
        findChild(panel, "emailReceivedRelease-1").click();
        verify(!image.visible);
        compare(image.source.toString(), "");
        compare(mail.downloads.length, 0);
    }

    function test_receivedImageAndSelectionChanges() {
        const window = receivedWindow({width: 480, height: 480});
        const mail = window.mail;
        const reading = Object.assign({}, mail.reading, {plainText: "Long message.\n".repeat(80)});
        mail.reading = reading;
        mail.receivedStore.items = [reading.attachments[1]];
        window.view.selectMessage("message-1");
        compare(mail.receivedStore.items.length, 1);
        const panel = findChild(window, "emailReceivedAttachments");
        const preview = findChild(panel, "emailReceivedPreview-1");
        const scroll = findChild(window, "emailReaderScroll").contentItem;
        tryVerify(() => scroll.contentHeight > 1500 && preview.width > 10);
        const jump = findChild(window, "emailJumpAttachments");
        verify(jump.visible);
        jump.click();
        verify(scroll.contentY > 1000);
        scroll.contentY = 0;
        preview.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => scroll.contentY > 0);
        keyClick(Qt.Key_Return);
        const image = findChild(panel, "emailAttachmentImage");
        tryCompare(image, "status", Image.Ready);
        verify(image.visible && !image.cache);
        window.view.selectMessage("message-2");
        tryVerify(() => !findChild(window, "emailReceivedAttachments"));
        verify(!window.view.attachmentModal);
        compare(mail.receivedStore.items.length, 0);
        for (let i = 0; i < 12; ++i) {
            window.view.selectMessage("message-1");
            mail.reading = reading;
            const current = findChild(window, "emailReceivedAttachments");
            verify(current !== null);
            findChild(current, "emailReceivedSaveAll").click();
            window.view.selectMessage("message-2");
            tryVerify(() => !findChild(window, "emailReceivedAttachments"));
        }
        verify(window.view.canClose && !window.view.attachmentModal);
        compare(mail.downloads.length, 0);
    }

    function test_receivedWarningReview() {
        const window = receivedWindow({width: 480, height: 480});
        const mail = window.mail;
        const files = mail.receivedStore;
        const panel = findChild(window, "emailReceivedAttachments");
        const picker = findChild(panel, "emailAttachmentSaveFile");
        const review = findChild(panel, "emailAttachmentWarnings");
        const warning = "The file contents do not match the filename.";
        files.items = [Object.assign({}, mail.reading.attachments[0], {warning}), mail.reading.attachments[1]];
        compare(findChild(panel, "emailReceivedWarning-0").text, warning);
        verify(!findChild(panel, "emailReceivedWarning-1").visible);
        findChild(panel, "emailReceivedSave-0").click();
        tryCompare(review, "opened", true);
        tryCompare(findChild(review, "emailAttachmentWarningCancel"), "activeFocus", true);
        verify(!picker.visible && !window.view.canClose);
        const name = findChild(review.contentItem, "emailAttachmentWarningName-0");
        compare(name.textFormat, Text.PlainText);
        compare(name.text, "<b>notes</b>.pdf");
        compare(findChild(review.contentItem, "emailAttachmentWarningReason-0").text, warning);
        keyClick(Qt.Key_Escape);
        tryCompare(review, "visible", false);
        verify(!picker.visible && !files.exporting);
        findChild(panel, "emailReceivedPreview-0").click();
        const viewer = findChild(panel, "emailAttachmentDialog");
        tryCompare(viewer, "opened", true);
        compare(findChild(viewer, "emailAttachmentWarning").text, warning);
        keyClick(Qt.Key_S, Qt.ControlModifier);
        tryCompare(review, "opened", true);
        verify(!picker.visible);
        const proceed = findChild(review, "emailAttachmentWarningContinue");
        proceed.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(picker, "visible", true);
        picker.accept();
        window.requestActivate();
        const conflict = findChild(panel, "emailAttachmentConflict");
        tryCompare(conflict, "opened", true);
        compare(files.selectedId, "pdf");
        keyClick(Qt.Key_Escape);
        tryCompare(conflict, "visible", false);
        tryCompare(findChild(viewer, "emailAttachmentSaveAs"), "activeFocus", true);
        keyClick(Qt.Key_Escape);
        tryCompare(viewer, "visible", false);
        findChild(panel, "emailReceivedSave-1").click();
        tryCompare(picker, "visible", true);
        verify(!review.visible);
        picker.reject();
        window.requestActivate();
    }

    function test_receivedWarningBatch() {
        const window = receivedWindow({}, true);
        const mail = window.mail;
        const files = mail.receivedStore;
        const panel = findChild(window, "emailReceivedAttachments");
        const button = findChild(panel, "emailReceivedSaveAll");
        const folder = findChild(panel, "emailAttachmentSaveFolder");
        const review = findChild(panel, "emailAttachmentWarnings");
        button.click();
        tryCompare(findChild(panel, "emailReceivedConfirm"), "opened", true);
        findChild(window, "emailReceivedDownloadBatch").click();
        files.items = mail.reading.attachments.map(file => Object.assign({}, file, {warning: "Unexpected contents"}));
        mail.transfer = {id: "photo", state: "ready", all: true};
        tryCompare(review, "opened", true);
        compare(review.warnings.length, 2);
        verify(!folder.visible);
        files.items = [files.items[0], mail.reading.attachments[1]];
        tryCompare(review, "visible", false);
        verify(!folder.visible && !files.exporting);
        button.click();
        tryCompare(review, "opened", true);
        compare(review.warnings.length, 1);
        folder.currentFolder = Qt.resolvedUrl(".");
        findChild(review, "emailAttachmentWarningContinue").click();
        tryCompare(folder, "visible", true);
        files.items = [];
        tryCompare(folder, "visible", false);
        window.requestActivate();
        verify(!files.exporting && !findChild(panel, "emailAttachmentConflict").visible);
    }

    function test_receivedSaveAll() {
        const window = receivedWindow({}, true);
        const mail = window.mail;
        const files = mail.receivedStore;
        const panel = findChild(window, "emailReceivedAttachments");
        const button = findChild(panel, "emailReceivedSaveAll");
        const confirm = findChild(panel, "emailReceivedConfirm");
        const folder = findChild(panel, "emailAttachmentSaveFolder");
        const conflict = findChild(panel, "emailAttachmentConflict");
        button.click();
        tryCompare(confirm, "opened", true);
        compare(mail.downloads.length, 0);
        verify(!window.view.requestClose());
        keyClick(Qt.Key_Escape);
        tryCompare(confirm, "visible", false);
        compare(mail.downloads.length, 0);
        button.click();
        findChild(window, "emailReceivedDownloadBatch").click();
        compare(mail.downloads.join(), "all");
        verify(findChild(panel, "emailReceivedStatus-0").text.includes("1 of 2"));
        verify(button.enabled && button.text === "Cancel");
        findChild(panel, "emailReceivedDownload-0").click();
        compare(mail.transfer.state, "cancelled");
        verify(!folder.visible && button.enabled);
        button.click();
        findChild(window, "emailReceivedDownloadBatch").click();
        files.items = [mail.reading.attachments[0]];
        mail.transfer = {id: "photo", state: "downloading", all: true, index: 2, total: 2, progress: 60};
        window.width = 480;
        tryCompare(window.view, "compact", true);
        tryVerify(() => panel.visible && !findChild(window, "emailReadingDialog").visible);
        verify(!folder.visible);
        folder.currentFolder = Qt.resolvedUrl(".");
        files.items = mail.reading.attachments;
        mail.transfer = {id: "photo", state: "ready", all: true};
        tryCompare(folder, "visible", true);
        folder.accept();
        window.requestActivate();
        tryCompare(conflict, "opened", true);
        compare(conflict.names.length, 2);
        findChild(window, "emailAttachmentKeep").click();
        compare(files.choice, "keep");
        button.click();
        tryCompare(folder, "visible", true);
        verify(!confirm.visible);
        folder.reject();
        window.requestActivate();
        compare(mail.downloads.length, 2);
        const picker = findChild(panel, "emailAttachmentSaveFile");
        findChild(panel, "emailReceivedSave-1").click();
        tryCompare(picker, "visible", true);
        picker.accept();
        window.requestActivate();
        tryCompare(conflict, "opened", true);
        compare(files.selectedId, "photo");
        findChild(window, "emailAttachmentReplace").click();
        compare(files.choice, "replace");
        files.saveAll("");
        tryCompare(conflict, "opened", true);
        mail.profiles = [];
        tryVerify(() => !findChild(window, "emailReceivedAttachments"));
        verify(!files.exporting);
    }

    function test_receivedLimitsAndLegacyCopy() {
        const window = receivedWindow({width: 480, height: 480});
        const mail = window.mail;
        const files = mail.reading.attachments;
        mail.reading = {messageId: "message-1", state: "too-large", attachments: [files[0],
            {id: "large", name: "huge.png", size: 12345678, mimeType: "image/png", downloadable: false}]};
        const panel = findChild(window, "emailReceivedAttachments");
        const button = findChild(panel, "emailReceivedSaveAll");
        verify(!button.visible);
        verify(!findChild(panel, "emailReceivedDownload-1").visible);
        verify(findChild(panel, "emailReceivedStatus-1").text.includes("10 MiB"));
        mail.receivedStore.items = [files[0]];
        verify(button.visible && button.text.includes("downloaded"));
        mail.reading = {messageId: "message-1", state: "no-plain-text", attachments: files, moreAttachments: true};
        verify(findChild(panel, "emailReceivedLimits").text.includes("first 10"));
        verify(button.text.includes("downloaded"));
        mail.reading = {messageId: "message-1", state: "loaded", attachments: files};
        verify(!findChild(window, "emailReaderMetadataCopy").visible);
        mail.transfer = {id: "photo", all: true, state: "limit"};
        verify(button.text.includes("downloaded"));
        verify(findChild(panel, "emailReceivedStatus-1").text.includes("limit"));
        mail.reading = {messageId: "message-1", state: "cached", plainText: "Offline", checkAttachments: true};
        tryVerify(() => !findChild(window, "emailReceivedAttachments"));
        compare(mail.checks, 0);
        const check = findChild(window, "emailCheckAttachments");
        verify(check.visible);
        check.click();
        compare(mail.checks, 1);
        mail.reading = {messageId: "message-1", state: "cached", checkAttachments: true, checkFailed: true};
        verify(findChild(window, "emailCheckAttachmentsFailure").visible && check.enabled);
        window.view.selectMessage("message-2");
        mail.reading = {messageId: "message-1", state: "cached", checkAttachments: true, attachments: files};
        verify(!check.visible && !findChild(window, "emailReceivedAttachments"));
        compare(mail.downloads.length, 0);
    }

    function test_closeClearsReadingAndResizePreservesIt() {
        const window = openWindow();
        const mail = window.mail;
        mail.messages = sampleMessages().map(header => Object.assign({}, header, {metadataOnly: true}));
        window.preferences.readingPane = "hidden";
        window.view.selectMessage("message-1");
        const popup = findChild(window, "emailReadingDialog");
        tryCompare(popup, "opened", true);
        mail.reading = {messageId: "message-1", state: "loaded", plainText: "Message text"};
        compare(findChild(popup.contentItem, "emailBody").text, "Message text");
        window.width = 480;
        tryCompare(window.view, "compact", true);
        tryCompare(popup, "visible", false);
        const body = findChild(findChild(window, "emailCompactReader"), "emailBody");
        compare(body.text, "Message text");
        mouseClick(findChild(window, "emailCompactBack"));
        compare(body.text, "");
        compare(mail.requestedMessageId, "");
        window.width = 1160;
        tryCompare(window.view, "compact", false);
        window.view.selectMessage("message-2");
        tryCompare(popup, "opened", true);
        popup.close();
        tryCompare(mail, "requestedMessageId", "");
        compare(findChild(popup.contentItem, "emailBody").text, "");
    }

    function test_aliasInclusionAndOlderPages() {
        const window = openWindow({}, false);
        const mail = window.mail;
        mail.profiles = [{profileId: "one", accountName: "Personal", syncEligible: true}];
        mail.folders = [{profileId: "one", folderId: "alias", role: "folder", name: "Photos",
                         canIncludeInInbox: true, includedInInbox: false}];
        mail.messages = [{profileId: "one", folderId: "alias", messageId: "photo",
                          recipients: "<b>photos</b>@example.test", metadataOnly: true}];
        tryCompare(window.view, "selectedFolderId", "alias");
        const inbox = findChild(window, "emailIncludeInInbox");
        verify(inbox.visible);
        inbox.click();
        compare(mail.inboxChange, ["one", "alias", true]);
        verify(!inbox.checked);
        mail.folders = [Object.assign({}, mail.folders[0], {includedInInbox: true})];
        tryCompare(inbox, "checked", true);
        inbox.click();
        compare(mail.inboxChange, ["one", "alias", false]);
        const panel = findChild(window, "emailWideMessages");
        panel.query = "photos";
        compare(panel.visibleMessages.length, 1);
        window.view.selectMessage("photo");
        const recipients = findChild(findChild(window, "emailWideReader"), "emailReaderRecipients");
        verify(recipients.text.includes("<b>photos</b>"));
        compare(recipients.textFormat, Text.PlainText);
        const older = findChild(panel, "emailOlderMessages");
        verify(!older.visible);
        mail.hasOlder = true;
        compare(older.text, "Older");
        verify(!older.enabled);
        mail.reading = {messageId: "photo", state: "loaded", plainText: "Photo notes"};
        verify(older.enabled);
        older.click();
        compare(mail.pageMove, 1);
        mail.hasOlder = false;
        mail.hasNewer = true;
        mail.canFetchOlder = true;
        compare(older.text, "Load older");
        findChild(panel, "emailNewerMessages").click();
        compare(mail.pageMove, 0);
        mail.busy = true;
        verify(!older.enabled && !inbox.enabled);
        compare(mail.syncRequests.length, 0);
    }

    function test_allSentTrashAndJunkInCompactView() {
        const window = openWindow({width: 480, height: 480}, false);
        const rows = ["inbox", "sent", "trash", "junk"].map(role => ({
            profileId: "unified-" + role, accountName: "All " + role, unified: true, syncEligible: true, role
        }));
        window.mail.profiles = rows.concat(sampleProfiles());
        window.mail.folders = rows.map(row => Object.assign({}, row, {folderId: row.profileId, name: row.accountName}));
        tryCompare(window.view, "selectedFolderId", "unified-inbox");
        for (const role of ["sent", "trash", "junk"]) {
            const id = "unified-" + role;
            const sidebar = findChild(window, "emailCompactSidebar");
            tryVerify(() => !!findChild(sidebar, "emailProfile-" + id));
            findChild(sidebar, "emailProfile-" + id).click();
            compare(window.view.selectedFolderId, id);
            compare(window.view.compactPage, 1);
            compare(findChild(window, "emailRefresh").text, "Sync all");
            findChild(window, "emailRefresh").click();
            findChild(window, "emailCompactBack").click();
        }
        compare(window.mail.syncRequests, ["unified-sent", "unified-trash", "unified-junk"]);
    }

    function test_compactConnectedProfileKeepsOnlineAccountsRoute() {
        const window = openWindow({width: 480, height: 600});
        const manageAccounts = findChild(window, "emailCompactManageAccounts");
        verify(manageAccounts !== null);
        verify(manageAccounts.visible);
        mouseClick(manageAccounts);
        compare(window.mail.accountsOpenCount, 1);
    }

    function test_compactNavigationAndLifecycleFreeze() {
        const window = openWindow({width: 480, height: 600});
        verify(window.view.compact);
        compare(window.view.compactPage, 0);
        window.view.selectFolder("profile-1", "inbox-1");
        compare(window.view.compactPage, 1);
        window.view.selectMessage("message-1");
        compare(window.view.compactPage, 2);
        mouseClick(findChild(window, "emailCompactBack"));
        compare(window.view.compactPage, 1);

        window.view.lifecycleBlocked = true;
        window.view.selectMessage("message-2");
        compare(window.view.selectedMessageId, "message-1");
        const priorRefreshes = window.mail.refreshCount;
        window.view.refresh();
        compare(window.mail.refreshCount, priorRefreshes);
    }

    function test_hiddenReadingPaneUsesDialog() {
        const window = openWindow();
        window.preferences.readingPane = "hidden";
        window.view.selectMessage("message-1");
        const reader = findChild(window, "emailReadingDialog");
        tryCompare(reader, "opened", true);
        compare(window.view.selectedMessage.bodyText, "The new layout is ready for a careful review.");
        reader.close();
    }

    function signaturePreferences(window) {
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        waitForRendering(window.view);
        mouseClick(findChild(dialog.contentItem, "emailSignaturesTab"));
        const control = name => findChild(dialog.contentItem, "emailSignature" + name);
        tryVerify(() => control("Text").visible);
        return {dialog, control, editor: control("Text"), save: findChild(dialog, "emailPreferencesSave")};
    }

    function test_signaturePreferences() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const studio = graphProfile({profileId: "two", accountName: "Studio", draftScope: "studio"}, true);
        mail.profiles = [withSenders(mail.profiles[0]), studio];
        const {dialog, control, editor, save} = signaturePreferences(window);
        verify(!dialog.dirty && !save.enabled);
        compare(control("Account").count, 2);
        compare(control("Identity").count, 2);
        control("Identity").activated(1);
        const signature = "Alex <proofs@local.test>\n<b>Print studio</b>";
        editor.text = signature;
        verify(control("New").checked && !control("Replies").checked);
        control("New").click();
        control("Replies").click();
        const preview = control("Preview");
        compare(preview.textFormat, Text.PlainText);
        verify(preview.text.includes(signature));
        const before = preview.text;
        control("Placement").activated(1);
        verify(preview.text.indexOf(signature) > before.indexOf(signature));
        control("Account").activated(1);
        compare(editor.text, "");
        editor.text = "Studio bookings";
        control("Account").activated(0);
        control("Identity").activated(1);
        compare(editor.text, signature);
        compare(control("Placement").currentIndex, 1);
        verify(!control("New").checked && control("Replies").checked);
        save.click();
        verify(!save.enabled);
        compare(mail.writes.length, 1);
        compare(mail.writes[0], {scope: "local", operation: "signature", values: {
            identityId: "local-proofs", signature: {text: signature, newMessages: false, replies: true, placement: "afterQuote"}}});
        mail.finishSignature();
        compare(mail.writes.length, 2);
        compare(mail.writes[1].scope, "studio");
        compare(mail.writes[1].values.identityId, "primary");
        mail.finishSignature("Try again");
        verify(dialog.dirty && save.enabled);
        compare(dialog.senderError, "Try again");
        compare(editor.text, "Studio bookings");
        save.click();
        compare(mail.writes.length, 3);
        compare(mail.writes[2], mail.writes[1]);
        mail.finishSignature();
        tryCompare(dialog, "visible", false);
        verify(!mail.profiles[0].identities[0].signature);
        compare(mail.profiles[0].identities[1].signature.text, signature);
        compare(mail.profiles[1].identities[0].signature.text, "Studio bookings");

        signaturePreferences(window);
        control("Identity").activated(1);
        compare(editor.text, signature);
        control("Clear").click();
        compare(editor.text, "");
        save.click();
        compare(mail.writes[3].values.signature.text, "");
        mail.finishSignature();
        tryCompare(dialog, "visible", false);
        verify(!mail.profiles[0].identities[1].signature);
        compare(mail.profiles[1].identities[0].signature.text, "Studio bookings");
    }

    function test_signatureValidation() {
        const window = draftWindow({width: 480, height: 480});
        const mail = window.mail;
        const profile = withSenders(mail.profiles[0]);
        mail.profiles = [profile];
        const {dialog, editor, save} = signaturePreferences(window);
        editor.text = "A".repeat(4097);
        verify(!save.enabled);
        editor.text = "A".repeat(4096);
        verify(save.enabled);
        editor.text = "Print\u0007shop";
        verify(!save.enabled);
        editor.text = "Workshop 🌿\nStudio";
        verify(save.enabled);
        mail.profiles = [Object.assign({}, profile, {draftScope: "replacement"})];
        verify(dialog.dirty && !save.enabled);
        compare(mail.writes.length, 0);
        dialog.requestClose();
        tryCompare(dialog, "confirmingDiscard", true);
    }

    function test_preferenceDefaultsAreScopedAndRetryOnlyUnsavedChanges() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        const [personal, studio] = mail.profiles;
        mail.profiles = [withSenders(personal), withSenders(studio, "studio-proofs")];
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const first = findChild(dialog.contentItem, "emailDefaultIdentity-0");
        const second = findChild(dialog.contentItem, "emailDefaultIdentity-1");
        compare(first.currentIndex, 0);
        compare(second.currentIndex, 2);
        first.forceActiveFocus();
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        second.forceActiveFocus();
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Up);
        compare(first.currentValue, "personal-proofs");
        compare(second.currentValue, "");
        verify(dialog.dirty);
        const save = findChild(dialog, "emailPreferencesSave");
        save.click();
        verify(!save.enabled);
        compare(mail.writes.length, 1);
        compare(mail.writes[0].scope, "personal");
        compare(mail.writes[0].values.identityId, "personal-proofs");
        mail.profiles = [withSenders(studio, "studio-proofs"), withSenders(personal, "personal-proofs")];
        mail.draftFinished("defaultIdentity", "studio", {}, "");
        compare(mail.writes.length, 1);
        mail.draftFinished("defaultIdentity", "personal", {}, "");
        compare(mail.writes[1].scope, "studio");
        compare(mail.writes[1].values.identityId, "");
        mail.draftFinished("defaultIdentity", "studio", {}, "Try again");
        verify(dialog.dirty && save.enabled);
        compare(dialog.senderError, "Try again");
        save.click();
        compare(mail.writes.length, 3);
        compare(mail.writes[2].scope, "studio");
        mail.draftFinished("defaultIdentity", "studio", {}, "");
        tryCompare(dialog, "visible", false);
        verify(!window.preferences.busy);
    }

    function test_preferenceDefaultsRejectRemovedAccounts() {
        const window = replyWindow({width: 480, height: 480});
        const mail = window.mail;
        const account = withSenders(mail.profiles[0]);
        mail.profiles = [account];
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        findChild(dialog.contentItem, "emailDefaultIdentity-0").forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(dialog.dirty);
        mail.profiles = [Object.assign({}, account, {draftScope: "replacement"})];
        findChild(dialog, "emailPreferencesSave").click();
        compare(mail.writes.length, 0);
        verify(!dialog.awaitingSave && !!dialog.senderError && dialog.dirty);
    }

    function syncWindow() {
        const window = managementWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.profiles = mail.profiles.map(row => Object.assign({}, row, {
            backgroundEnabled: true, syncInterval: 0, allowMetered: false,
            pauseOnBattery: false, backgroundState: "manual", notificationsEnabled: false, notificationPreview: "count"
        }));
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        waitForRendering(window.view);
        mouseClick(findChild(dialog.contentItem, "emailBackgroundTab"));
        waitForRendering(window.view);
        verify(findChild(dialog.contentItem, "emailSyncInterval").visible);
        return window;
    }

    function test_backgroundSyncAccountEdits() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const accounts = findChild(dialog.contentItem, "emailSyncAccount");
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        const metered = findChild(dialog.contentItem, "emailSyncMetered");
        const battery = findChild(dialog.contentItem, "emailSyncBattery");
        const save = findChild(dialog, "emailPreferencesSave");
        compare(accounts.count, 2);
        compare(accounts.displayText, "CoastLine");
        compare(interval.displayText, "Manual");
        verify(!metered.enabled && !battery.enabled && !save.enabled);
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        verify(metered.enabled && battery.enabled);
        metered.click();
        accounts.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(accounts.displayText, "Studio");
        compare(interval.currentIndex, 0);
        verify(!metered.checked);
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        battery.click();
        verify(window.view.unsavedChanges);
        mail.profiles = mail.profiles.slice().reverse();
        compare(accounts.displayText, "Studio");
        compare(accounts.currentIndex, 0);
        verify(battery.checked && !metered.checked);
        dialog.draftDensity = "compact";
        save.click();
        compare(mail.savedSchedules, [["profile-1", 15, true, false, false, "count"]]);
        verify(!save.enabled && !window.preferences.busy);
        window.preferences.saved();
        verify(dialog.visible && dialog.awaitingSave);
        mail.finishSyncSettings();
        compare(mail.savedSchedules[1], ["profile-2", 5, false, true, false, "count"]);
        mail.finishSyncSettings("Please try again");
        compare(dialog.senderError, "Please try again");
        verify(dialog.dirty && save.enabled && battery.checked);
        compare(accounts.displayText, "Studio");
        save.click();
        compare(mail.savedSchedules.length, 3);
        compare(mail.savedSchedules[2], ["profile-2", 5, false, true, false, "count"]);
        mail.finishSyncSettings();
        compare(window.preferences.lastDensity, "compact");
        verify(window.preferences.busy && dialog.visible);
        window.preferences.busy = false;
        window.preferences.saved();
        tryCompare(dialog, "visible", false);
        compare(mail.syncRequests.length, 0);
    }

    function test_notificationOpenWaitsForExactMailbox() {
        const window = openWindow({width: 480, height: 480}, false);
        const mail = window.mail;
        mail.ready = false;
        mail.available = false;
        mail.busy = true;
        mail.deferNavigation = true;
        mail.notificationRequested("profile-2", "work", "alias", "message-1");
        mail.profiles = sampleProfiles().map(row => Object.assign({}, row, {
            syncEligible: true, draftScope: row.profileId === "profile-1" ? "home" : "work"
        }));
        mail.folders = sampleFolders();
        mail.messages = sampleMessages();
        mail.ready = true;
        mail.available = true;
        tryCompare(window.view, "selectedProfileId", "profile-1");
        compare(mail.requestedProfileId, "");
        mail.busy = false;
        tryCompare(mail, "requestedProfileId", "profile-2");
        compare(mail.requestedFolderId, "");
        compare(mail.requestedMessageId, "");
        mail.folders = sampleFolders().concat([
            {profileId: "profile-2", folderId: "alias", name: "Projects", role: "folder"}
        ]);
        mail.activeFolder = "inbox-2";
        mail.busy = false;
        tryCompare(mail, "requestedFolderId", "alias");
        compare(mail.requestedMessageId, "");
        const target = Object.assign({}, sampleMessages()[0], {
            profileId: "profile-2", folderId: "alias", subject: "From the correct account", metadataOnly: true
        });
        mail.messages = sampleMessages().concat([target]);
        mail.busy = false;
        tryCompare(mail, "requestedMessageId", "message-1");
        compare(window.view.selectedMessage.subject, target.subject);
        compare(window.view.compactPage, 2);
        compare(mail.syncRequests.length, 0);
    }

    function test_notificationOpenMissingAndStale() {
        const window = managementWindow();
        const mail = window.mail;
        mail.messages = sampleMessages();
        mail.notificationRequested("profile-1", "profile-1", "inbox-1", "missing");
        tryCompare(mail, "requestedFolderId", "inbox-1");
        waitForRendering(window.view);
        compare(window.view.selectedMessageId, "");
        compare(mail.requestedMessageId, "");
        mail.notificationRequested("profile-2", "other", "inbox-2", "message-2");
        waitForRendering(window.view);
        compare(window.view.selectedProfileId, "profile-1");
        mail.deferNavigation = true;
        mail.notificationRequested("profile-1", "profile-1", "sent-1", "message-3");
        tryCompare(mail, "busy", true);
        mail.profiles = mail.profiles.map(row => Object.assign({}, row, {draftScope: "reconnected"}));
        mail.busy = false;
        waitForRendering(window.view);
        compare(mail.requestedFolderId, "inbox-1");
        compare(mail.requestedMessageId, "");
    }

    function test_notificationOpenYieldsToNavigation() {
        const window = managementWindow();
        const mail = window.mail;
        mail.messages = sampleMessages();
        mail.deferNavigation = true;
        mail.notificationRequested("profile-1", "profile-1", "sent-1", "message-3");
        tryCompare(mail, "requestedProfileId", "profile-1");
        window.view.selectFolder("profile-1", "inbox-1");
        mail.busy = false;
        waitForRendering(window.view);
        compare(mail.requestedFolderId, "inbox-1");
        compare(mail.requestedMessageId, "");
        mail.deferNavigation = false;
        mail.busy = true;
        mail.notificationRequested("profile-1", "profile-1", "sent-1", "message-3");
        mail.notificationRequested("profile-1", "profile-1", "inbox-1", "message-2");
        mail.busy = false;
        tryCompare(mail, "requestedMessageId", "message-2");
        compare(window.view.selectedMessageId, "message-2");
    }

    function test_notificationOpenPreservesEditorAndModal() {
        const window = managementWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        mail.notificationRequested("profile-1", "profile-1", "inbox-1", "message-1");
        dialog.close();
        tryCompare(dialog, "visible", false);
        compare(window.view.selectedProfileId, "all");
        window.view.selectProfile("profile-2");
        window.view.selectLocalDrafts();
        compose(window);
        draftControl(window, "Subject").text = "Keep these edits";
        mail.notificationRequested("profile-1", "profile-1", "inbox-1", "message-1");
        waitForRendering(window.view);
        compare(window.view.selectedProfileId, "profile-2");
        compare(draftControl(window, "Subject").text, "Keep these edits");
        verify(window.view.showDrafts);
    }

    function test_notificationOptInAndKeyboard() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        const notify = findChild(dialog.contentItem, "emailSyncNotifications");
        const preview = findChild(dialog.contentItem, "emailNotificationPreview");
        const help = findChild(dialog.contentItem, "emailNotificationHelp");
        const excerpt = findChild(dialog.contentItem, "emailNotificationExcerptHelp");
        const save = findChild(dialog, "emailPreferencesSave");
        verify(!notify.checked && !notify.enabled && !preview.visible);
        verify(help.visible && help.text.includes("check interval"));
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(notify.enabled && !notify.checked);
        keyClick(Qt.Key_Tab);
        tryCompare(notify, "activeFocus", true);
        keyClick(Qt.Key_Space);
        verify(notify.checked && preview.visible);
        compare(preview.displayText, "Count only");
        verify(help.text.includes("by account") && help.text.includes("hidden by default"));
        keyClick(Qt.Key_Tab);
        tryCompare(preview, "activeFocus", true);
        for (const text of ["Sender", "Sender and subject", "Sender, subject and message"]) {
            keyClick(Qt.Key_Down);
            compare(preview.displayText, text);
        }
        verify(excerpt.visible && excerpt.text.includes("may fetch") && excerpt.text.includes("Attachments"));
        keyClick(Qt.Key_Up);
        verify(!excerpt.visible);
        waitForRendering(window.view);
        verify(preview.mapToItem(dialog.contentItem, 0, preview.height).y <= dialog.contentItem.height);
        save.click();
        compare(mail.savedSchedules, [["profile-1", 5, false, false, true, "subject"]]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        mouseClick(findChild(dialog.contentItem, "emailBackgroundTab"));
        verify(notify.checked && !dialog.dirty);
        compare(preview.displayText, "Sender and subject");
        notify.click();
        verify(!preview.visible && !notify.checked);
        save.click();
        compare(mail.savedSchedules[1], ["profile-1", 5, false, false, false, "count"]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
        compare(mail.syncRequests.length, 0);
    }

    function test_notificationAccountIsolationAndRetry() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const accounts = findChild(dialog.contentItem, "emailSyncAccount");
        const notify = findChild(dialog.contentItem, "emailSyncNotifications");
        const preview = findChild(dialog.contentItem, "emailNotificationPreview");
        const unavailable = findChild(dialog.contentItem, "emailNotificationAvailability");
        const save = findChild(dialog, "emailPreferencesSave");
        const initial = mail.profiles.map(row => Object.assign({}, row, {
            syncInterval: 15, backgroundState: "scheduled", notificationsAvailable: false
        }));
        mail.profiles = initial;
        verify(!unavailable.visible);
        notify.click();
        verify(unavailable.visible && unavailable.text.includes("notification service"));
        preview.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(preview.displayText, "Sender");
        findChild(dialog.contentItem, "emailSyncMetered").click();
        compare(preview.displayText, "Sender");
        accounts.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(!notify.checked && !preview.visible && !unavailable.visible);
        notify.click();
        compare(preview.displayText, "Count only");
        mail.profiles = initial.slice().reverse().map(row => Object.assign({}, row, {notificationsAvailable: true}));
        compare(accounts.displayText, "Studio");
        verify(!unavailable.visible && save.enabled);
        accounts.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(accounts.displayText, "CoastLine");
        compare(preview.displayText, "Sender");
        mail.profiles = initial.map(row => Object.assign({}, row, {notificationPreview: undefined}));
        verify(!notify.visible && !save.enabled && dialog.dirty);
        mail.profiles = initial;
        compare(preview.displayText, "Sender");
        save.click();
        compare(mail.savedSchedules[0], ["profile-1", 15, true, false, true, "sender"]);
        verify(!notify.enabled && !preview.enabled);
        mail.finishSyncSettings();
        compare(mail.savedSchedules[1], ["profile-2", 15, false, false, true, "count"]);
        mail.finishSyncSettings("Could not save preferences");
        compare(accounts.displayText, "Studio");
        verify(save.enabled && notify.checked && dialog.dirty);
        save.click();
        compare(mail.savedSchedules[2], mail.savedSchedules[1]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
        compare(mail.syncRequests.length, 0);
    }

    function test_notificationManualAndRevocation() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        const notify = findChild(dialog.contentItem, "emailSyncNotifications");
        const preview = findChild(dialog.contentItem, "emailNotificationPreview");
        const save = findChild(dialog, "emailPreferencesSave");
        const initial = mail.profiles.map(row => Object.assign({}, row, {
            syncInterval: 5, notificationsEnabled: true, notificationPreview: "message"
        }));
        mail.profiles = initial;
        compare(preview.currentIndex, 3);
        interval.forceActiveFocus();
        keyClick(Qt.Key_Up);
        verify(!notify.checked && !notify.enabled && !preview.visible);
        save.click();
        compare(mail.savedSchedules[0], ["profile-1", 0, false, false, false, "count"]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        mouseClick(findChild(dialog.contentItem, "emailBackgroundTab"));
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(!notify.checked);
        notify.click();
        compare(preview.currentIndex, 0);
        mail.profiles = initial.map(row => Object.assign({}, row, {
            backgroundEnabled: false, draftScope: "new-" + row.profileId
        }));
        verify(!notify.visible && !preview.visible);
        save.click();
        compare(mail.savedSchedules.length, 1);
        verify(!dialog.awaitingSave && !!dialog.senderError && dialog.dirty);
    }

    function test_backgroundSyncPermission() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        const accounts = findChild(dialog.contentItem, "emailSyncOnlineAccounts");
        const initial = mail.profiles;
        mail.profiles = initial.map(row => Object.assign({}, row, {backgroundEnabled: false}));
        compare(interval.enabled, false);
        compare(interval.visible, false);
        compare(accounts.visible, true);
        accounts.click();
        compare(mail.accountsOpenCount, 1);
        verify(!dialog.dirty);
        mail.profiles = initial;
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(dialog.dirty);
        mail.profiles = initial.map(row => Object.assign({}, row, {draftScope: "new-" + row.profileId}));
        compare(interval.currentIndex, 0);
        findChild(dialog, "emailPreferencesSave").click();
        verify(!dialog.awaitingSave && !!dialog.senderError && dialog.dirty);
        compare(mail.savedSchedules.length, 0);
        dialog.requestClose();
        tryCompare(dialog, "confirmingDiscard", true);
    }

    function test_backgroundSyncUnavailable() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        const retry = findChild(dialog.contentItem, "emailSyncRetry");
        const save = findChild(dialog, "emailPreferencesSave");
        const initial = mail.profiles;
        const missing = initial.map(row => Object.assign({}, row, {syncInterval: undefined}));
        mail.profiles = missing;
        verify(!interval.enabled && !interval.visible && !save.enabled);
        compare(interval.currentIndex, -1);
        verify(retry.visible && retry.enabled);
        verify(findChild(dialog.contentItem, "emailSyncStatus").text.includes("Retry"));
        verify(!findChild(dialog.contentItem, "emailSyncOnlineAccounts").visible);
        const before = mail.refreshCount;
        retry.click();
        compare(mail.refreshCount, before + 1);
        compare(mail.syncRequests.length, 0);
        mail.profiles = initial;
        verify(!retry.visible && interval.enabled && interval.visible);
        interval.forceActiveFocus();
        keyClick(Qt.Key_Down);
        verify(dialog.dirty && save.enabled);
        mail.profiles = missing;
        verify(dialog.dirty && !save.enabled && retry.visible);
        compare(mail.savedSchedules.length, 0);
        retry.click();
        mail.profiles = initial;
        compare(interval.currentIndex, 1);
        save.click();
        compare(mail.savedSchedules, [["profile-1", 5, false, false, false, "count"]]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
    }

    function test_backgroundSyncStatus() {
        const window = syncWindow();
        const mail = window.mail;
        const dialog = window.view.preferencesEditor;
        const status = findChild(dialog.contentItem, "emailSyncStatus");
        const last = findChild(dialog.contentItem, "emailSyncLastCheck");
        const interval = findChild(dialog.contentItem, "emailSyncInterval");
        verify(!last.visible);
        for (const [backgroundState, phrase] of [["offline", "connection"], ["metered", "unmetered"],
            ["unknown-network", "cost"], ["battery", "battery"], ["low-battery", "low"],
            ["power-saver", "Power Saver"], ["checking", "Checking"], ["scheduled", "scheduled"],
            ["retrying", "try again"], ["needs-attention", "Online Accounts"],
            ["sleeping", "wake up"], ["suspended", "paused"]]) {
            mail.profiles = mail.profiles.map(row => Object.assign({}, row, {
                backgroundState, syncInterval: 60, pauseOnBattery: true,
                lastSyncUtcMs: 1797526800000, newMessages: 3
            }));
            verify(status.text.includes(phrase), backgroundState + " " + status.text);
            compare(last.visible, true);
            verify(last.text.includes("Last successful check") && last.text.includes("3 new"), last.text);
            compare(interval.currentIndex, 4);
            verify(!dialog.dirty);
        }
        interval.forceActiveFocus();
        for (let i = 0; i < 4; ++i)
            keyClick(Qt.Key_Up);
        compare(interval.currentIndex, 0);
        findChild(dialog, "emailPreferencesSave").click();
        compare(mail.savedSchedules, [["profile-1", 0, false, false, false, "count"]]);
        mail.finishSyncSettings();
        tryCompare(dialog, "visible", false);
    }

    function test_conversationPreferences() {
        const window = openWindow({width: 480, height: 620});
        const dialog = window.view.preferencesEditor;
        const accounts = sampleProfiles().map((item, i) => Object.assign({}, item, {
            syncEligible: true, backgroundEnabled: false, draftScope: "scope" + i, conversationView: i === 0
        }));
        window.mail.profiles = accounts;
        dialog.showPreferences();
        const toggle = i => findChild(dialog.contentItem, "emailConversation-" + i);
        tryVerify(() => toggle(0) && toggle(1));
        verify(toggle(0).checked && !toggle(1).checked);
        toggle(0).click();
        verify(dialog.dirty && !toggle(0).checked);
        toggle(0).click();
        verify(!dialog.dirty);
        toggle(1).click();
        window.mail.profiles = accounts.slice().reverse();
        tryVerify(() => toggle(0).checked && toggle(1).checked);
        dialog.draftDensity = "compact";
        findChild(dialog, "emailPreferencesSave").click();
        compare(window.preferences.lastConversationChanges, {scope1: true});
        compare(window.preferences.lastDensity, "compact");
        compare(window.preferences.lastUndoSendSeconds, 10);
        compare(window.preferences.lastAttachmentReminders, true);
        window.preferences.busy = false;
        window.preferences.saveFailed();
        verify(dialog.visible && dialog.dirty && toggle(0).checked);
        window.mail.profiles = [accounts[0]];
        findChild(dialog, "emailPreferencesSave").click();
        verify(!window.preferences.busy && dialog.visible && dialog.senderError.length > 0);
    }

    function test_undoSendPreferences() {
        const window = openWindow({width: 480, height: 480});
        const dialog = window.view.preferencesEditor;
        const prefs = window.preferences;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const delay = findChild(dialog.contentItem, "emailUndoSendSeconds");
        const hint = findChild(dialog.contentItem, "emailUndoSendHint");
        const save = findChild(dialog, "emailPreferencesSave");
        compare(delay.currentText, "10 seconds");
        verify(!dialog.dirty && !save.enabled);
        delay.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => delay.mapToItem(dialog.contentItem, 0, delay.height).y <= dialog.contentItem.height + 1);
        keyClick(Qt.Key_Space);
        tryCompare(delay.popup, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(delay.popup, "visible", false);
        verify(dialog.opened && !dialog.dirty);
        const choices = [0, 5, 10, 20, 30];
        for (let index = 0; index < choices.length; ++index) {
            const seconds = choices[index];
            delay.activated(index);
            compare(dialog.draftUndoSendSeconds, seconds);
            compare(delay.currentText, seconds ? seconds + " seconds" : "Off");
            compare(save.enabled, seconds !== 10);
        }
        verify(hint.text.includes("Local drafts"));
        delay.activated(0);
        verify(hint.text.includes("immediately"));
        compare(prefs.undoSendSeconds, 10);
        save.click();
        compare(prefs.lastUndoSendSeconds, 0);
        verify(dialog.awaitingSave && !delay.enabled && !save.enabled);
        prefs.undoSendSeconds = 0;
        prefs.busy = false;
        prefs.saved();
        tryCompare(dialog, "visible", false);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        compare(delay.currentText, "Off");
        verify(!dialog.dirty);
    }

    function test_undoSendPreferencesConflictAndDiscard() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        const prefs = window.preferences;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const delay = findChild(dialog.contentItem, "emailUndoSendSeconds");
        const save = findChild(dialog, "emailPreferencesSave");
        prefs.undoSendSeconds = 0;
        tryCompare(delay, "currentText", "Off");
        verify(!dialog.dirty);
        delay.activated(4);
        save.click();
        compare(prefs.lastUndoSendSeconds, 30);
        prefs.undoSendSeconds = 5;
        prefs.readingPane = "hidden";
        prefs.errorMessage = "Preferences changed.";
        prefs.busy = false;
        prefs.saveFailed();
        tryCompare(dialog, "originalUndoSendSeconds", 5);
        compare(dialog.draftReadingPane, "hidden");
        compare(delay.currentText, "30 seconds");
        verify(dialog.dirty && save.enabled);
        findChild(dialog, "emailPreferencesCancel").click();
        const discard = findChild(window, "emailDiscardPreferences");
        tryCompare(discard, "opened", true);
        discard.standardButton(Dialog.Discard).click();
        tryCompare(dialog, "visible", false);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        compare(delay.currentText, "5 seconds");
        verify(!dialog.dirty && !save.enabled);
    }

    function showCalendarPreferences(window) {
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        verify(window.preferences.calendarChoicesActive);
        findChild(dialog.contentItem, "emailCalendarTab").click();
        const field = key => findChild(dialog.contentItem, "emailCalendar" + key);
        const detect = field("-detect");
        tryVerify(() => detect.visible && detect.enabled);
        return {dialog, detect, suggest: field("-suggest"), changes: field("-changes"),
            automatic: field("-automatic"), destination: field("Destination"), missing: field("Missing"),
            hint: field("AutomationHint"), save: findChild(dialog, "emailPreferencesSave")};
    }

    function test_calendarPreferences() {
        const window = openWindow({width: 480, height: 480});
        const prefs = window.preferences;
        const {dialog, detect, suggest, changes, automatic, destination, missing, hint, save} = showCalendarPreferences(window);
        verify(detect.checked && suggest.checked && changes.checked && !automatic.checked);
        compare(destination.displayText, "On this computer");
        verify(hint.text.includes("booking reference"));
        verify(!missing.visible && !dialog.dirty && !save.enabled);
        suggest.click();
        verify(changes.enabled && changes.checked && automatic.enabled);
        suggest.click();
        verify(changes.enabled && !dialog.dirty);
        automatic.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => automatic.mapToItem(dialog.contentItem, 0, automatic.height).y <= dialog.contentItem.height + 1);
        keyClick(Qt.Key_Space);
        verify(automatic.checked && save.enabled && window.view.unsavedChanges);
        detect.click();
        verify(!automatic.checked && !automatic.enabled && !changes.enabled && !suggest.enabled && !destination.enabled);
        detect.click();
        verify(!automatic.checked && automatic.enabled && !dialog.dirty);
        automatic.click();
        destination.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        tryCompare(destination.popup, "opened", true);
        keyClick(Qt.Key_Escape);
        tryCompare(destination.popup, "visible", false);
        verify(dialog.opened && !dialog.confirmingDiscard);
        destination.activated(1);
        compare(destination.displayText, "Team calendar");
        verify(!automatic.checked && !automatic.enabled && hint.text.includes("connected calendar"));
        destination.activated(0);
        verify(!automatic.checked && automatic.enabled && !dialog.dirty);
        automatic.click();
        changes.click();
        save.click();
        tryCompare(dialog, "visible", false);
        verify(!prefs.calendarChoicesActive && !prefs.busy);
        compare(prefs.calendarSaves, 1);
        compare(prefs.calendarPreferences, {detect: true, suggest: true, changes: false, automatic: true, destination: "local"});
        showCalendarPreferences(window);
        verify(automatic.checked && !changes.checked && !dialog.dirty);
        detect.click();
        save.click();
        tryCompare(dialog, "visible", false);
        verify(!prefs.calendarPreferences.detect && !prefs.calendarPreferences.automatic);
    }

    function test_calendarPreferencesReconnectAndDiscard() {
        const window = openWindow();
        const prefs = window.preferences;
        const {dialog, suggest, changes, automatic, destination, missing, save} = showCalendarPreferences(window);
        suggest.click();
        automatic.click();
        prefs.available = false;
        verify(!save.enabled);
        prefs.calendarPreferences = {destination: "work", changes: false};
        prefs.calendarDestinations = [prefs.calendarDestinations[0]];
        prefs.available = true;
        tryCompare(destination, "displayText", "Unavailable calendar");
        verify(!changes.checked && !suggest.checked && !automatic.checked && !automatic.enabled);
        verify(missing.visible && save.enabled);
        destination.activated(0);
        verify(!missing.visible && automatic.enabled && !automatic.checked);
        findChild(dialog, "emailPreferencesCancel").click();
        const discard = findChild(window, "emailDiscardPreferences");
        tryCompare(discard, "opened", true);
        discard.standardButton(Dialog.Discard).click();
        tryCompare(dialog, "visible", false);
        verify(!prefs.calendarChoicesActive);
        showCalendarPreferences(window);
        verify(missing.visible && suggest.checked && !dialog.dirty);
        prefs.calendarDestinations = [...prefs.calendarDestinations, {id: "work", name: "Team calendar"}];
        tryCompare(destination, "displayText", "Team calendar");
        verify(!missing.visible && !dialog.dirty && !automatic.enabled);
        compare(prefs.calendarSaves, 0);
    }

    function test_calendarPreferencesSaveRetry() {
        const window = openWindow();
        const prefs = window.preferences;
        const {dialog, destination, save} = showCalendarPreferences(window);
        destination.activated(1);
        findChild(dialog.contentItem, "emailGeneralTab").click();
        dialog.draftDensity = "compact";
        prefs.rejectCalendar = true;
        save.click();
        verify(dialog.opened && dialog.dirty && destination.visible && save.enabled);
        const error = findChild(dialog, "emailPreferencesError");
        verify(error.visible && error.text.includes("could not be saved"));
        compare(prefs.calendarSaves, 1);
        compare(prefs.lastDensity, "");
        prefs.rejectCalendar = false;
        save.click();
        compare(prefs.calendarSaves, 2);
        compare(prefs.calendarPreferences.destination, "work");
        compare(prefs.lastDensity, "compact");
        verify(dialog.awaitingSave && !save.enabled);
        prefs.busy = false;
        prefs.saveFailed();
        tryCompare(save, "enabled", true);
        save.click();
        compare(prefs.calendarSaves, 2);
        prefs.density = "compact";
        prefs.busy = false;
        prefs.saved();
        tryCompare(dialog, "visible", false);
        verify(!prefs.calendarChoicesActive);
    }

    function test_attachmentReminderPreferences() {
        const window = openWindow({width: 480, height: 480});
        const dialog = window.view.preferencesEditor;
        const prefs = window.preferences;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const toggle = findChild(dialog.contentItem, "emailAttachmentReminders");
        const save = findChild(dialog, "emailPreferencesSave");
        verify(toggle.checked && toggle.enabled);
        verify(!dialog.dirty && !save.enabled);
        toggle.forceActiveFocus(Qt.TabFocusReason);
        tryVerify(() => toggle.mapToItem(dialog.contentItem, 0, toggle.height).y <= dialog.contentItem.height + 1);
        keyClick(Qt.Key_Space);
        verify(!toggle.checked && save.enabled && dialog.dirty);
        verify(window.mail.attachmentReminders);
        keyClick(Qt.Key_Space);
        verify(toggle.checked && !save.enabled && !dialog.dirty);
        mouseClick(toggle);
        verify(!toggle.checked && window.view.unsavedChanges);
        save.click();
        compare(prefs.lastAttachmentReminders, false);
        compare(prefs.lastUndoSendSeconds, 10);
        verify(dialog.awaitingSave && !toggle.enabled && !save.enabled);
        prefs.attachmentReminders = false;
        prefs.busy = false;
        prefs.saved();
        tryCompare(dialog, "visible", false);
        verify(!window.mail.attachmentReminders);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        verify(!toggle.checked && !dialog.dirty);
        toggle.click();
        save.click();
        compare(prefs.lastAttachmentReminders, true);
    }

    function test_attachmentReminderConflictAndDiscard() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        const prefs = window.preferences;
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        const toggle = findChild(dialog.contentItem, "emailAttachmentReminders");
        const save = findChild(dialog, "emailPreferencesSave");
        prefs.attachmentReminders = false;
        tryCompare(toggle, "checked", false);
        verify(!dialog.dirty);
        toggle.click();
        save.click();
        compare(prefs.lastAttachmentReminders, true);
        prefs.undoSendSeconds = 20;
        prefs.errorMessage = "Preferences changed.";
        prefs.busy = false;
        prefs.saveFailed();
        tryCompare(dialog, "draftUndoSendSeconds", 20);
        verify(toggle.checked && dialog.dirty && save.enabled);
        findChild(dialog, "emailPreferencesCancel").click();
        const discard = findChild(window, "emailDiscardPreferences");
        tryCompare(discard, "opened", true);
        discard.standardButton(Dialog.Discard).click();
        tryCompare(dialog, "visible", false);
        dialog.showPreferences();
        tryCompare(dialog, "opened", true);
        verify(!toggle.checked && !dialog.dirty && !save.enabled);
        compare(dialog.draftUndoSendSeconds, 20);
    }

    function test_preferencesAcknowledgeSaveBeforeClosing() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        dialog.draftDensity = "compact";
        dialog.draftReadingPane = "hidden";
        verify(window.view.unsavedChanges);
        mouseClick(findChild(window, "emailPreferencesSave"));
        compare(window.preferences.lastDensity, "compact");
        compare(window.preferences.lastReadingPane, "hidden");
        verify(dialog.visible);
        window.preferences.busy = false;
        window.preferences.density = "compact";
        window.preferences.readingPane = "hidden";
        window.preferences.saved();
        tryCompare(dialog, "visible", false);
    }

    function test_failedPreferenceSaveRetainsDraft() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        dialog.draftDensity = "compact";
        mouseClick(findChild(window, "emailPreferencesSave"));
        window.preferences.busy = false;
        window.preferences.errorMessage = "Preferences could not be saved.";
        window.preferences.saveFailed();
        verify(dialog.visible);
        compare(dialog.draftDensity, "compact");
        verify(findChild(window, "emailPreferencesSave").enabled);
    }

    function test_dirtyPreferencesGuardWindowClose() {
        const window = openWindow();
        const dialog = window.view.preferencesEditor;
        dialog.showPreferences();
        dialog.draftDensity = "compact";
        verify(!window.view.requestClose());
        const closeDialog = findChild(window, "emailCloseDialog");
        tryCompare(closeDialog, "opened", true);
        closeDialog.reject();
        compare(window.closeRequestCount, 0);
        verify(dialog.dirty);
    }

    function test_minimumRtlLayoutRemainsNavigable() {
        const window = openWindow({width: 480, height: 480});
        window.view.LayoutMirroring.enabled = true;
        window.view.LayoutMirroring.childrenInherit = true;
        waitForRendering(window.view);
        verify(findChild(window, "emailCompactSidebar").visible);
        window.view.selectFolder("profile-1", "inbox-1");
        verify(findChild(window, "emailCompactMessages").visible);
        window.view.selectMessage("message-1");
        verify(findChild(window, "emailCompactReader").visible);
    }

    function test_removedAccountCannotSelectAnotherAccountsMessage() {
        const window = openWindow();
        window.mail.folders = sampleFolders().concat([
            {profileId: "profile-2", folderId: "inbox-1", name: "Archive"}]);
        window.mail.messages = sampleMessages().concat([
            {profileId: "profile-2", folderId: "inbox-1", messageId: "message-1", subject: "Different mail"}]);
        window.view.selectMessage("message-1");
        window.mail.profiles = [sampleProfiles()[1]];
        tryCompare(window.view, "selectedProfileId", "profile-2");
        compare(window.view.selectedMessageId, "");
        compare(window.view.selectedFolderId, "inbox-2");
    }

    function test_inconsistentFolderSelectionIsIgnored() {
        const window = openWindow();
        window.view.selectMessage("message-1");
        window.view.selectFolder("profile-2", "inbox-1");
        compare(window.view.selectedProfileId, "profile-1");
        compare(window.view.selectedMessageId, "message-1");
        compare(window.mail.requestedFolderId, "");
        window.view.selectFolder("missing", "missing");
        compare(window.view.selectedFolderId, "inbox-1");
    }

    function test_missingMessageLeavesCompactReader() {
        const window = openWindow({width: 480, height: 480});
        window.view.selectMessage("message-1");
        window.mail.messages = [sampleMessages()[1]];
        tryCompare(window.view, "selectedMessageId", "");
        compare(window.view.compactPage, 1);
    }

    function test_removedFolderClosesSeparateReader() {
        const window = openWindow();
        window.preferences.readingPane = "hidden";
        window.view.selectMessage("message-1");
        const dialog = findChild(window, "emailReadingDialog");
        tryCompare(dialog, "opened", true);
        window.mail.folders = [sampleFolders()[1]];
        tryCompare(window.view, "selectedFolderId", "sent-1");
        compare(dialog.visible, false);
        compare(window.view.selectedMessageId, "");
    }

    function test_folderSearchIsScoped() {
        const window = openWindow();
        const list = findChild(window, "emailWideMessages");
        list.query = "weekend";
        compare(list.visibleMessages.length, 1);
        window.view.selectFolder("profile-1", "sent-1");
        compare(list.query, "");
        compare(list.visibleMessages.length, 1);
    }

    function test_resizePreservesMessageAndSearch() {
        const window = openWindow();
        findChild(window, "emailWideMessages").query = "design";
        window.view.selectMessage("message-1");
        window.width = 480;
        tryCompare(window.view, "compact", true);
        compare(window.view.compactPage, 2);
        mouseClick(findChild(window, "emailCompactBack"));
        compare(findChild(window, "emailCompactMessages").query, "design");
        window.width = 1160;
        tryCompare(window.view, "compact", false);
        compare(window.view.selectedMessage.messageId, "message-1");
    }

    function test_preferenceEditorPreservesDirtyDraft() {
        const window = openWindow();
        const editor = window.view.preferencesEditor;
        editor.showPreferences();
        editor.draftReadingPane = "hidden";
        editor.showPreferences();
        compare(editor.draftReadingPane, "hidden");
        verify(editor.dirty);
    }

    function test_unavailablePreferencesCannotOpenWithDefaults() {
        const window = openWindow();
        window.preferences.available = false;
        verify(!findChild(window, "emailPreferencesButton").enabled);
        const editor = window.view.preferencesEditor;
        editor.showPreferences();
        verify(!editor.visible);
    }

    function test_busyDoesNotQueueDuplicateReloads() {
        const window = openWindow();
        window.mail.busy = true;
        window.view.refresh();
        compare(window.mail.refreshCount, 0);
        verify(!findChild(window, "emailRefresh").enabled);
    }

    function test_unavailableServiceIsNotAccountSetup() {
        const window = openWindow({width: 480, height: 480}, false);
        window.mail.ready = false;
        window.mail.errorMessage = "Unable to read local accounts.";
        verify(!findChild(window, "emailFoundationOpenAccounts").visible);
        verify(findChild(window, "emailStateHeading").text !== "Set up Emaild");
        compare(findChild(window, "emailFoundationCopy").text, window.mail.errorMessage);
        mouseClick(findChild(window, "emailRefresh"));
        compare(window.mail.refreshCount, 1);
        window.mail.ready = true;
        window.mail.errorMessage = "";
        window.mail.notice = "Local preferences are read-only.";
        compare(findChild(window, "emailFoundationCopy").text, window.mail.notice);
    }

    function test_profileStatusBeforeSynchronization() {
        const window = openWindow({}, false);
        window.mail.profiles = [
            {profileId: "a", accountName: "Personal", statusText: "Access enabled"},
            {profileId: "b", accountName: "Studio", statusText: "Paused"}];
        tryCompare(window.view, "selectedProfileId", "a");
        verify(findChild(window, "emailAccountState").visible);
        verify(!findChild(window, "emailWideMessages").visible);
        verify(!findChild(window, "emailWideReader").visible);
        verify(!findChild(window, "emailFoundationOpenAccounts").visible);
        waitForRendering(window.view);
        const account = findChild(findChild(window, "emailWideSidebar"), "emailProfile-b");
        verify(account !== null);
        mouseClick(account);
        compare(findChild(window, "emailProfileStatus").text, "Paused");
        compare(findChild(window, "emailStateHeading").text, "Studio");
    }

    function test_reconnectMergesUntouchedPreferences() {
        const window = openWindow();
        const editor = window.view.preferencesEditor;
        editor.showPreferences();
        editor.draftDensity = "compact";
        window.preferences.available = false;
        verify(!findChild(window, "emailPreferencesSave").enabled);
        window.preferences.readingPane = "hidden";
        window.preferences.available = true;
        tryCompare(editor, "draftReadingPane", "hidden");
        compare(editor.draftDensity, "compact");
        verify(editor.dirty);
        mouseClick(findChild(window, "emailPreferencesSave"));
        compare(window.preferences.lastDensity, "compact");
        compare(window.preferences.lastReadingPane, "hidden");
    }

    function searchWindow(properties = {}) {
        const window = managementWindow(properties);
        const mail = window.mail;
        mail.searchMessages = query => {
            mail.searchQuery = query;
            mail.searchActive = true;
            if (mail.rememberSearches)
                mail.searchHistory = [query].concat(mail.searchHistory);
        };
        return window;
    }

    function test_searchSyncedKeyboardAndLiteralHits() {
        const window = searchWindow();
        const mail = window.mail;
        const panel = findChild(window, "emailWideMessages");
        const field = findChild(panel, "emailMessageSearch");
        const list = findChild(panel, "emailMessageList");
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryVerify(() => field.activeFocus);
        field.text = "[a.+]";
        compare(list.count, 2);
        keyClick(Qt.Key_Return);
        verify(mail.searchActive);
        compare(mail.searchQuery.text, "[a.+]");
        compare(mail.searchHistory.length, 0);
        mail.messages = mail.messages.map((row, index) => Object.assign({}, row, {
            subject: index ? "Body match" : "<img src='file:///tmp/x'> [A.+] & tags",
            searchSnippet: index ? "Saved work" : "Before ".repeat(22) + "<i>[a.+]</i>",
            folderName: index ? "Sent" : "Inbox", hasAttachments: index === 0
        }));
        compare(list.count, 2);
        tryVerify(() => !!list.itemAtIndex(0)?.snippet);
        const subject = findChild(list.itemAtIndex(0), "emailResultSubject-0");
        verify(subject.text.includes("&lt;img") && subject.text.includes("&amp; tags"));
        verify(!subject.text.includes("<img"));
        verify(subject.text.includes("<u>") && subject.text.includes("[A.+]"));
        const snippet = findChild(list.itemAtIndex(0), "emailResultSnippet-0");
        verify(snippet.visible && snippet.text.startsWith("…") && snippet.text.includes("&lt;i&gt;") && snippet.text.includes("<u>"));
        verify(list.itemAtIndex(0).hasAttachment);
        compare(findChild(panel, "emailSearchScope").text, "All accounts");
        mail.searchError = "Some accounts could not be searched.";
        tryVerify(() => findChild(window, "emailMailboxNotice").text.includes("accounts"));
        keyClick(Qt.Key_Down);
        tryVerify(() => list.activeFocus);
        keyClick(Qt.Key_Up);
        tryVerify(() => field.activeFocus);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_Return);
        compare(mail.requestedMessageId, "message-2");
        keyClick(Qt.Key_Escape);
        tryVerify(() => !mail.searchActive);
        compare(panel.query, "");
        compare(window.view.selectedMessageId, "");
    }

    function test_smartMailboxLifecycle() {
        const window = snoozeWindow(false);
        const mail = window.mail;
        mail.searchMessages = () => {};
        const dialog = findChild(window, "emailSearchDialog");
        const apply = findChild(dialog, "emailApplySearch");
        const name = findChild(dialog, "emailSmartMailboxName");
        findChild(window, "emailSearchFilters").click();
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailSearchUnread").click();
        const excluded = findChild(dialog, "emailSearchExclude");
        excluded.text = "  receipts  ";
        findChild(dialog, "emailSaveSmartMailbox").click();
        verify(name.visible && !apply.enabled);
        name.text = "  New mail  ";
        mail.smartMailboxError = "Choose another name.";
        apply.click();
        verify(dialog.opened);
        compare(mail.smartMailboxes.length, 0);
        mail.smartMailboxError = "";
        apply.click();
        tryCompare(dialog, "opened", false);
        compare(mail.activeSmartMailbox, "saved");
        verify(mail.searchQuery.unread);
        compare(mail.searchQuery.exclude, "receipts");
        compare(mail.searchHistory.length, 0);
        const title = findChild(window, "emailMessageListTitle");
        tryCompare(title, "text", "New mail");
        findChild(window, "emailEndSearch").click();
        verify(!mail.searchActive);
        tryVerify(() => !!findChild(window.view, "emailSmartMailbox-saved")?.enabled);
        findChild(window.view, "emailSmartMailbox-saved").click();
        tryCompare(mail, "activeSmartMailbox", "saved");
        findChild(window.view, "emailEditSmartMailbox-saved").click();
        tryCompare(dialog, "opened", true);
        verify(findChild(dialog, "emailSearchUnread").checked);
        compare(excluded.text, "receipts");
        excluded.clear();
        compare(name.text, "New mail");
        name.text = "Starred";
        findChild(dialog, "emailSearchStarred").click();
        apply.click();
        tryCompare(dialog, "opened", false);
        tryCompare(title, "text", "Starred");
        verify(mail.searchQuery.starred);
        verify(!("exclude" in mail.searchQuery));
        compare(mail.smartMailboxes[0].revision, 2);
        findChild(window.view, "emailEditSmartMailbox-saved").click();
        tryCompare(dialog, "opened", true);
        const remove = findChild(dialog, "emailDeleteSmartMailbox");
        const confirm = findChild(dialog, "emailDeleteSmartMailboxDialog");
        remove.click();
        tryCompare(confirm, "opened", true);
        findChild(confirm, "emailCancelDeleteSmartMailbox").click();
        tryCompare(confirm, "opened", false);
        compare(mail.smartMailboxes.length, 1);
        remove.click();
        tryCompare(confirm, "opened", true);
        findChild(confirm, "emailConfirmDeleteSmartMailbox").click();
        tryCompare(dialog, "opened", false);
        compare(mail.smartMailboxes.length, 0);
        verify(!mail.searchActive);
        compare(mail.messages.length, 2);
    }

    function test_searchExclusions() {
        const window = searchWindow({width: 480, height: 480});
        const mail = window.mail;
        mail.rememberSearches = true;
        const filters = findChild(window, "emailSearchFilters");
        const dialog = findChild(window, "emailSearchDialog");
        const excluded = findChild(dialog, "emailSearchExclude");
        const apply = findChild(dialog, "emailApplySearch");
        const phrase = "<b>Draft</b> [a.+]";
        filters.click();
        tryCompare(dialog, "opened", true);
        excluded.text = "   ";
        verify(!apply.enabled);
        excluded.text = "  " + phrase + "  ";
        verify(apply.enabled);
        excluded.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "opened", false);
        compare(mail.searchQuery.exclude, phrase);
        compare(mail.searchQuery.text, "");
        compare(mail.searchHistory[0].exclude, phrase);
        const scope = findChild(window, "emailSearchScope");
        compare(scope.textFormat, Text.PlainText);
        verify(scope.text.includes(phrase));
        filters.click();
        tryCompare(dialog, "opened", true);
        compare(excluded.text, phrase);
        findChild(dialog, "emailResetFilters").click();
        compare(excluded.text, "");
        verify(!apply.enabled);
        findChild(dialog, "emailSearchHistory").click();
        tryVerify(() => !!findChild(dialog.contentItem, "emailRecentSearch-0")?.visible);
        const recent = findChild(dialog.contentItem, "emailRecentSearch-0");
        verify(recent.text.includes(phrase));
        recent.click();
        compare(excluded.text, phrase);
        findChild(dialog, "emailSearchTerms").text = "file";
        findChild(dialog, "emailSearchBody").click();
        apply.click();
        compare(mail.searchQuery.exclude, phrase);
        compare(mail.searchQuery.text, "file");
        verify(!mail.searchQuery.includeBody);
    }

    function test_searchFiltersAndHistoryAtMinimumSize() {
        const window = searchWindow({width: 480, height: 480});
        const mail = window.mail;
        const filters = findChild(window, "emailSearchFilters");
        filters.click();
        const dialog = findChild(window, "emailSearchDialog");
        tryCompare(dialog, "opened", true);
        const control = name => findChild(dialog, "emailSearch" + name);
        const apply = findChild(dialog, "emailApplySearch");
        verify(!apply.enabled);
        const accounts = control("Account");
        accounts.popup.open();
        tryVerify(() => !!accounts.popup.contentItem.itemAtIndex(1));
        compare(accounts.popup.contentItem.itemAtIndex(1).text, "CoastLine");
        accounts.popup.close();
        accounts.activated(1);
        const folder = control("Folder");
        compare(mail.folderRequests.length, 0);
        compare(folder.count, 3);
        folder.popup.open();
        tryVerify(() => !!folder.popup.contentItem.itemAtIndex(2));
        compare(folder.popup.contentItem.itemAtIndex(2).text, "Sent");
        folder.popup.close();
        folder.activated(2);
        verify(!apply.enabled);
        control("FromDate").text = "2025-02-29";
        verify(!apply.enabled);
        control("FromDate").text = "2024-02-29";
        control("ToDate").text = "2024-02-28";
        verify(!apply.enabled);
        control("ToDate").text = "2024-03-01";
        control("Sender").text = "Avery";
        control("Recipient").text = "alex@example.test";
        control("Subject").text = "Schedule";
        for (const key of ["Attachments", "Unread", "Starred", "Body"])
            control(key).click();
        control("History").click();
        const remember = findChild(dialog, "emailRememberSearches");
        verify(!remember.checked);
        remember.click();
        verify(mail.rememberSearches);
        control("History").click();
        verify(apply.enabled);
        apply.click();
        tryCompare(dialog, "opened", false);
        compare(mail.searchQuery, {text: "", profileId: "profile-1", folderId: "sent-1", sender: "Avery",
            recipient: "alex@example.test", subject: "Schedule", fromDate: "2024-02-29",
            toDate: "2024-03-01", attachments: true, unread: true, starred: true, includeBody: false});
        compare(mail.searchHistory.length, 1);
        filters.click();
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailResetFilters").click();
        verify(!apply.enabled);
        compare(control("Account").currentIndex, 0);
        verify(control("Body").checked);
        control("History").click();
        tryVerify(() => !!findChild(dialog.contentItem, "emailRecentSearch-0")?.visible);
        findChild(dialog.contentItem, "emailRecentSearch-0").click();
        verify(apply.enabled);
        compare(control("Subject").text, "Schedule");
        control("Terms").text = "prints";
        apply.click();
        compare(mail.searchHistory.length, 2);
        filters.click();
        control("History").click();
        findChild(dialog.contentItem, "emailRemoveSearch-1").click();
        compare(mail.searchHistory.length, 1);
        findChild(dialog, "emailClearSearchHistory").click();
        compare(mail.searchHistory.length, 0);
        remember.click();
        verify(!mail.rememberSearches);
        findChild(dialog, "emailCancelSearch").click();
        findChild(window, "emailEndSearch").click();
        verify(!mail.searchActive);
    }

    function test_searchFolderPickerFromUnifiedAndHistory() {
        const window = searchWindow();
        const mail = window.mail;
        mail.folders = mail.folders.filter(row => row.profileId === "all");
        mail.profiles = mail.profiles.map(row => row.profileId === "profile-2"
            ? Object.assign({}, row, {accountName: "<b>Studio</b>"}) : row);
        mail.rememberSearches = true;
        const filters = findChild(window, "emailSearchFilters");
        filters.click();
        const dialog = findChild(window, "emailSearchDialog");
        tryCompare(dialog, "opened", true);
        const accounts = findChild(dialog, "emailSearchAccount");
        const folder = findChild(dialog, "emailSearchFolder");
        const apply = findChild(dialog, "emailApplySearch");
        findChild(dialog, "emailSearchTerms").text = "prints";
        accounts.activated(2);
        compare(mail.folderRequests, ["profile-2"]);
        verify(!folder.enabled && !apply.enabled);
        compare(accounts.currentText, "＜b>Studio＜/b>");
        const inventory = [
            {profileId: "profile-1", folderId: "stale", name: "Unrelated"},
            {profileId: "profile-2", folderId: "prints", name: "<img src='file:///tmp/test'> Proofs"}
        ];
        mail.searchFolders = inventory;
        mail.loadingSearchFolders = false;
        compare(folder.count, 2);
        folder.popup.open();
        tryVerify(() => !!folder.popup.contentItem.itemAtIndex(1));
        compare(folder.popup.contentItem.itemAtIndex(1).text, "＜img src='file:///tmp/test'> Proofs");
        folder.popup.close();
        folder.activated(1);
        verify(apply.enabled);
        apply.click();
        compare(mail.searchQuery.profileId, "profile-2");
        compare(mail.searchQuery.folderId, "prints");
        verify(findChild(window, "emailSearchScope").text.includes("Proofs"));
        findChild(window, "emailEndSearch").click();
        filters.click();
        findChild(dialog, "emailSearchHistory").click();
        findChild(dialog.contentItem, "emailRecentSearch-0").click();
        compare(mail.folderRequests, ["profile-2", "profile-2"]);
        verify(!apply.enabled);
        mail.loadingSearchFolders = false;
        verify(!apply.enabled);
        mail.searchFolders = inventory;
        compare(folder.currentIndex, 1);
        verify(apply.enabled);
        accounts.activated(1);
        compare(dialog.folderId, "");
        mail.loadingSearchFolders = false;
        mail.searchFoldersError = "Could not load folders.";
        verify(!apply.enabled);
        compare(dialog.error, mail.searchFoldersError);
        accounts.activated(0);
        verify(apply.enabled);
        compare(mail.folderRequests, ["profile-2", "profile-2", "profile-1"]);
    }

    function test_searchAcrossAccountsWithoutCurrentFolder() {
        const window = searchWindow();
        const mail = window.mail;
        mail.folders = [];
        mail.messages = [];
        window.view.selectProfile("profile-1");
        tryVerify(() => findChild(window, "emailSearchWithoutFolder").visible);
        keyClick(Qt.Key_F, Qt.ControlModifier);
        const dialog = findChild(window, "emailSearchDialog");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailSearchTerms").text = "workshop";
        findChild(dialog, "emailApplySearch").click();
        verify(mail.searchActive);
        mail.messages = [Object.assign({}, sampleMessages()[0], {profileId: "profile-1", folderId: "",
            accountName: "Studio", folderName: "Sent", subject: "Workshop", metadataOnly: true})];
        const panel = findChild(window, "emailWideMessages");
        tryVerify(() => panel.visible && panel.visibleMessages.length === 1);
        verify(!findChild(window, "emailAccountState").visible);
        compare(panel.query, "workshop");
        window.view.selectMessage("message-1");
        tryCompare(mail, "requestedMessageId", "message-1");
        findChild(window, "emailEndSearch").click();
        tryVerify(() => findChild(window, "emailAccountState").visible);
        verify(!mail.searchActive);
        compare(panel.query, "");
    }

    function test_searchScopeLossClearsUnsubmittedInput() {
        const window = searchWindow();
        const panel = findChild(window, "emailWideMessages");
        panel.query = "temporary";
        findChild(panel, "emailSearchFilters").click();
        const dialog = findChild(window, "emailSearchDialog");
        tryCompare(dialog, "opened", true);
        const sender = findChild(dialog, "emailSearchSender");
        sender.text = "unsubmitted";
        window.mail.profiles = window.mail.profiles.map(row => row.profileId === "profile-2"
            ? Object.assign({}, row, {draftScope: "new-generation"}) : row);
        tryCompare(dialog, "opened", false);
        compare(sender.text, "");
        compare(panel.query, "");
    }

    function test_searchEmptyMailboxAndPendingCancellation() {
        const window = searchWindow();
        const mail = window.mail;
        mail.messages = [];
        const field = findChild(window, "emailMessageSearch");
        verify(field.enabled);
        field.text = "uncommon";
        findChild(window, "emailRunSearch").click();
        verify(mail.searchActive);
        verify(findChild(window, "emailEmptyFolder").text.includes("No matches"));
        mail.searching = true;
        mail.busy = true;
        verify(findChild(window, "emailEndSearch").enabled);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !mail.searchActive);
        compare(field.text, "");
    }

    function test_searchClearAndKeyboardAcrossManyMessages() {
        const window = openWindow({width: 480, height: 480});
        const records = [];
        for (let i = 0; i < 2000; ++i)
            records.push(Object.assign({}, sampleMessages()[0], {messageId: String(i), subject: "Record " + i}));
        window.mail.messages = records;
        window.view.selectFolder("profile-1", "inbox-1");
        const panel = findChild(window, "emailCompactMessages");
        const field = findChild(panel, "emailMessageSearch");
        const list = findChild(panel, "emailMessageList");
        panel.query = "record 1985";
        compare(list.count, 1);
        field.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        compare(panel.query, "");
        tryCompare(list, "count", 2000);
        waitForRendering(window.view);
        keyClick(Qt.Key_Down);
        for (let step = 0; step < 80; ++step)
            keyClick(Qt.Key_Down);
        compare(list.currentIndex, 80);
        keyClick(Qt.Key_Return);
        compare(window.view.selectedMessageId, "80");
        compare(window.view.compactPage, 2);
        mouseClick(findChild(window, "emailCompactBack"));
        compare(list.currentIndex, 80);
        tryVerify(() => list.contentY > 0);
    }

    function test_readerClearsOldScrollAndRendersLiteralText() {
        const window = openWindow({width: 900, height: 480});
        const messages = sampleMessages();
        messages[0].bodyText = "<b>plain</b>\n" + "Long text ".repeat(1000);
        messages[1].bodyText = "Next message\n".repeat(100);
        window.mail.messages = messages;
        window.view.selectMessage("message-1");
        const reader = findChild(window, "emailWideReader");
        const scroll = findChild(reader, "emailReaderScroll").contentItem;
        const body = findChild(reader, "emailBody");
        tryVerify(() => scroll.contentHeight > scroll.height + 400);
        verify(body.readOnly);
        compare(body.textFormat, TextEdit.PlainText);
        compare(body.text, messages[0].bodyText);
        scroll.contentY = 360;
        body.select(0, 8);
        window.view.selectMessage("message-2");
        tryCompare(scroll, "contentY", 0);
        compare(body.selectedText, "");
    }

    function test_styleChangesPreserveContextAndDraft() {
        ControlMetrics.active = true;
        const window = openWindow();
        const editor = window.view.preferencesEditor;
        window.view.selectMessage("message-1");
        editor.showPreferences();
        editor.draftReadingPane = "hidden";
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            ShellTheme.appearanceProvider = {controlStyle: style, appearanceMode: "dark",
                appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
            ControlMetrics.contrastPreference = Qt.HighContrast;
            window.width = 480;
            window.height = 480;
            waitForRendering(window.view);
            compare(window.view.selectedMessageId, "message-1");
            compare(editor.draftReadingPane, "hidden");
            verify(editor.visible && editor.dirty);
            verify(findChild(window, "emailPreferencesSave").visible);
            verify(editor.background.radius > 0);
            verify(editor.height <= window.height - 24);
            window.width = 1160;
            waitForRendering(window.view);
            compare(findChild(window, "emailWideReader").radius, ControlMetrics.menuRadius);
        }
        ControlMetrics.animationsEnabled = false;
        compare(ControlMetrics.popupDuration, 0);
    }
}
