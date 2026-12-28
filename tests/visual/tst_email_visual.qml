pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../qml" as Fixtures

TestCase {
    id: testCase
    name: "EmaildVisual"
    when: windowShown

    Component {
        id: harness

        EmailWindowFixture {}
    }

    Component {
        id: spellingFixture

        Fixtures.TestSpelling {}
    }

    function profiles() {
        return [
            {profileId: "coastline", accountName: "CoastLine", identity: "james@coastline.test", color: "#16c9dd", unread: 3},
            {profileId: "studio", accountName: "Studio", identity: "hello@studio.test", color: "#9d86f4", unread: 1}
        ];
    }

    function folders() {
        return [
            {profileId: "coastline", folderId: "coastline-inbox", role: "inbox", name: "Inbox", unread: 3},
            {profileId: "coastline", folderId: "coastline-drafts", role: "drafts", name: "Drafts", unread: 0},
            {profileId: "coastline", folderId: "coastline-sent", role: "sent", name: "Sent", unread: 0},
            {profileId: "coastline", folderId: "coastline-archive", role: "archive", name: "Archive", unread: 0},
            {profileId: "studio", folderId: "studio-inbox", role: "inbox", name: "Inbox", unread: 1}
        ];
    }

    function senderProfile(profile) {
        const studio = profile.profileId === "studio";
        const addresses = ["Microsoft", "SMTP", "Proton Mail Bridge"].includes(profile.sendingProvider) ? ["workshop@coastline.test"]
            : studio ? ["hello@studio.test", "bookings@studio.test"]
            : ["alex@coastline.test", "workshop@coastline.test", "prints@coastline.test"];
        const choices = addresses.map((address, index) => ({
            address, id: profile.profileId + "-" + index, preferred: index === 0
        }));
        return Object.assign({}, profile, {identities: choices, identityState: "ready", syncEligible: true,
            draftScope: profile.profileId, suggestedIdentityId: choices[studio ? 1 : 0].id,
            defaultIdentityId: studio ? choices[1].id : ""});
    }

    function messages() {
        return [
            {profileId: "coastline", folderId: "coastline-inbox", messageId: "design", senderName: "Avery Stone", senderAddress: "avery@example.test",
                subject: "The new shell direction", preview: "I collected the final notes from our design review.",
                bodyText: "Hi James,\n\nI collected the final notes from our design review. The quieter surfaces and stronger hierarchy feel exactly right.\n\nAvery",
                receivedLabel: "10:42", unread: true, flagged: true, hasAttachment: true, attachmentName: "review-notes.pdf",
                remoteContentBlocked: true, accountColor: "#16c9dd"},
            {profileId: "coastline", folderId: "coastline-inbox", messageId: "mountains", senderName: "Morgan Lee", senderAddress: "morgan@example.test",
                subject: "Mountain wallpaper studies", preview: "The evening variation is especially calm.",
                bodyText: "The evening variation is especially calm. I added a few notes about contrast around the watermark.",
                receivedLabel: "Yesterday", unread: true, flagged: false, hasAttachment: false, remoteContentBlocked: false,
                accountColor: "#16c9dd"},
            {profileId: "coastline", folderId: "coastline-inbox", messageId: "calendar", senderName: "Calendard", senderAddress: "calendar@example.test",
                subject: "This week at a glance", preview: "Three events are coming up this week.", bodyText: "Three events are coming up this week.",
                receivedLabel: "Monday", unread: false, flagged: false, hasAttachment: false, remoteContentBlocked: false,
                accountColor: "#16c9dd"},
            {profileId: "studio", folderId: "studio-inbox", messageId: "studio-one", senderName: "Studio", senderAddress: "hello@studio.test",
                subject: "A deliberately long subject that proves the message list remains composed", preview: "A compact preview.",
                bodyText: "A compact preview.", receivedLabel: "Sep 22", unread: true, flagged: false, hasAttachment: false,
                remoteContentBlocked: false, accountColor: "#9d86f4"}
        ];
    }

    function test_capture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const state of ["mail", "empty", "error", "preferences", "reader", "headers", "unified", "alias", "sent", "drafts", "composer", "reading", "cached", "retry"])
                for (const layout of ["wide", "compact", "minimum", "rtl"])
                    rows.push({tag: mode + "-" + state + "-" + layout, mode, state, layout});
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            const mode = ["fluid", "precise"].includes(style) ? "dark" : "light";
            for (const layout of ["wide", "compact"]) {
                for (const state of ["smart", "smart-edit", "smart-delete"])
                    rows.push({tag: state + "-" + style + "-" + layout, mode, state, style, layout});
                for (const state of ["mailbox-options", "mailbox-clear"])
                    rows.push({tag: state + "-" + style + "-" + layout, mode, state, style, layout});
                for (const state of ["snooze", "snoozed", "flags", "flag-retry", "organize", "move", "undo", "junk", "not-junk", "all-junk", "conversation", "expanded", "grouping", "search", "filters", "history", "background", "permission", "notifications", "spelling", "suggestions", "dictionary", "signatures", "signed", "autocomplete", "recipients", "mailto", "linked", "templates", "template-editor"])
                    rows.push({tag: state + "-" + style + "-" + layout, mode, state, style, layout});
                rows.push({tag: "received-" + style + "-" + layout, mode, state: "received", style, layout});
                for (const state of ["new-message", "compose-account"])
                    rows.push({tag: state + "-" + style + "-" + layout, mode, state, style, layout});
                rows.push({tag: "attachment-warning-" + style + "-" + layout, mode, state: "attachment-warning", style, layout});
                rows.push({tag: "invitation-" + style + "-" + layout, mode, state: "invitation", style, layout});
                rows.push({tag: "rsvp-" + style + "-" + layout, mode, state: "rsvp", style, layout});
                rows.push({tag: "calendar-prefs-" + style + "-" + layout, mode, state: "calendar-prefs", style, layout});
                rows.push({tag: "confirmation-" + style + "-" + layout, mode, state: "confirmation", style, layout});
                rows.push({tag: "links-" + style + "-" + layout, mode, state: "links", style, layout});
                rows.push({tag: "reply-" + style + "-" + layout, mode, state: "reply", style, layout});
                rows.push({tag: "formatting-" + style + "-" + layout, mode, state: "formatting", style, layout});
                rows.push({tag: "sender-" + style + "-" + layout, mode, state: "sender", style, layout});
                rows.push({tag: "review-" + style + "-" + layout, mode, state: "review", style, layout});
                for (const state of ["undo-send", "send-later", "scheduled"])
                    rows.push({tag: state + "-" + style + "-" + layout, mode, state, style, layout, provider: "Fastmail"});
                rows.push({tag: "reminder-" + style + "-" + layout, mode, state: "reminder", style, layout});
                rows.push({tag: "reminder-prefs-" + style + "-" + layout, mode, state: "reminder-prefs", style, layout});
                rows.push({tag: "undo-prefs-" + style + "-" + layout, mode, state: "undo-prefs", style, layout});
                for (const state of ["outbox", "confirm"]) {
                    const tag = state + "-" + style + "-" + layout;
                    rows.push({tag, mode, state, style, layout, provider: "Fastmail"});
                    rows.push({tag: "gmail-" + tag, mode, state, style, layout, provider: "Gmail"});
                    rows.push({tag: "graph-" + tag, mode, state, style, layout, provider: "Microsoft"});
                    rows.push({tag: "smtp-" + tag, mode, state, style, layout, provider: "SMTP"});
                    rows.push({tag: "bridge-" + tag, mode, state, style, layout, provider: "Proton Mail Bridge"});
                }
            }
        }
        return rows;
    }

    function exerciseMailto(window, state) {
        const mail = window.mail;
        mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {sendingProvider: "Fastmail"})));
        mail.folders = folders();
        mail.messages = messages();
        tryCompare(window.view, "selectedProfileId", "coastline");
        const fields = {to: "classes@studio.test", cc: "avery@example.test",
            subject: "Saturday print workshop",
            plainBody: "Hello,\n\nCould you reserve two places for the Saturday workshop? We’ll bring our own paper."};
        verify(window.view.openMailto(fields));
        const dialog = findChild(window, "emailMailtoDialog");
        tryCompare(dialog, "opened", true);
        findChild(dialog, "emailMailtoIdentity").activated(1);
        const create = findChild(dialog, "emailMailtoCreate");
        verify(create.visible && create.enabled);
        const point = create.mapToItem(window.captureRoot, 0, 0);
        verify(point.x >= -0.5 && point.x + create.width <= window.width + 0.5);
        verify(point.y >= -0.5 && point.y + create.height <= window.height + 0.5);
        if (state === "linked") {
            create.click();
            tryCompare(dialog, "visible", false);
            const body = findChild(window, "emailDraftBody");
            tryCompare(body, "text", fields.plainBody);
            compare(findChild(window, "emailDraftIdentity").displayText, "workshop@coastline.test");
            compare(findChild(window, "emailDraftCc").text, fields.cc);
            compare(findChild(window, "emailDraftBcc").text, "");
            body.forceActiveFocus();
            keyClick(Qt.Key_S, Qt.ControlModifier);
            tryVerify(() => !window.view.unsavedChanges);
        }
    }

    function exerciseRecipients(window, state) {
        const mail = window.mail;
        mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {sendingProvider: "Fastmail"})));
        mail.folders = folders();
        tryCompare(window.view, "selectedProfileId", "coastline");
        if (state === "recipients") {
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            findChild(dialog.contentItem, "emailRecipientManage").click();
            const panel = findChild(window, "emailRecipientPreferences");
            tryCompare(panel, "opened", true);
            tryCompare(findChild(panel.contentItem, "emailRecipientList"), "count", 6);
        } else {
            window.view.editCreatedDraft("coastline", Object.assign({}, mail.workshopDraft, {
                revision: "0", to: "", cc: "", bcc: "", plainBody: "Hi,\n\nI’m sending along the workshop schedule for Saturday."
            }));
            const input = findChild(window, "emailDraftToInput");
            tryCompare(input, "activeFocus", true);
            keyClick(Qt.Key_A);
            const menu = findChild(window, "emailDraftToSuggestions");
            tryCompare(menu, "opened", true);
            keyClick(Qt.Key_Down);
            tryCompare(menu.contentItem, "currentIndex", 0);
            compare(menu.contentItem.count, 5);
            const point = menu.contentItem.mapToItem(null, 0, 0);
            verify(point.x >= 0 && point.x + menu.contentItem.width <= window.width + 0.5);
            verify(point.y >= 0 && point.y + menu.contentItem.height <= window.height + 0.5);
        }
    }

    function exerciseSignatures(window, state) {
        const mail = window.mail;
        const accounts = profiles().map(row => senderProfile(Object.assign({}, row, {sendingProvider: "Fastmail"})));
        const alias = accounts[0].identities[1];
        alias.signature = {text: "Alex Rivera\nCoastLine Print Studio\n" + alias.address,
            newMessages: true, replies: true, placement: "beforeQuote"};
        mail.profiles = accounts;
        mail.folders = folders();
        tryCompare(window.view, "selectedProfileId", "coastline");
        let control;
        if (state === "signatures") {
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            waitForRendering(window.view);
            mouseClick(findChild(dialog.contentItem, "emailSignaturesTab"));
            findChild(dialog.contentItem, "emailSignatureIdentity").activated(1);
            control = findChild(dialog.contentItem, "emailSignatureText");
            tryCompare(control, "text", alias.signature.text);
            verify(findChild(dialog.contentItem, "emailSignaturePreview").text.includes(alias.signature.text));
            wait(ControlMetrics.popupDuration);
        } else {
            mail.spelling = createTemporaryObject(spellingFixture, window);
            window.view.editCreatedDraft("coastline", Object.assign({}, mail.workshopDraft, {
                revision: "0", cc: "", bcc: "", plainBody: ""
            }));
            const body = findChild(window, "emailDraftBody");
            tryCompare(body, "text", "\n\n-- \n" + alias.signature.text);
            body.insert(0, "Hi Avery,\n\nI’ll bring the new paper samples on Saturday. See you at the studio!");
            body.forceActiveFocus();
            keyClick(Qt.Key_S, Qt.ControlModifier);
            tryVerify(() => !window.view.unsavedChanges);
            control = findChild(window, "emailDraftSignature");
        }
        verify(control.visible && control.enabled);
        window.update();
        verify(waitForRendering(window.view));
        const point = control.mapToItem(window.captureRoot, 0, 0);
        verify(point.x >= -0.5 && point.x + control.width <= window.width + 0.5);
        verify(point.y >= -0.5 && point.y + control.height <= window.height + 0.5);
    }

    function exerciseSpelling(window, state) {
        const mail = window.mail;
        mail.spelling = createTemporaryObject(spellingFixture, window);
        mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {sendingProvider: "Fastmail"})));
        mail.folders = folders();
        tryCompare(window.view, "selectedProfileId", "coastline");
        window.view.editCreatedDraft("coastline", Object.assign({}, mail.workshopDraft, {
            cc: "", bcc: "", subject: "Saturday print workshp",
            plainBody: "Hi Avery,\n\nI can bring the paper sampels on Saturday. Would you like a second set for the studio?\n\nThanks,\nAlex"
        }));
        tryCompare(mail.spelling, "inspected", true);
        const button = findChild(window, "emailSpellingButton");
        verify(button.visible && button.enabled);
        const point = button.mapToItem(window.captureRoot, 0, 0);
        verify(point.x >= -0.5 && point.x + button.width <= window.width + 0.5);
        verify(point.y >= -0.5 && point.y + button.height <= window.height + 0.5);
        if (state === "spelling")
            return;
        if (state === "dictionary") {
            button.click();
        } else {
            const subject = findChild(window, "emailDraftSubject");
            subject.forceActiveFocus();
            subject.cursorPosition = 0;
            keyClick(Qt.Key_F7);
        }
        const popup = findChild(window, state === "dictionary" ? "emailSpellingDialog" : "emailSpellingMenu");
        tryCompare(popup, "opened", true);
        if (state === "suggestions")
            tryVerify(() => !!findChild(popup.contentItem, "emailSpellingSuggestion0")?.visible);
        wait(ControlMetrics.popupDuration);
        const item = popup.contentItem;
        const p = item.mapToItem(window.captureRoot, 0, 0);
        verify(p.x >= -0.5 && p.x + item.width <= window.width + 0.5);
        verify(p.y >= -0.5 && p.y + item.height <= window.height + 0.5);
    }

    function exerciseReply(window, data) {
        const mail = window.mail;
        const wide = data.layout === "wide";
        const reader = findChild(window, wide ? "emailWideReader" : "emailCompactReader");
        const operation = data.style === "precise" ? "forward" : data.style === "simple" ? "reply" : "replyAll";
        const action = findChild(reader, "emailRespond-" + operation);
        tryVerify(() => action.visible && action.enabled);
        if (data.style === "structured" && wide)
            return;
        action.click();
        const dialog = findChild(window, "emailReplyDialog");
        tryCompare(dialog, "opened", true);
        if (data.state === "sender") {
            const address = findChild(dialog, "emailReplyIdentity");
            compare(address.displayText, operation === "forward" ? "alex@coastline.test" : "workshop@coastline.test");
            if (wide && operation === "reply") {
                address.popup.open();
                tryCompare(address.popup, "opened", true);
                wait(ControlMetrics.popupDuration);
                return;
            }
        }
        if (operation === "forward") {
            findChild(dialog.contentItem, "emailForwardFile-0").click();
            findChild(dialog.contentItem, "emailForwardFile-1").click();
            if (!wide) {
                findChild(dialog, "emailReplyCreate").click();
                mail.transfer = {id: "sky", state: "downloading", index: 1, total: 1, progress: 63};
            }
        } else if (data.style === "fluid") {
            findChild(dialog, "emailReplyCreate").click();
            tryVerify(() => !!findChild(window, "emailDraftBody"));
            if (data.state === "sender") {
                const address = findChild(window, "emailDraftIdentity");
                compare(address.displayText, "workshop@coastline.test");
                if (!wide) {
                    mail.profiles = mail.profiles.map(row => row.draftScope === "coastline" ?
                        Object.assign({}, row, {identities: [row.identities[0], row.identities[2]]}) : row);
                    verify(address.missing);
                }
            }
        } else if (wide) {
            const from = findChild(dialog, "emailReplyFrom");
            from.popup.open();
            tryCompare(from.popup, "opened", true);
        }
        wait(ControlMetrics.popupDuration);
    }

    function exerciseSnooze(window, snoozed) {
        const mail = window.mail;
        const role = snoozed ? "snoozed" : "inbox";
        const profileId = "unified-" + role;
        const folderId = profileId;
        const names = {inbox: "All Inboxes", sent: "All Sent", trash: "All Trash", junk: "All Junk", snoozed: "Snoozed"};
        mail.profiles = Object.keys(names).map(key => ({profileId: "unified-" + key,
            accountName: names[key], role: key, unified: true, syncEligible: key !== "snoozed"}))
            .concat(profiles().map(senderProfile));
        mail.folders = [{profileId, folderId, name: names[role], role}];
        const subjects = ["Paper samples for Saturday", "Mountain wallpaper studies", "This week at a glance", "Final proofs for the gallery"];
        mail.messages = messages().map((row, index) => Object.assign({}, row, {
            profileId, folderId, subject: subjects[index], canSnooze: true, metadataOnly: true,
            accountName: row.profileId === "studio" ? "Studio" : "CoastLine",
            folderName: index === 0 ? "Creative" : "Inbox",
            snoozedUntilUtcMs: snoozed ? mail.workshopTime + 86400000 * index : 0
        }));
        window.view.selectProfile(profileId);
        tryCompare(window.view, "selectedFolderId", folderId);
        const list = findChild(window, "emailMessageList");
        tryVerify(() => !!findChild(list, "emailSnooze-0")?.enabled);
        const action = findChild(list, "emailSnooze-0");
        if (!window.view.compact) {
            window.view.selectMessage("design");
            mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                replyReady: true, plainText: "Hi Alex,\n\nThe samples are ready. Can you pick them up on Friday? I’ll be at the studio all morning.\n\nThanks,\nAvery"};
            const reader = findChild(window, "emailWideReader");
            tryVerify(() => findChild(reader, "emailSnoozeMessage").enabled);
            compare(findChild(reader, "emailReturnMessage").visible, snoozed);
            compare(findChild(reader, "emailToggleStar").visible, !snoozed);
        }
        if (snoozed) {
            compare(findChild(window, "emailRefresh").text, "Reload");
            verify(!findChild(window, "emailSelectMessages").visible);
            verify(findChild(list, "emailSnoozeUntil-0").text.includes("Returns"));
            compare(action.text, "Reschedule…");
            const early = findChild(list, "emailReturnNow-0");
            verify(early.visible && early.enabled);
            verify(waitForRendering(list));
            const point = early.mapToItem(list, 0, 0);
            verify(point.x >= -0.5 && point.x + early.width <= list.width + 0.5);
            verify(point.y >= -0.5 && point.y + early.height <= list.height + 0.5);
        } else {
            tryVerify(() => action.contentItem.width >= 16 && action.contentItem.height >= 16);
            action.click();
            const dialog = findChild(window, "emailSnoozeDialog");
            tryCompare(dialog, "opened", true);
            verify(waitForRendering(dialog.contentItem));
            compare(findChild(dialog, "emailSnoozeSubject").text, subjects[0]);
            compare(findChild(dialog, "emailScheduleSummary").text, mail.scheduleFields(0, "").label);
            verify(findChild(dialog, "emailSnoozeConfirm").enabled);
            for (const name of ["emailScheduleDate", "emailScheduleTime", "emailScheduleZone",
                                "emailSnoozeHint", "emailSnoozeConfirm"]) {
                const control = findChild(dialog, name);
                verify(control.visible);
                const point = control.mapToItem(window.captureRoot, 0, 0);
                verify(point.x >= -0.5 && point.x + control.width <= window.width + 0.5);
                verify(point.y >= -0.5 && point.y + control.height <= window.height + 0.5);
            }
        }
    }

    function exerciseSmartMailbox(window, state) {
        const mail = window.mail;
        const profileId = "unified-inbox";
        const names = {inbox: "All Inboxes", sent: "All Sent", trash: "All Trash", junk: "All Junk", snoozed: "Snoozed"};
        mail.profiles = Object.keys(names).map(role => ({profileId: "unified-" + role,
            accountName: names[role], role, unified: true, syncEligible: role !== "snoozed"}))
            .concat(profiles().map(senderProfile));
        mail.folders = [{profileId, folderId: profileId, name: names.inbox, role: "inbox"}];
        mail.smartMailboxes = [
            {id: "studio", name: "Studio proofs", revision: 2, query: {text: "proofs", exclude: "draft", attachments: true}},
            {id: "unread", name: "Unread from Avery", revision: 1, query: {sender: "Avery", unread: true}}
        ];
        tryCompare(window.view, "selectedProfileId", profileId);
        const sidebar = findChild(window, window.view.compact ? "emailCompactSidebar" : "emailWideSidebar");
        const name = state === "smart" ? "emailSmartMailbox-studio" : "emailEditSmartMailbox-studio";
        tryVerify(() => !!findChild(sidebar, name)?.enabled);
        const action = findChild(sidebar, name);
        verify(action.visible);
        verify(waitForRendering(window.view));
        const position = action.mapToItem(window.captureRoot, 0, 0);
        verify(position.x >= -0.5 && position.x + action.width <= window.width + 0.5);
        verify(position.y >= -0.5 && position.y + action.height <= window.height + 0.5);
        action.click();
        if (state === "smart") {
            const excerpts = ["The proofs are ready. I’ve attached both sizes for you to compare.",
                "Here are the mountain proofs in the new palette.", "Please review the print proofs for Saturday."];
            const subjects = ["Lakefront series", "Mountain studies", "Workshop cards"];
            mail.messages = messages().filter(row => row.messageId !== "calendar").map((row, index) => Object.assign({}, row, {
                profileId, folderId: "", metadataOnly: true, accountName: row.profileId === "studio" ? "Studio" : "CoastLine",
                folderName: index === 0 ? "Creative" : "Inbox", subject: subjects[index],
                hasAttachments: true, searchSnippet: excerpts[index]
            }));
            const list = findChild(window, "emailMessageList");
            tryCompare(list, "count", 3);
            tryVerify(() => !!list.itemAtIndex(0)?.snippet);
            compare(findChild(window, "emailMessageListTitle").text, "Studio proofs");
            compare(findChild(window, "emailSearchScope").text, "All accounts · Excludes “draft” · Attachments");
            if (!window.view.compact) {
                window.view.selectMessage("design");
                mail.reading = {messageId: "design", state: "cached", sourceScope: "coastline",
                    replyReady: true, plainText: "Hi Alex,\n\n" + excerpts[0] + "\n\nWhich one would you like for the gallery?\n\nAvery"};
            }
            return;
        }
        const dialog = findChild(window, "emailSearchDialog");
        tryCompare(dialog, "opened", true);
        compare(findChild(dialog, "emailSmartMailboxName").text, "Studio proofs");
        compare(findChild(dialog, "emailSearchTerms").text, "proofs");
        compare(findChild(dialog, "emailSearchExclude").text, "draft");
        verify(findChild(dialog, "emailSearchAttachments").checked);
        verify(findChild(dialog, "emailApplySearch").enabled);
        const remove = findChild(dialog, "emailDeleteSmartMailbox");
        verify(remove.enabled && remove.visible);
        if (state === "smart-delete") {
            remove.click();
            const confirm = findChild(window, "emailDeleteSmartMailboxDialog");
            tryCompare(confirm, "opened", true);
            verify(findChild(confirm, "emailConfirmDeleteSmartMailbox").enabled);
            verify(findChild(confirm, "emailCancelDeleteSmartMailbox").activeFocus);
        }
    }

    function exerciseMailboxOptions(window, clearing) {
        window.mail.profiles = profiles().map((row, index) => Object.assign(senderProfile(row), {
            colorSlot: index ? "primary" : "tertiary"
        }));
        window.mail.folders = folders();
        window.mail.messages = messages();
        tryCompare(window.view, "selectedProfileId", "coastline");
        const preferences = window.view.preferencesEditor;
        preferences.showPreferences();
        tryCompare(preferences, "opened", true);
        findChild(preferences.contentItem, "emailMailboxOptions").click();
        const dialog = findChild(window, "emailMailboxOptionsDialog");
        tryCompare(dialog, "opened", true);
        const field = name => findChild(dialog.contentItem, "emailMailbox" + name);
        compare(field("Account").currentText, "CoastLine");
        compare(field("Folder").currentText, "Creative");
        compare(field("Alias").text, "Print workshop");
        verify(field("Muted").checked && field("Quiet").checked);
        compare(field("QuietStart").text, "22:30");
        compare(field("QuietEnd").text, "07:00");
        verify(field("Color-tertiary").highlighted);
        verify(!dialog.dirty);
        const save = findChild(dialog, "emailMailboxSave");
        if (clearing) {
            field("ClearCache").click();
            verify(save.enabled);
            save.click();
            const confirm = findChild(dialog, "emailMailboxConfirm");
            tryCompare(confirm, "opened", true);
            verify(findChild(confirm, "emailMailboxConfirmCancel").activeFocus);
        } else {
            field("Color-companion").click();
            verify(save.enabled && field("Color-companion").highlighted);
            verify(waitForRendering(dialog.contentItem));
            for (const control of [field("Account"), field("Color-custom"), field("Folder"),
                                   field("Alias"), field("Muted"), field("QuietEnd"), save]) {
                const point = control.mapToItem(window.captureRoot, 0, 0);
                verify(point.x >= -0.5 && point.x + control.width <= window.width + 0.5);
                verify(point.y >= -0.5 && point.y + control.height <= window.height + 0.5);
            }
        }
    }

    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        if (data.style) {
            ControlMetrics.active = true;
            ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: data.mode,
                appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        }
        const searching = ["search", "filters", "history"].includes(data.state);
        const conversation = ["conversation", "expanded"].includes(data.state);
        const junkReview = ["junk", "not-junk"].includes(data.state);
        const junkFolder = ["not-junk", "all-junk"].includes(data.state);
        const managing = junkReview || ["flags", "flag-retry", "organize", "move", "undo"].includes(data.state);
        const withFiles = ["received", "attachment-warning", "invitation", "rsvp", "reply", "sender", "review", "outbox", "confirm", "undo-send", "scheduled"].includes(data.state);
        const window = createTemporaryObject(harness, testCase, {
            width: data.layout === "wide" ? 1240 : 480,
            height: data.layout === "wide" ? 820 : withFiles || ["confirmation", "calendar-prefs"].includes(data.state) ? 760 : data.layout === "minimum" ? 480 : 620
        });
        verify(window !== null);
        window.view.LayoutMirroring.enabled = data.layout === "rtl";
        window.view.LayoutMirroring.childrenInherit = true;

        if (["mailbox-options", "mailbox-clear"].includes(data.state)) {
            exerciseMailboxOptions(window, data.state === "mailbox-clear");
        } else if (["smart", "smart-edit", "smart-delete"].includes(data.state)) {
            exerciseSmartMailbox(window, data.state);
        } else if (["snooze", "snoozed"].includes(data.state)) {
            exerciseSnooze(window, data.state === "snoozed");
        } else if (["mailto", "linked"].includes(data.state)) {
            exerciseMailto(window, data.state);
        } else if (["recipients", "autocomplete"].includes(data.state)) {
            exerciseRecipients(window, data.state);
        } else if (["signatures", "signed"].includes(data.state)) {
            exerciseSignatures(window, data.state);
        } else if (["spelling", "suggestions", "dictionary"].includes(data.state)) {
            exerciseSpelling(window, data.state);
        } else if (data.state === "grouping") {
            window.mail.profiles = profiles().map((row, i) => Object.assign({}, row, {
                draftScope: row.profileId, syncEligible: true, conversationView: i === 0
            }));
            window.mail.folders = folders();
            window.mail.messages = messages();
            tryCompare(window.view, "selectedProfileId", "coastline");
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            const first = findChild(dialog.contentItem, "emailConversation-0");
            const second = findChild(dialog.contentItem, "emailConversation-1");
            verify(first.checked && !second.checked);
            second.forceActiveFocus(Qt.TabFocusReason);
            wait(ControlMetrics.popupDuration);
        } else if (["background", "permission", "notifications"].includes(data.state)) {
            const allowed = data.state !== "permission";
            const notifying = data.state === "notifications";
            window.mail.profiles = profiles().map(row => Object.assign({}, senderProfile(row), {
                backgroundEnabled: allowed, syncInterval: allowed ? 15 : 0, allowMetered: false,
                notificationsEnabled: notifying, notificationPreview: !notifying ? "count"
                    : data.layout === "wide" ? "message" : "subject",
                pauseOnBattery: true, lastSyncUtcMs: allowed ? 1797526800000 : 0, newMessages: 3,
                backgroundState: data.layout === "wide" ? "scheduled" : "metered"
            }));
            window.mail.folders = folders();
            window.mail.messages = messages();
            tryCompare(window.view, "selectedProfileId", "coastline");
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            waitForRendering(window.view);
            mouseClick(findChild(dialog.contentItem, "emailBackgroundTab"));
            wait(ControlMetrics.popupDuration);
            const control = findChild(dialog.contentItem, notifying ? "emailNotificationPreview"
                : allowed ? "emailSyncBattery" : "emailSyncOnlineAccounts");
            if (notifying) {
                verify(findChild(dialog.contentItem, "emailSyncNotifications").checked);
                compare(control.currentIndex, data.layout === "wide" ? 3 : 2);
            }
            verify(control.visible && control.enabled);
            compare(findChild(dialog.contentItem, "emailSyncLastCheck").visible, allowed);
            const point = control.mapToItem(window.captureRoot, 0, 0);
            verify(point.y + control.height <= window.height);
            verify(point.x >= 0 && point.x + control.width <= window.width);
        } else if (data.state === "calendar-prefs") {
            window.mail.profiles = profiles();
            window.mail.folders = folders();
            window.mail.messages = messages();
            tryCompare(window.view, "selectedProfileId", "coastline");
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            const field = key => findChild(dialog.contentItem, "emailCalendar" + key);
            field("Tab").click();
            verify(!field("-automatic").checked);
            if (data.layout === "wide")
                field("-automatic").click();
            else
                field("Destination").activated(1);
            compare(field("-automatic").checked, data.layout === "wide");
            compare(field("-automatic").enabled, data.layout === "wide");
            verify(waitForRendering(dialog.contentItem));
            wait(ControlMetrics.popupDuration);
            for (const key of ["Tab", "-detect", "-suggest", "-changes", "Destination", "-automatic", "AutomationHint"]) {
                const item = field(key);
                verify(item.visible, key);
                const p = item.mapToItem(dialog.contentItem, 0, 0);
                verify(p.x >= -0.5 && p.x + item.width <= dialog.contentItem.width + 0.5, key);
                verify(p.y >= -0.5 && p.y + item.height <= dialog.contentItem.height + 0.5, key);
            }
            verify(findChild(dialog, "emailPreferencesSave").enabled);
        } else if (["undo-prefs", "reminder-prefs"].includes(data.state)) {
            window.mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {sendingProvider: "Fastmail"})));
            window.mail.folders = folders();
            window.mail.messages = messages();
            tryCompare(window.view, "selectedProfileId", "coastline");
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            waitForRendering(window.view);
            const viewport = dialog.contentItem.contentItem;
            viewport.contentY = Math.max(0, viewport.contentHeight - viewport.height);
            const combo = findChild(dialog.contentItem, "emailUndoSendSeconds");
            compare(combo.currentIndex, 2);
            const toggle = findChild(dialog.contentItem, "emailAttachmentReminders");
            verify(toggle.checked);
            const targets = data.state === "undo-prefs" ? [combo, findChild(dialog.contentItem, "emailUndoSendHint")]
                : [toggle, findChild(dialog.contentItem, "emailAttachmentReminderHint")];
            for (const control of targets) {
                verify(control.visible);
                const point = control.mapToItem(viewport, 0, 0);
                verify(point.y >= -0.5 && point.y + control.height <= viewport.height + 0.5);
            }
        } else if (["review", "reminder", "outbox", "confirm", "undo-send", "send-later", "scheduled"].includes(data.state)) {
            const mail = window.mail;
            mail.scheduledOutbox = data.state === "scheduled";
            mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {
                backgroundEnabled: true,
                sendingProvider: row.profileId === "coastline" ? data.provider || "Fastmail" : "",
                identity: row.profileId === "coastline" ? "alex@coastline.test" : row.identity
            })));
            mail.folders = folders();
            tryCompare(window.view, "selectedProfileId", "coastline");
            if (data.state === "review" || data.state === "reminder") {
                const missing = data.state === "reminder";
                mail.attachmentStore.items = missing ? [] : mail.workshopFiles;
                window.view.editCreatedDraft("coastline", mail.workshopDraft);
                const review = findChild(window, "emailReviewSend");
                tryVerify(() => review.visible && review.enabled);
                review.click();
                const dialog = findChild(window, "emailSendReview");
                tryCompare(dialog, "opened", true);
                wait(ControlMetrics.popupDuration);
                compare(dialog.missingAttachment, missing);
                compare(findChild(dialog, "emailQueueDraft").enabled, !missing);
                const controls = missing ? ["emailReminderAttach", "emailReminderContinue", "emailReviewBack"]
                    : ["emailReviewBack", "emailQueueDraft"];
                for (const name of controls) {
                    const button = findChild(dialog, name);
                    verify(button.visible && button.enabled);
                    const point = button.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + button.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + button.height <= window.height + 0.5);
                }
            } else if (data.state === "scheduled") {
                window.view.selectLocalOutbox();
                const list = findChild(window, "emailOutboxList");
                tryCompare(list, "count", 2);
                tryVerify(() => !!findChild(list, "emailOutboxReview-1")?.visible);
                window.update();
                verify(waitForRendering(list));
                for (let i = 0; i < 2; ++i) {
                    compare(findChild(list, "emailOutboxState-" + i).text, i ? "Needs review" : "Scheduled");
                    const time = findChild(list, "emailOutboxSchedule-" + i);
                    verify(time.text.includes(i ? "Europe/London" : "America/New_York"));
                    for (const control of [time, findChild(list, "emailOutboxCancel-" + i), findChild(list, "emailOutboxReview-" + i)]) {
                        verify(control.visible && control.enabled);
                        const point = control.mapToItem(list, 0, 0);
                        verify(point.x >= -0.5 && point.x + control.width <= list.width + 0.5);
                        verify(point.y >= -0.5 && point.y + control.height <= list.height + 0.5);
                    }
                }
            } else {
                window.view.selectLocalOutbox();
                const list = findChild(window, "emailOutboxList");
                tryCompare(list, "count", 3);
                verify(findChild(window, "emailOutboxNotice").text.includes(data.provider));
                tryVerify(() => !!findChild(list, "emailOutboxCancel-0")?.visible);
                tryVerify(() => !!findChild(list, "emailOutboxRetry-1")?.enabled);
                const review = findChild(list, "emailOutboxReview-0");
                verify(review.visible && review.enabled);
                if (["confirm", "undo-send", "send-later"].includes(data.state)) {
                    review.click();
                    const dialog = findChild(window, "emailConfirmSend");
                    tryCompare(dialog, "opened", true);
                    wait(ControlMetrics.popupDuration);
                    verify(dialog.title.includes(data.provider));
                    compare(findChild(dialog, "emailReviewBcc").value, mail.workshopDraft.bcc);
                    compare(findChild(dialog, "emailReviewGmailBcc").visible, data.provider === "Gmail");
                    compare(findChild(dialog, "emailReviewMicrosoftCopy").visible, data.provider === "Microsoft");
                    compare(findChild(dialog, "emailReviewSmtp").visible, ["SMTP", "Proton Mail Bridge"].includes(data.provider));
                    const button = findChild(dialog, "emailSendNow");
                    verify(button.visible && button.enabled);
                    const point = button.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + button.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + button.height <= window.height + 0.5);
                    if (data.state === "send-later") {
                        const later = findChild(dialog, "emailSendLater");
                        verify(later.visible && later.enabled);
                        later.click();
                        window.update();
                        verify(waitForRendering(dialog.contentItem));
                        verify(!button.visible && !button.enabled);
                        compare(findChild(dialog, "emailScheduleSummary").text, mail.scheduleFields(0, "").label);
                        for (const name of ["emailScheduleDate", "emailScheduleTime", "emailScheduleZoneSearch",
                                "emailScheduleZone", "emailScheduleSummary", "emailReviewBack", "emailScheduleConfirm"]) {
                            const control = findChild(dialog, name);
                            verify(control.visible && control.enabled, name);
                            const position = control.mapToItem(window.captureRoot, 0, 0);
                            verify(position.x >= -0.5 && position.x + control.width <= window.width + 0.5, name);
                            verify(position.y >= -0.5 && position.y + control.height <= window.height + 0.5, name);
                        }
                    } else if (data.state === "undo-send") {
                        button.click();
                        tryCompare(dialog, "visible", false);
                        const undo = findChild(window, "emailUndoSend");
                        const countdown = findChild(window, "emailSendCountdown");
                        verify(undo.visible && undo.enabled && countdown.visible);
                        verify(countdown.text.includes("10") && !countdown.text.includes(mail.workshopDraft.bcc));
                        for (const element of [undo, countdown]) {
                            const position = element.mapToItem(window.captureRoot, 0, 0);
                            verify(position.x >= -0.5 && position.x + element.width <= window.width + 0.5);
                            verify(position.y >= -0.5 && position.y + element.height <= window.height + 0.5);
                        }
                    }
                }
            }
        } else if (data.state === "sender" && data.style === "structured") {
            window.mail.profiles = profiles().map(row => senderProfile(Object.assign({}, row, {
                identity: row.profileId === "coastline" ? "alex@coastline.test" : row.identity
            })));
            window.mail.folders = folders();
            window.mail.messages = messages();
            const dialog = window.view.preferencesEditor;
            dialog.showPreferences();
            tryCompare(dialog, "opened", true);
            const control = findChild(dialog.contentItem, "emailDefaultIdentity-1");
            compare(control.displayText, "bookings@studio.test");
            if (data.layout === "compact") {
                control.forceActiveFocus();
                control.popup.open();
                tryCompare(control.popup, "opened", true);
                wait(ControlMetrics.popupDuration);
            }
        } else if (["templates", "template-editor"].includes(data.state)) {
            window.mail.profiles = [{profileId: "local", draftScope: "personal", accountName: "Studio"}];
            const open = findChild(window, "emailDraftTemplates");
            tryVerify(() => open.visible && open.enabled);
            open.click();
            const dialog = findChild(window, "emailTemplates");
            tryCompare(dialog, "opened", true);
            wait(ControlMetrics.popupDuration);
            const editing = data.state === "template-editor";
            if (editing)
                findChild(dialog, "emailTemplateEdit").click();
            const actions = editing ? ["Name", "Subject", "Body", "Save", "Cancel"]
                : ["Picker", "New", "Subject", "Body", "Edit", "Delete", "Use", "Cancel"];
            window.update();
            verify(waitForRendering(dialog.contentItem));
            for (const suffix of actions) {
                const control = findChild(dialog, "emailTemplate" + suffix);
                verify(control.visible, suffix);
                const point = control.mapToItem(window.captureRoot, 0, 0);
                verify(point.x >= 0 && point.x + control.width <= window.width, suffix);
                verify(point.y >= 0 && point.y + control.height <= window.height, suffix);
            }
        } else if (data.state === "formatting") {
            window.mail.profiles = [{profileId: "local", draftScope: "personal", accountName: "Personal"}];
            const list = findChild(window, "emailDraftList");
            tryCompare(list, "count", 1);
            list.currentIndex = 0;
            list.forceActiveFocus();
            keyClick(Qt.Key_Return);
            const body = findChild(window, "emailDraftBody");
            tryVerify(() => !!body?.visible);
            const start = body.text.indexOf("Saturday");
            verify(start >= 0);
            body.select(start, start + 8);
            const control = findChild(window, "emailDraftFormat");
            verify(control.enabled && control.visible);
            control.click();
            const menu = findChild(window, "emailFormattingMenu");
            tryCompare(menu, "opened", true);
            verify(waitForRendering(menu.contentItem));
        } else if (data.state === "drafts" || data.state === "composer") {
            window.mail.profiles = [{profileId: "local", draftScope: "personal", accountName: "Personal"}];
            const list = findChild(window, "emailDraftList");
            tryCompare(list, "count", 1);
            if (data.state === "composer") {
                list.currentIndex = 0;
                list.forceActiveFocus();
                keyClick(Qt.Key_Return);
                tryVerify(() => findChild(window, "emailDraftBody") !== null);
                compare(findChild(window, "emailSaveStatus").text, "Recovered");
            }
        } else if (conversation || searching || managing || junkFolder || ["headers", "unified", "alias", "sent", "reading", "cached", "retry", "received", "attachment-warning", "invitation", "rsvp", "confirmation", "links", "reply", "sender", "new-message", "compose-account"].includes(data.state)) {
            const sent = data.state === "sent";
            const alias = ["alias", "cached"].includes(data.state);
            const compose = ["new-message", "compose-account"].includes(data.state);
            const unified = compose || conversation || searching || managing || junkFolder || ["unified", "reading", "retry"].includes(data.state) || withFiles || sent;
            const role = junkFolder ? "junk" : sent ? "sent" : "inbox";
            const profileId = unified ? "unified-" + role : "coastline";
            const folderId = unified ? profileId : alias ? "creative" : "coastline-inbox";
            const rows = profiles().map(profile => ({
                accountName: data.state !== "reply" ? profile.accountName
                    : profile.profileId === "studio" ? profile.identity : "alex@coastline.test",
                profileId: profile.profileId, unread: profile.profileId === "studio" ? 1 : 2,
                statusText: "Headers available", draftScope: profile.profileId, syncEligible: true
            }));
            rows.unshift(...["inbox", "sent", "trash", "junk"].map((kind, index) => ({
                profileId: "unified-" + kind, accountName: ["All Inboxes", "All Sent", "All Trash", "All Junk"][index],
                unified: true, role: kind, syncEligible: true
            })));
            window.mail.profiles = compose || ["sender", "rsvp"].includes(data.state) ? rows.map(row => row.unified ? row : senderProfile(row)) : rows;
            window.mail.folders = unified ? [{profileId, folderId, name: rows.find(row => row.profileId === profileId).accountName, role}]
                : folders().filter(folder => folder.profileId === profileId)
                    .map(folder => Object.assign({}, folder, {unread: folder.role === "inbox" ? 2 : 0}))
                    .concat([{profileId, folderId: "trash", name: "Trash", role: "trash"},
                        {profileId, folderId: "creative", name: "Creative", role: "folder",
                         canIncludeInInbox: true, includedInInbox: true, unread: 2}]);
            window.mail.canFetchOlder = true;
            window.mail.messages = messages().filter(message => unified || message.profileId === profileId)
                .map(message => ({profileId, folderId, messageId: message.messageId,
                    subject: data.state === "confirmation" && message.messageId === "design" ? "Your event booking is confirmed"
                        : withFiles && message.messageId === "design" ? "Saturday print workshop"
                        : message.profileId === "studio" ? "Color proofs for the exhibition" : message.subject,
                    senderName: sent ? "Me" : message.senderName,
                    senderAddress: sent ? message.profileId === "studio" ? "hello@studio.test" : "art@coastline.test" : message.senderAddress,
                    unread: !sent && message.unread,
                    folderName: junkFolder ? message.profileId === "studio" ? "Junk Email" : "Spam" : unified ? sent ? "Sent" : message.messageId === "design" ? "Creative" : "Inbox" : "",
                    recipients: data.state === "sender" && message.messageId === "design" ? "workshop@coastline.test, morgan@example.test"
                        : data.state === "reply" && message.messageId === "design" ? "alex@coastline.test, morgan@example.test"
                        : sent ? message.senderAddress : message.profileId === "studio" ? "hello@studio.test"
                        : alias || (unified && message.messageId === "design") ? "art@coastline.test" : "hello@coastline.test",
                    accountName: data.state === "reply" ? rows.find(row => row.profileId === message.profileId).accountName
                        : unified ? message.profileId === "studio" ? "Studio" : "CoastLine" : "",
                    metadataOnly: true, flagged: message.flagged, receivedLabel: message.receivedLabel}));
            window.view.selectProfile(profileId);
            if (alias)
                window.view.selectFolder(profileId, folderId);
            tryCompare(window.view, "selectedFolderId", folderId);
            if (compose) {
                window.update();
                verify(waitForRendering(window.view));
                let right = 0;
                const actions = data.layout === "wide"
                    ? ["OpenMessage", "Refresh", "PreferencesButton", "Find", "NewMessage"]
                    : ["CompactBack", "NewMessage", "OpenMessage", "Refresh", "PreferencesButton", "Find"];
                for (const name of actions) {
                    const item = findChild(window, "email" + name);
                    verify(item.visible && item.enabled);
                    const p = item.mapToItem(window.captureRoot, 0, 0);
                    verify(p.x >= right - 0.5 && p.x + item.width <= window.width + 0.5, name);
                    verify(item.width >= item.implicitWidth - 0.5 && !item.contentItem.truncated, name);
                    right = p.x + item.width;
                }
                if (data.state === "compose-account") {
                    findChild(window, "emailNewMessage").click();
                    const dialog = findChild(window, "emailComposeDialog");
                    tryCompare(dialog, "opened", true);
                    const account = findChild(dialog, "emailComposeAccount");
                    account.activated(1);
                    verify(account.displayText.includes("bookings@studio.test"));
                    verify(findChild(dialog, "emailComposeStart").enabled);
                    verify(waitForRendering(dialog.contentItem));
                }
            } else if (conversation) {
                const [latest, ...others] = window.mail.messages;
                const arrival = new Date().setHours(10, 42, 0, 0);
                const incoming = Object.assign({}, latest, {conversationId: "design", conversationTruncated: false,
                    conversationSent: false, conversationContext: false, receivedAtUtcMs: arrival, folderName: "Inbox",
                    subject: "Saturday print workshop", conversationPreview: "The studio is booked for Saturday. Can you bring the new paper samples?"});
                const sentReply = Object.assign({}, incoming, {messageId: "answer", folderName: "Sent",
                    conversationSent: true, conversationContext: true, unread: false, flagged: false,
                    senderName: "Alex", senderAddress: "art@coastline.test", recipients: "avery@example.test",
                    receivedAtUtcMs: arrival - 45 * 60000});
                const first = Object.assign({}, incoming, {messageId: "first", flagged: false, unread: false,
                    receivedAtUtcMs: arrival - 90 * 60000});
                window.mail.messages = [incoming, first, ...others, sentReply];
                const list = findChild(window, "emailMessageList");
                tryCompare(list, "count", 4);
                tryVerify(() => !!list.itemAtIndex(0)?.summary);
                if (data.state === "expanded") {
                    list.itemAtIndex(0).click();
                    tryCompare(list, "count", 7);
                    tryVerify(() => !!list.itemAtIndex(0)?.modelData.opened);
                    const button = findChild(list.itemAtIndex(0), "emailSelectConversation-0");
                    tryVerify(() => button.visible && button.enabled);
                    const p = button.mapToItem(list, 0, 0);
                    verify(p.x >= 0 && p.x + button.width <= list.width + 0.5);
                    if (!window.view.compact) {
                        window.view.selectMessage("design");
                        window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                            replyReady: true, plainText: "Hi Alex,\n\nThe studio is booked for Saturday. Can you bring the new paper samples? I’ll take care of the prints and the sign-up sheet.\n\nThanks,\nAvery"};
                    }
                }
            } else if (searching) {
                const field = findChild(window, "emailMessageSearch");
                tryVerify(() => field.visible && field.enabled);
                field.text = "workshop";
                if (data.state === "search") {
                    field.accepted();
                    verify(window.mail.searchActive);
                    const excerpts = ["Here are the workshop proofs. I’ve attached the revised illustrations.",
                        "The photo workshop will start by the lake on Saturday.",
                        "One more day to register for the workshop.",
                        "Can you print the workshop cards on thicker paper?"];
                    const subjects = ["Saturday workshop", "Mountain wallpaper studies", "This week at a glance", "Workshop cards"];
                    window.mail.messages = window.mail.messages.map((message, i) => Object.assign({}, message,
                        {subject: subjects[i], searchSnippet: excerpts[i], hasAttachments: i === 0}));
                    const list = findChild(window, "emailMessageList");
                    tryVerify(() => !!list.itemAtIndex(0)?.snippet);
                    verify(findChild(list.itemAtIndex(0), "emailResultSnippet-0").text.includes("<u>"));
                    compare(findChild(window, "emailSearchScope").text, "All accounts");
                    if (!window.view.compact) {
                        window.view.selectMessage("design");
                        window.mail.reading = {messageId: "design", state: "cached", sourceScope: "coastline",
                            replyReady: true, plainText: "Hi Alex,\n\n" + excerpts[0] + "\n\nSee you on Saturday,\nAvery"};
                    }
                } else {
                    const button = findChild(window, "emailSearchFilters");
                    verify(button.visible && button.enabled);
                    button.click();
                    const dialog = findChild(window, "emailSearchDialog");
                    tryCompare(dialog, "opened", true);
                    findChild(dialog, "emailSearchFromDate").text = "2026-11-01";
                    findChild(dialog, "emailSearchExclude").text = "cancelled";
                    findChild(dialog, "emailSearchToDate").text = "2026-12-17";
                    findChild(dialog, "emailSearchAttachments").click();
                    if (data.state === "history") {
                        findChild(dialog, "emailSearchHistory").click();
                        tryVerify(() => !!findChild(dialog.contentItem, "emailRecentSearch-0")?.visible);
                    }
                    wait(ControlMetrics.popupDuration);
                    const action = findChild(dialog, data.state === "filters" ? "emailApplySearch" : "emailClearSearchHistory");
                    if (data.state === "filters") {
                        const excluded = findChild(dialog, "emailSearchExclude");
                        verify(excluded.visible && excluded.enabled);
                        const p = excluded.mapToItem(window.captureRoot, 0, 0);
                        verify(p.x >= -0.5 && p.x + excluded.width <= window.width + 0.5);
                        verify(p.y >= -0.5 && p.y + excluded.height <= window.height + 0.5);
                    }
                    verify(action.enabled && action.visible);
                    const point = action.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + action.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + action.height <= window.height + 0.5);
                }
            } else if ((!managing || !window.view.compact) && data.state !== "all-junk") {
                window.view.selectMessage("design");
                verify(findChild(window, "emailReaderMetadataCopy").visible);
            }
            if (managing) {
                if (!window.view.compact)
                    window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                        replyReady: true, plainText: messages()[0].bodyText};
                const panel = findChild(window, window.view.compact ? "emailCompactMessages" : "emailWideMessages");
                tryVerify(() => panel.canSelect);
                findChild(panel, "emailSelectMessages").click();
                panel.toggle(0);
                panel.toggle(["move", "organize"].includes(data.state) ? 1 : 3);
                if (data.state === "flag-retry") {
                    findChild(panel, "emailBulk-star").click();
                    tryVerify(() => findChild(window, "emailRetryFlags").visible);
                    compare(panel.selection.length, 1);
                }
                tryVerify(() => findChild(panel, "emailBulk-star").visible);
                if (junkReview || ["organize", "move", "undo"].includes(data.state)) {
                    findChild(panel, "emailOrganizeSelection").click();
                    const dialog = findChild(window, "emailOrganization");
                    tryCompare(dialog, "opened", true);
                    const options = findChild(dialog, "emailOrganizationOptions");
                    if (junkReview) {
                        const index = options.model.findIndex(row => row.action === data.state);
                        verify(index >= 0);
                        tryVerify(() => !!options.itemAtIndex(index));
                        options.itemAtIndex(index).click();
                        const confirm = findChild(dialog, "emailJunkConfirm");
                        tryVerify(() => confirm.visible && confirm.enabled);
                        verify(findChild(dialog, "emailJunkDisclosure").text.includes("Microsoft"));
                        verify(dialog.height <= window.height && dialog.width <= window.width);
                    } else if (data.state !== "organize") {
                        const index = data.state === "move" ? 1 : 0;
                        tryVerify(() => !!options.itemAtIndex(index));
                        options.itemAtIndex(index).click();
                    }
                    if (data.state === "move")
                        tryCompare(options, "count", 5);
                    if (data.state === "undo")
                        tryVerify(() => findChild(window, "emailUndoOrganization").visible);
                    wait(ControlMetrics.popupDuration);
                }
            } else if (data.state === "links") {
                const links = [
                    {label: "Workshop schedule", host: "studio.test", url: "https://studio.test/schedule", warning: "", canOpen: true},
                    {label: "https://studio.test/proofs", host: "printshop.test",
                     url: "https://printshop.test/gallery/Lakeside%20proofs?view=grid&set=morning",
                     warning: "The link text names a different site.", canOpen: false},
                    {label: "Contact us", host: "studio.test", url: "https://studio.test/contact", warning: "", canOpen: true}
                ];
                window.mail.reading = {messageId: "design", state: "cached", sourceScope: "coastline", replyReady: true,
                    plainText: "Hi Alex,\n\nThe new gallery proofs are online. See the workshop schedule for details.", links};
                const reader = findChild(window, window.view.compact ? "emailCompactReader" : "emailWideReader");
                const action = findChild(reader, "emailReviewLinks");
                tryVerify(() => action.visible && action.enabled);
                action.click();
                const dialog = findChild(window, "emailLinkReview");
                tryCompare(dialog, "opened", true);
                findChild(dialog, "emailLinkNext").click();
                compare(findChild(dialog, "emailLinkHost").text, links[1].host);
                verify(!findChild(dialog, "emailLinkOpen").enabled);
                compare(findChild(dialog, "emailLinkDestination").text, links[1].url);
                compare(window.mail.openedLinks, 0);
                verify(waitForRendering(dialog.contentItem));
                for (const name of ["Host", "Label", "Warning", "Destination", "Open", "Cancel"]) {
                    const item = findChild(dialog, "emailLink" + name);
                    verify(item.visible);
                    compare(item.enabled, name !== "Open");
                    const point = item.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + item.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + item.height <= window.height + 0.5);
                }
            } else if (["reading", "cached"].includes(data.state)) {
                const plainText = "Hi Alex,\n\nThe updated design is ready for review. I’ve added the final color proofs to the shared folder, along with a few notes on spacing.\n\nCan we meet at the studio on Friday at 10? I’ll bring the paper samples so we can compare them by the window.\n\nThanks,\nAvery";
                window.mail.reading = {messageId: "design", state: alias ? "cached" : "loaded",
                    sourceScope: "coastline", replyReady: true, plainText};
                compare(findChild(window, "emailBody").text, plainText);
            } else if (data.state === "attachment-warning") {
                const attachments = [
                    {id: "proof", name: "Print workshop.pdf", mimeType: "application/pdf", size: 98304, downloadable: true},
                    {id: "update", name: "Update proofs.sh", mimeType: "text/plain", size: 1317, downloadable: true}
                ];
                window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                    replyReady: true, attachments, plainText: "Here are the latest proofs for Saturday."};
                window.mail.receivedStore.items = [
                    Object.assign({}, attachments[0], {warning: "The file contents do not match the filename."}),
                    Object.assign({}, attachments[1], {warning: "This file looks like a script. It could run commands."})
                ];
                const panel = findChild(window, "emailReceivedAttachments");
                tryVerify(() => !!findChild(panel, "emailReceivedSaveAll")?.enabled);
                findChild(panel, "emailReceivedSaveAll").click();
                const dialog = findChild(panel, "emailAttachmentWarnings");
                tryCompare(dialog, "opened", true);
                compare(dialog.warnings.length, 2);
                verify(!findChild(panel, "emailAttachmentSaveFolder").visible);
                verify(waitForRendering(dialog.contentItem));
                for (const name of ["Name-0", "Reason-0", "Name-1", "Reason-1", "Cancel", "Continue"]) {
                    const item = findChild(dialog.contentItem, "emailAttachmentWarning" + name);
                    verify(item.visible && item.enabled);
                    const point = item.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + item.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + item.height <= window.height + 0.5);
                }
            } else if (data.state === "confirmation") {
                window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                    replyReady: true, calendarEligible: true, calendarSuggestion: {title: "Saturday print workshop",
                        when: "Saturday, January 16, 2027 · 10:00 AM – 12:00 PM · America/Detroit", location: "42 Main Street, Detroit, MI",
                        external: false, estimatedEnd: false},
                    plainText: "Hi Alex,\n\nYour booking is confirmed. We’ll bring the paper and ink.\n\nEvent: Saturday print workshop\nWhen: 16 Jan 2027, 10 AM – 12 PM America/Detroit\nLocation: 42 Main Street, Detroit, MI"};
                const reader = findChild(window, window.view.compact ? "emailCompactReader" : "emailWideReader");
                const card = findChild(reader, "emailCalendarSuggestion");
                tryVerify(() => card.visible && card.enabled);
                verify(waitForRendering(reader));
                for (const key of ["Title", "Time", "Location", "Actions", "Add", "Dismiss"]) {
                    const item = findChild(card, "emailCalendarSuggestion" + key);
                    verify(item.visible && item.enabled, key);
                    const p = item.mapToItem(window.captureRoot, 0, 0);
                    verify(p.x >= -0.5 && p.x + item.width <= window.width + 0.5, key);
                    verify(p.y >= -0.5 && p.y + item.height <= window.height + 0.5, key);
                }
                compare(window.mail.calendarRequests, 0);
            } else if (data.state === "invitation" || data.state === "rsvp") {
                if (data.state === "rsvp")
                    window.mail.invitationIdentities = window.mail.profiles.find(row => row.profileId === "coastline").identities.slice(0, 2);
                const file = {id: "invitation", name: "Print workshop.ics", mimeType: "text/calendar",
                    size: 1271, downloadable: true};
                window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline",
                    replyReady: true, calendarEligible: true, attachments: [file], plainText: "We’ll be in Room 203 on Saturday. See you there!"};
                window.mail.receivedStore.items = [file];
                const panel = findChild(window, "emailReceivedAttachments");
                tryVerify(() => !!findChild(panel, "emailReceivedPreview-0")?.enabled);
                findChild(panel, "emailReceivedPreview-0").click();
                const dialog = findChild(panel, "emailAttachmentDialog");
                tryCompare(dialog, "opened", true);
                compare(findChild(dialog, "emailInvitationTitle").text, "Saturday print workshop");
                compare(findChild(dialog, "emailInvitationMethod").text, "Invitation");
                verify(!findChild(dialog, "emailAttachmentText").visible);
                verify(waitForRendering(dialog.contentItem));
                for (const name of ["emailInvitationTitle", "emailInvitationTime", "emailInvitationLocation",
                                    "emailInvitationOrganizer", "emailInvitationAdd", "emailInvitationOpenDay", "emailAttachmentSaveAs",
                                    "emailAttachmentClose"]) {
                    const item = findChild(dialog, name);
                    verify(item.visible && item.enabled);
                    const point = item.mapToItem(window.captureRoot, 0, 0);
                    verify(point.x >= -0.5 && point.x + item.width <= window.width + 0.5);
                    verify(point.y >= -0.5 && point.y + item.height <= window.height + 0.5);
                }
                if (data.state === "rsvp") {
                    for (const name of ["accept", "tentative", "decline"]) {
                        const choice = findChild(dialog, "emailInvitation-" + name);
                        verify(choice.visible && choice.enabled && !choice.contentItem.truncated);
                    }
                    findChild(dialog, "emailInvitation-accept").click();
                    const response = findChild(window, "emailRsvpDialog");
                    tryCompare(response, "opened", true);
                    findChild(response, "emailRsvpIdentity").activated(1);
                    verify(waitForRendering(response.contentItem));
                    for (const key of ["Title", "Organizer", "Identity", "Disclosure", "Cancel", "Create"]) {
                        const item = findChild(response, "emailRsvp" + key);
                        verify(item.visible && item.enabled, key);
                        const p = item.mapToItem(window.captureRoot, 0, 0);
                        verify(p.x >= -0.5 && p.x + item.width <= window.width + 0.5, key);
                        verify(p.y >= -0.5 && p.y + item.height <= window.height + 0.5, key);
                    }
                    compare(window.mail.calendarRequests, 0);
                }
            } else if (withFiles) {
                const attachments = [
                    {id: "proof", name: "Print workshop.pdf", mimeType: "application/pdf", size: 98304, downloadable: true},
                    {id: "sky", name: "Lakefront at dusk.png", mimeType: "image/png", size: 2211840, downloadable: true},
                    {id: "plan", name: "Studio layout.jpg", mimeType: "image/jpeg", size: 344064, downloadable: true}
                ];
                window.mail.reading = {messageId: "design", state: "loaded", sourceScope: "coastline", replyReady: true, attachments,
                    plainText: "Hi Alex,\n\nHere are the proofs and the updated studio plan for Saturday. Let me know which print you prefer."};
                window.mail.receivedStore.items = [attachments[0]];
                if (data.state === "sender")
                    window.mail.reading = Object.assign({}, window.mail.reading, {replyIdentityId: "coastline-1"});
                if (data.state === "reply" || data.state === "sender") {
                    exerciseReply(window, data);
                } else if (data.layout === "wide" && ["fluid", "simple"].includes(data.style))
                    window.mail.transfer = {id: "sky", state: "downloading", progress: 64};
                else if (data.layout === "compact" && ["fluid", "structured"].includes(data.style))
                    window.mail.transfer = {id: "sky", state: "failed"};
                if (data.state === "received") {
                    const panel = findChild(window, "emailReceivedAttachments");
                    tryVerify(() => panel?.height > 140 && panel.width > 240);
                    if (data.layout === "compact" && data.style === "precise") {
                        findChild(panel, "emailReceivedSaveAll").click();
                        tryCompare(findChild(panel, "emailReceivedConfirm"), "opened", true);
                    }
                }
            } else if (data.state === "retry") {
                window.mail.reading = {messageId: "design", state: "unavailable", plainText: ""};
                verify(findChild(window, "emailReadMessage").visible);
            }
        } else if (data.state !== "empty") {
            window.mail.profiles = profiles();
            window.mail.folders = folders();
            window.mail.messages = messages();
            tryCompare(window.view, "selectedProfileId", "coastline");
            tryCompare(window.view, "selectedFolderId", "coastline-inbox");
        } else {
            waitForRendering(window.view);
            const banner = findChild(window, "emailFoundationBanner");
            verify(banner !== null);
            let bottom = 0;
            for (const objectName of ["emailFoundationIcon", "emailStateHeading",
                                      "emailFoundationCopy",
                                      "emailFoundationOpenAccounts"]) {
                const child = findChild(window, objectName);
                verify(child !== null);
                const position = child.mapToItem(banner, 0, 0);
                verify(position.x >= -0.5);
                verify(position.y >= -0.5);
                verify(position.x + child.width <= banner.width + 0.5);
                verify(position.y + child.height <= banner.height + 0.5);
                verify(position.y >= bottom - 0.5);
                bottom = position.y + child.height;
                verify(Math.abs(position.x + child.width / 2 - banner.width / 2) <= 1,
                       objectName + " is not centered in the setup panel");
            }
        }
        if (data.state === "error") {
            window.mail.ready = false;
            window.mail.errorMessage = "Emaild could not reload its local status. No mailbox data was changed.";
        } else if (data.state === "preferences") {
            window.view.preferencesEditor.showPreferences();
            window.view.preferencesEditor.draftDensity = "compact";
            tryCompare(window.view.preferencesEditor, "opened", true);
        } else if (data.state === "reader") {
            window.view.selectMessage("design");
            if (window.view.compact)
                compare(window.view.compactPage, 2);
        }

        // The initial draft page can already be idle after loading its list.
        // Request a frame explicitly before capturing the polished view.
        window.update();
        verify(waitForRendering(window.view));
        wait(120);
        const path = "/tmp/hyprshelld-emaild-scale-"
            + Math.round(window.view.Screen.devicePixelRatio * 100) + "-" + data.tag + ".png";
        let complete = false;
        let saved = false;
        window.captureRoot.grabToImage(result => {
            saved = result.saveToFile(path);
            complete = true;
        }, Qt.size(window.width, window.height));
        tryVerify(() => complete, 5000);
        verify(saved, path);
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ShellTheme.previewMode = "";
        ControlMetrics.active = false;
    }
}
