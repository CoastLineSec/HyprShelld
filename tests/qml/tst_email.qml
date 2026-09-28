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
                property bool busy: false
                property string errorMessage: ""
                property string notice: ""
                property var profiles: []
                property var folders: []
                property var messages: []
                property int refreshCount: 0
                property int accountsOpenCount: 0
                property string requestedProfileId: ""
                property string requestedFolderId: ""
                property string requestedMessageId: ""

                function selectProfile(profileId) { requestedProfileId = profileId; }
                function selectFolder(profileId, folderId) {
                    requestedProfileId = profileId;
                    requestedFolderId = folderId;
                }
                function selectMessage(messageId) { requestedMessageId = messageId; }
                function refresh() { refreshCount += 1; }
                function openOnlineAccounts() { accountsOpenCount += 1; }
            }

            QtObject {
                id: fakePreferences

                property bool available: true
                property bool busy: false
                property string errorMessage: ""
                property string density: "comfortable"
                property string readingPane: "right"
                property string lastDensity: ""
                property string lastReadingPane: ""
                signal saved()
                signal saveFailed()

                function save(nextDensity, nextReadingPane) {
                    lastDensity = nextDensity;
                    lastReadingPane = nextReadingPane;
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
    function cleanup() { ShellTheme.previewMode = ""; }

    function test_emptyStateNeedsExplicitAccountActivation() {
        const window = openWindow({}, false);
        compare(window.view.profiles.length, 0);
        compare(window.view.selectedProfileId, "");
        const banner = findChild(window, "emailFoundationBanner");
        verify(banner !== null);
        for (const objectName of ["emailFoundationIcon", "emailFoundationCopy",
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
            verify(Math.abs(position.y + child.height / 2 - banner.height / 2) <= 0.5,
                   objectName + " is not vertically centered in the banner");
        }
        const openAccounts = findChild(window, "emailFoundationOpenAccounts");
        verify(openAccounts !== null);
        mouseClick(openAccounts);
        compare(window.mail.accountsOpenCount, 1);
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

        list.refreshRequested();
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
}
