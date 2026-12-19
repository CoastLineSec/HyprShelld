pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import HyprShelld.UI
import "../../src/email" as EmailApp

ApplicationWindow {
    id: window

    width: 1240
    height: 820
    visible: true
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    property alias view: view
    property alias mail: fakeMail
    property alias preferences: fakePreferences
    property alias captureRoot: captureRoot

    palette.window: ShellTheme.canvas
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.card
    palette.text: ShellTheme.onSurface
    palette.button: ShellTheme.floating
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong
    palette.light: ShellTheme.floating

    QtObject {
        id: fakeMail

        property bool ready: true
        property bool available: true
        property var spelling: null
        property QtObject messagePreview: QtObject {}
        readonly property var workshopDraft: ({
            draftId: "workshop", revision: "3", identityId: "coastline-1", identityAddress: "workshop@coastline.test",
            to: "Avery Stone <avery@example.test>", cc: "morgan@example.test", bcc: "records@coastline.test",
            subject: "Saturday print workshop",
            plainBody: "Hi Avery,\n\nThe lakefront print is my favorite. I’ve attached the final proof and Saturday’s schedule.\n\nSee you at the studio,\nAlex"
        })
        readonly property var workshopFiles: [
            {id: "proof", name: "Lakefront print.pdf", size: 851968},
            {id: "schedule", name: "Workshop schedule.pdf", size: 98304}
        ]
        signal draftFinished(string operation, string scope, var result, string error)
        readonly property int undoSendSeconds: fakePreferences.undoSendSeconds
        readonly property bool attachmentReminders: fakePreferences.attachmentReminders
        property int sendCountdown: 0
        property bool scheduledOutbox: false
        readonly property var sendTimeZones: ["America/New_York", "UTC", "Europe/London", "Asia/Tokyo"]
        readonly property double workshopTime: Date.UTC(2027, 2, 12, 14, 30)
        readonly property double heldTime: Date.UTC(2027, 2, 11, 16, 0)
        function scheduleFields(utcMs, zone) {
            if (utcMs === heldTime)
                return {date: "2027-03-11", time: "16:00", timeZone: "Europe/London",
                    label: "2027-03-11 16:00 · Europe/London (UTC+00:00)"};
            return {date: "2027-03-12", time: "09:30", timeZone: "America/New_York",
                label: "2027-03-12 09:30 · America/New_York (UTC-05:00)"};
        }
        function scheduleTime(date, time, zone) {
            const fields = scheduleFields(workshopTime, zone);
            return date === fields.date && time === fields.time && zone === fields.timeZone
                ? {scheduledUtcMs: workshopTime, label: fields.label} : {error: "Choose an upcoming date and time."};
        }
        function stopPendingSend() {
            const waiting = sendCountdown > 0;
            sendCountdown = 0;
            return waiting;
        }
        function attachFormatting(document, formatting) {
            return {formatting, styles: () => 0};
        }
        function newDraftId() { return "local-new"; }
        function requestDraft(operation, scope, values) {
            const draft = {draftId: "local-one", revision: "1", interrupted: true,
                subject: "Winter print workshop", to: "library@example.test",
                cc: "morgan@example.test", bcc: "", updatedUtcMs: 1780416120000,
                plainBody: "Hello,\n\nIs there still room in the Saturday printmaking class?\n\nThanks,\nAlex"};
            if (operation === "list")
                draftFinished(operation, scope, {drafts: [draft], hasMore: false}, "");
            else if (operation === "templates")
                draftFinished(operation, scope, {templates: [
                    {templateId: "invitation", revision: "3", name: "Print workshop · Welcome",
                        subject: "Your place at Saturday’s workshop",
                        plainBody: "Hello,\n\nYour place at the print workshop is confirmed. We’ll meet at the studio at 10 am on Saturday.\n\nWe’ll provide paper and ink. Please bring a sketch or a photo you’d like to turn into a print.\n\nSee you there!"},
                    {templateId: "proofs", revision: "2", name: "Proofs ready", subject: "Your proofs are ready",
                        plainBody: "Thanks for your patience. Your proofs are ready for review."}
                ]}, "");
            else if (operation === "save")
                draftFinished(operation, scope, {revision: String(Number(values.revision) + 1)}, "");
            else if (operation === "get")
                draftFinished(operation, scope, draft, "");
            else if (operation === "review")
                draftFinished(operation, scope, Object.assign({}, workshopDraft, {
                    attachments: attachmentStore.items.map(file => ({name: file.name, size: file.size}))
                }), "");
            else if (operation === "sendOutbox")
                sendCountdown = undoSendSeconds;
            else if (operation === "reviewOutbox")
                draftFinished(operation, scope, {outboxId: values.outboxId, confirmation: "confirm-workshop",
                    identityAddress: workshopDraft.identityAddress, to: workshopDraft.to, cc: workshopDraft.cc,
                    bcc: workshopDraft.bcc, subject: workshopDraft.subject, attachmentCount: workshopFiles.length}, "");
            else if (operation === "outbox" && scheduledOutbox)
                draftFinished(operation, scope, {items: [
                    {outboxId: "first", draftId: workshopDraft.draftId, revision: workshopDraft.revision,
                     to: workshopDraft.to, subject: workshopDraft.subject, attachmentCount: workshopFiles.length,
                     state: "queued", issue: "", canSend: true, scheduleId: "workshop",
                     scheduledUtcMs: workshopTime, timeZone: "America/New_York", scheduleHeld: false},
                    {outboxId: "second", draftId: "proofs", revision: "1", to: "gallery@example.test",
                     subject: "Exhibition proofs", attachmentCount: 1,
                     state: "queued", issue: "", canSend: true, scheduleId: "proofs",
                     scheduledUtcMs: heldTime, timeZone: "Europe/London", scheduleHeld: true}
                ], hasMore: false}, "");
            else if (operation === "outbox")
                draftFinished(operation, scope, {items: [
                    {outboxId: "first", draftId: workshopDraft.draftId, revision: workshopDraft.revision,
                     to: workshopDraft.to, subject: workshopDraft.subject, attachmentCount: workshopFiles.length,
                     updatedUtcMs: 1780416120000, state: "queued", issue: "", canSend: true},
                    {outboxId: "second", draftId: "paper", revision: "1", to: "supply@example.test",
                     subject: "Paper samples for the studio", attachmentCount: 0, updatedUtcMs: 1780414320000,
                     state: "retryable", issue: "Sync this account to check the From address, then retry."},
                    {outboxId: "third", draftId: "exhibition", revision: "2", to: "gallery@example.test",
                     subject: "Winter exhibition proofs", attachmentCount: 1, updatedUtcMs: 1780408920000,
                     state: "accepted", issue: "", canCheck: true}
                ], hasMore: false}, "");
            else if (operation === "replyAll")
                draftFinished(operation, scope, {draftId: "reply", revision: "1", interrupted: true,
                    identityId: values.identityId || "",
                    identityAddress: profiles.find(item => item.draftScope === scope)?.identities
                        ?.find(item => item.id === values.identityId)?.address || "",
                    subject: "Re: Saturday print workshop", to: "avery@example.test",
                    cc: "morgan@example.test", bcc: "",
                    plainBody: "\n\navery@example.test wrote:\n> " + reading.plainText.replace(/\n/g, "\n> ")}, "");
        }
        property bool busy: false
        property string errorMessage: ""
        property string notice: ""
        property var profiles: []
        property bool syncSettingsBusy: false
        property string syncSettingsError: ""
        property var mailboxOptions: ({})
        property string mailboxOptionsError: ""
        property bool mailboxOptionsBusy: false
        signal mailboxOptionsSaved()
        function requestMailboxOptions(scope) {
            mailboxOptions = scope ? {
                scope, profileId: scope, revision: 3, colorSlot: "tertiary",
                cacheLimit: 128, cachedCount: 42, quietStart: 1350, quietEnd: 420,
                folders: [
                    {folderId: "creative", name: "Creative", alias: "Print workshop", muted: true},
                    {folderId: "inbox", name: "Inbox", alias: "", muted: false}
                ]
            } : {};
        }
        signal syncSettingsSaved()
        signal syncSettingsSaveFailed()
        property var folders: []
        property var messages: []
        property bool searchActive: false
        property var searchQuery: ({})
        property var smartMailboxes: []
        property string activeSmartMailbox: ""
        function openSmartMailbox(mailboxId) {
            const mailbox = smartMailboxes.find(row => row.id === mailboxId);
            if (!mailbox)
                return false;
            activeSmartMailbox = mailboxId;
            searchMessages(mailbox.query);
            return true;
        }
        function saveSmartMailbox(mailboxId, revision, name, query) {
            smartMailboxes = smartMailboxes.concat([{id: mailboxId || "new", name, query, revision: revision + 1}]);
            smartMailboxSaved(mailboxId || "new");
        }
        signal smartMailboxSaved(string mailboxId)
        property bool rememberSearches: true
        property var recipientHistory: ({})
        function requestRecipientHistory(scope, action, address) {
            recipientHistory = {scope, enabled: true, busy: false, error: "", recipients: [
                "Avery Stone <avery@example.test>", "Alex Rivera <alex@printshop.test>",
                "Amelia Park <amelia@studio.test>", "Morgan Lee <morgan@example.test>",
                "Blair Reed <blair@coastline.test>", "Sam Lee <sam@studio.test>"
            ]};
        }
        function releaseRecipientHistory(scope) { recipientHistory = {}; }
        property var searchHistory: [
            {text: "workshop", attachments: true},
            {text: "invoices", profileId: "studio", starred: true},
            {sender: "Morgan Lee", unread: true}
        ]
        function searchMessages(query) {
            searchQuery = query;
            searchActive = true;
            canFetchOlder = false;
        }
        property var reading: ({})
        property int calendarRequests: 0
        property var invitationIdentities: []
        function prepareCalendarReply(fileId, identityId, decision) { ++calendarRequests; }
        function reviewCalendarSuggestion(id) { ++calendarRequests; }
        function dismissCalendarSuggestion(id) { ++calendarRequests; }
        property int openedLinks: 0
        function openMessageLink(messageId, index, url) {
            ++openedLinks;
            return false;
        }
        property bool canUndoOrganization: false
        property bool organizing: false
        signal organizationFinished(string action, var failedIds, string error, bool retryable, int completed)
        function junkMethods(ids) {
            return ids.includes("studio-one") ? ["gmail", "microsoft"] : ["gmail"];
        }
        function organizationActions(ids) {
            if (folders[0]?.role === "junk")
                return ["not-junk"];
            return ids.includes("studio-one") ? ["archive", "junk", "trash"] : ["archive", "move", "junk", "trash"];
        }
        function moveDestinations(ids) {
            return ["Contracts", "Creative", "Print workshops", "Receipts", "Travel"].map((name, index) =>
                ({folderId: String(index), name, role: "folder"}));
        }
        function organizeMessages(ids, action, destination) {
            messages = messages.filter(message => !ids.includes(message.messageId));
            canUndoOrganization = action !== "junk" && action !== "not-junk";
            organizationFinished(action, [], "", false, ids.length);
        }
        readonly property bool changingSnooze: false
        signal snoozeFinished(string messageId, string error)
        function setSnooze(messageId, untilUtcMs) { snoozeFinished(messageId, ""); }
        property bool changingFlags: false
        signal messageFlagsFinished(string action, var failedIds, string error)
        function setMessageFlag(ids, action) {
            messages = messages.map(message => message.messageId === ids[0]
                ? Object.assign({}, message, {flagged: true}) : message);
            messageFlagsFinished(action, [ids[1]], "One message could not be updated. Check Email access in Online Accounts.");
        }
        property var transfer: ({})
        property Files receivedStore: Files {}
        property Files attachmentStore: Files {}
        component Files: QtObject {
            property var items: []
            function begin(scope, draftId) { items = []; }
            readonly property int fileLimit: 10
            readonly property int byteLimit: 10485760
            readonly property int totalLimit: 26214400
            readonly property int totalBytes: items.reduce((sum, file) => sum + file.size, 0)
            property bool exporting: false
            property bool importing: false
            property bool exportFailed: false
            property string error: ""
            property string exportStatus: ""
            signal edited()
            signal previewReady(string id, var content)
            property bool calendarBusy: false
            property string calendarError: ""
            function cancelExport() {}
            function addCalendarEvent(id) { calendarBusy = true; }
            function openCalendarDay() { calendarBusy = true; }
            function preview(id) {
                if (id === "invitation")
                    previewReady(id, {
                        kind: "calendar", canAdd: true, method: "Invitation", title: "Saturday print workshop",
                        replyIdentities: fakeMail.invitationIdentities,
                        date: "2027-03-13", time: "Saturday, March 13, 2027 · 10:30 AM EDT",
                        location: "Lakeside Print Studio · Room 203", organizer: "avery@example.test",
                        text: "Saturday print workshop · Lakeside Print Studio"
                    });
            }
            signal confirmExport(var names, bool canReplace)
        }
        property bool hasNewer: false
        property bool hasOlder: false
        property bool canFetchOlder: false
        function selectProfile(profileId) {}
        function selectFolder(profileId, folderId) {}
        function selectMessage(messageId) { reading = messageId ? {messageId, state: "loading"} : {}; }
        function refresh() {}
        function synchronize(profileId) {}
        function openOnlineAccounts() {}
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
            {id: "team", name: "Design studio"}]
        signal saved()
        signal saveFailed()
        function save(density, readingPane, changes, seconds, reminders) {}
    }

    Rectangle {
        id: captureRoot
        anchors.fill: parent
        color: ShellTheme.canvas

        EmailApp.EmailView {
            id: view
            anchors.fill: parent
            mail: fakeMail
            preferences: fakePreferences
        }

        Component.onCompleted: view.Overlay.overlay.parent = captureRoot
    }
}
