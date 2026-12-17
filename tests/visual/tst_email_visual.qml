pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/email" as EmailApp

TestCase {
    id: testCase
    name: "EmaildVisual"
    when: windowShown

    Component {
        id: harness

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
                property QtObject messagePreview: QtObject {}
                signal draftFinished(string operation, string scope, var result, string error)
                function requestDraft(operation, scope, values) {
                    const draft = {draftId: "local-one", revision: "1", interrupted: true,
                        subject: "Winter print workshop", to: "library@example.test",
                        cc: "morgan@example.test", bcc: "", updatedUtcMs: 1780416120000,
                        plainBody: "Hello,\n\nIs there still room in the Saturday printmaking class?\n\nThanks,\nAlex"};
                    if (operation === "list")
                        draftFinished(operation, scope, {drafts: [draft], hasMore: false}, "");
                    else if (operation === "get")
                        draftFinished(operation, scope, draft, "");
                }
                property bool busy: false
                property string errorMessage: ""
                property string notice: ""
                property var profiles: []
                property var folders: []
                property var messages: []
                property var reading: ({})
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
                signal saved()
                signal saveFailed()
                function save(density, readingPane) {}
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
        return rows;
    }

    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        const window = createTemporaryObject(harness, testCase, {
            width: data.layout === "wide" ? 1240 : 480,
            height: data.layout === "wide" ? 820 : data.layout === "minimum" ? 480 : 620
        });
        verify(window !== null);
        window.view.LayoutMirroring.enabled = data.layout === "rtl";
        window.view.LayoutMirroring.childrenInherit = true;

        if (data.state === "drafts" || data.state === "composer") {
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
        } else if (["headers", "unified", "alias", "sent", "reading", "cached", "retry"].includes(data.state)) {
            const sent = data.state === "sent";
            const alias = ["alias", "cached"].includes(data.state);
            const unified = ["unified", "reading", "retry"].includes(data.state) || sent;
            const role = sent ? "sent" : "inbox";
            const profileId = unified ? "unified-" + role : "coastline";
            const folderId = unified ? profileId : alias ? "creative" : "coastline-inbox";
            const rows = profiles().map(profile => ({
                accountName: profile.accountName, profileId: profile.profileId, unread: profile.profileId === "studio" ? 1 : 2,
                statusText: "Headers available", draftScope: profile.profileId, syncEligible: true
            }));
            rows.unshift(...["inbox", "sent", "trash"].map((kind, index) => ({
                profileId: "unified-" + kind, accountName: ["All Inboxes", "All Sent", "All Trash"][index],
                unified: true, role: kind, syncEligible: true
            })));
            window.mail.profiles = rows;
            window.mail.folders = unified ? [{profileId, folderId, name: sent ? "All Sent" : "All Inboxes", role}]
                : folders().filter(folder => folder.profileId === profileId)
                    .map(folder => Object.assign({}, folder, {unread: folder.role === "inbox" ? 2 : 0}))
                    .concat([{profileId, folderId: "trash", name: "Trash", role: "trash"},
                        {profileId, folderId: "creative", name: "Creative", role: "folder",
                         canIncludeInInbox: true, includedInInbox: true, unread: 2}]);
            window.mail.canFetchOlder = true;
            window.mail.messages = messages().filter(message => unified || message.profileId === profileId)
                .map(message => ({profileId, folderId, messageId: message.messageId,
                    subject: message.profileId === "studio" ? "Color proofs for the exhibition" : message.subject,
                    senderName: sent ? "Me" : message.senderName,
                    senderAddress: sent ? message.profileId === "studio" ? "hello@studio.test" : "art@coastline.test" : message.senderAddress,
                    unread: !sent && message.unread,
                    folderName: unified ? sent ? "Sent" : message.messageId === "design" ? "Creative" : "Inbox" : "",
                    recipients: sent ? message.senderAddress : message.profileId === "studio" ? "hello@studio.test"
                        : alias || (unified && message.messageId === "design") ? "art@coastline.test" : "hello@coastline.test",
                    accountName: unified ? message.profileId === "studio" ? "Studio" : "CoastLine" : "",
                    metadataOnly: true, flagged: message.flagged, receivedLabel: message.receivedLabel}));
            window.view.selectProfile(profileId);
            if (alias)
                window.view.selectFolder(profileId, folderId);
            tryCompare(window.view, "selectedFolderId", folderId);
            window.view.selectMessage("design");
            verify(findChild(window, "emailReaderMetadataCopy").visible);
            if (["reading", "cached"].includes(data.state)) {
                const plainText = "Hi Alex,\n\nThe updated design is ready for review. I’ve added the final color proofs to the shared folder, along with a few notes on spacing.\n\nCan we meet at the studio on Friday at 10? I’ll bring the paper samples so we can compare them by the window.\n\nThanks,\nAvery";
                window.mail.reading = {messageId: "design", state: alias ? "cached" : "loaded", plainText};
                compare(findChild(window, "emailBody").text, plainText);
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

    function cleanup() { ShellTheme.previewMode = ""; }
}
