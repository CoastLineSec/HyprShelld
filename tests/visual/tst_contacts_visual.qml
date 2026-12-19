pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/contacts" as Contacts

TestCase {
    id: test
    name: "ContactsVisual"
    when: windowShown

    Component {
        id: harness
        ApplicationWindow {
            id: window
            visible: true
            font.family: ShellTheme.fontFamily
            property alias view: view
            property alias capture: surface
            property var lastOperation: null
            property alias transfer: transfers
            property alias online: online
            QtObject {
                id: online
                property bool busy: false
                property string defaultKey: ""
                property bool unavailable: false
                property bool changed: false
                property var actions: []
                signal finished(var reply)
                signal booksChanged()
                function request(operation) {
                    if (busy) return false;
                    actions = actions.concat(operation.action);
                    busy = true;
                    Qt.callLater(() => {
                        busy = false;
                        if (operation.action === "defaultOnline") {
                            finished(unavailable ? {ok: false, error: "Default unavailable"}
                                : {ok: true, key: defaultKey, label: "Studio"});
                        } else if (operation.action === "books") {
                            finished({ok: true, defaultKey: changed ? "other" : defaultKey,
                                defaultLabel: "Studio", books: [{key: "studio", accountLabel: "Shoreline Press",
                                    provider: "google", label: "Studio", writable: true, serverWritable: true,
                                    pending: 3, intervalMinutes: 60}]});
                        } else if (operation.action === "listOnline") {
                            finished({ok: true, items: [], total: 0});
                        } else {
                            finished({ok: false, error: "Unexpected operation"});
                        }
                    });
                    return true;
                }
            }
            QtObject {
                id: transfers
                property bool busy: false
                property int applied: 0
                signal finished(string action, var result)
                function cancel() {}
                function applyImport(skip) {
                    applied = skip ? 1 : 2;
                    finished("import", {ok: true, imported: applied});
                }
                function applyRestore() {
                    applied = 12;
                    finished("restoreBackup", {ok: true});
                }
            }
            QtObject {
                id: client
                property var decision: null
                signal reviewEnded()
                function finishEmail(ok, mailbox) { decision = {ok, mailbox}; reviewEnded(); }
                property bool busy: false
                signal finished(var reply)
                function request(operation) {
                    window.lastOperation = operation;
                    busy = true;
                    const items = ["Avery Stone", "Jamie Chen", "Morgan Lee", "Noor Patel", "Quinn Bell"].map((name, i) => ({
                        id: String(i + 1), displayName: name, revision: 1, company: false,
                        firstName: name.split(" ")[0], lastName: name.split(" ")[1],
                        favorite: i === 0, deleted: false, organization: "Shoreline Press",
                        jobTitle: "Art director", notes: "Prefers a text before a call.",
                        privateNote: "Local only", lists: ["Studio"],
                        details: [{type: "birthday", label: "Birthday", value: "--02-29"}],
                        emails: [{label: "Personal", value: name.split(" ")[0].toLowerCase() + "@example.test"},
                                 {label: "Work", value: "studio" + i + "@example.test"}],
                        phones: [{label: "Mobile", value: "+1 313 555 0147"}],
                        addresses: [{label: "Home", value: "27 Harbor Walk\nDetroit, MI 48226"}]
                    }));
                    Qt.callLater(() => {
                        busy = false;
                        if (operation.action === "list")
                            finished({ok: true, items, total: items.length, lists: ["Studio"], smartLists: [], myCardId: "1"});
                        else if (operation.action === "shareEmail")
                            finished({ok: true});
                        else if (operation.action === "get")
                            finished({ok: true, card: items[1]});
                        else
                            finished({ok: false, error: "Unsaved changes"});
                    });
                    return true;
                }
            }
            Rectangle {
                id: surface
                anchors.fill: parent
                color: ShellTheme.canvas
                Contacts.ContactsView {
                    id: view
                    anchors.fill: parent
                    contacts: client
                    exchange: transfers
                    mailStore: client
                    mailReview: client
                }
            }
        }
    }

    function test_emailReview() {
        const window = createTemporaryObject(harness, null, {width: 440, height: 690});
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        const review = findChild(window, "contactMail");
        const request = {action: "access", profile: "a".repeat(64), label: "Personal"};
        verify(view.reviewEmail(request));
        tryVerify(() => review.opened);
        verify(!view.reviewEmail(request));
        verify(!view.requestClose());
        capture(window, "approval", true);
        findChild(review.footer, "contactMailConfirm").click();
        tryVerify(() => !review.visible);
        compare(window.lastOperation.action, "shareEmail");
        compare(window.lastOperation.profile, request.profile);
        compare(view.mailReview.decision.ok, true);
        verify(view.reviewEmail(Object.assign({}, request, {action: "pick"})));
        tryVerify(() => review.rows.length === 5 && review.opened);
        review.finish(true, "avery@example.test");
        tryVerify(() => !review.visible);
        compare(view.mailReview.decision.mailbox, "avery@example.test");
        verify(view.reviewEmail(Object.assign({}, request, {action: "create", address: "new@example.test"})));
        tryVerify(() => review.rows.length === 5 && review.opened);
        findChild(review.footer, "contactMailConfirm").click();
        tryVerify(() => view.editing);
        verify(view.unsavedChanges);
        verify(!view.reviewEmail(request));
        view.save();
        compare(window.lastOperation.card.emails[0].value, "new@example.test");
    }

    function test_linked() {
        const window = createTemporaryObject(harness, null, {width: 960, height: 740});
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        view.selectCard(Object.assign({}, view.items[0], {linkedIds: ["2"]}));
        tryVerify(() => view.sources.length === 2);
        compare(view.displayCard.emails.length, 4);
        verify(!findChild(view, "contactsEdit").visible);
        findChild(view, "contactsSource").activated(2);
        compare(view.sourceCard.displayName, "Jamie Chen");
        compare(view.displayCard.emails.length, 2);
        verify(findChild(view, "contactsEdit").visible);
        view.edit(view.sourceCard);
        compare(findChild(view, "contactFirstName").text, "Jamie");
        view.save();
        compare(window.lastOperation.card.id, "2");
        compare(window.lastOperation.card.privateNote, "Local only");
        compare(window.lastOperation.card.details[0].value, "--02-29");
        compare(window.lastOperation.card.lists, ["Studio"]);
        window.visible = false;
    }

    function test_card_data() {
        const rows = [];
        for (const style of ["fluid", "simple", "structured", "precise"])
            for (const width of [440, 1200])
                rows.push({tag: style + "-" + width, style, width});
        return rows;
    }

    function test_defaultBook() {
        const window = createTemporaryObject(harness, null, {width: 460, height: 700});
        const view = window.view;
        view.online = window.online;
        tryVerify(() => view.items.length === 5);
        const books = findChild(view, "contactsBooksDialog");
        const add = findChild(view, "contactsNew");
        add.click();
        tryCompare(view, "editing", true);
        verify(!books.visible);
        view.cancelEdit();
        window.online.defaultKey = "studio";
        window.online.unavailable = true;
        add.click();
        tryCompare(view, "error", "Default unavailable");
        verify(!view.editing);
        verify(!books.visible);
        window.online.unavailable = false;
        window.online.changed = true;
        add.click();
        tryVerify(() => books.opened && books.ready && !!books.error);
        verify(!view.editing);
        verify(!books.editing);
        books.close();
        tryCompare(view, "ready", true);
        findChild(view, "contactsLibrary").click();
        const local = findChild(view, "contactsNewLocal");
        tryVerify(() => local.visible);
        local.click();
        tryCompare(view, "editing", true);
        compare(window.online.actions.filter(action => action === "defaultOnline").length, 3);
        verify(!books.visible);
        verify(!window.online.actions.includes("sync"));
    }

    function test_preferences_data() { return test_card_data(); }

    function test_preferences(data) {
        const mode = ["fluid", "precise"].includes(data.style) ? "dark" : "light";
        ShellTheme.previewMode = mode;
        ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: mode,
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const window = createTemporaryObject(harness, null, {width: data.width, height: data.width === 440 ? 480 : 800});
        const view = window.view;
        view.online = window.online;
        window.online.defaultKey = "studio";
        tryVerify(() => view.items.length === 5 && view.ready);
        keyClick(Qt.Key_N, Qt.ControlModifier);
        const books = findChild(view, "contactsBooksDialog");
        tryVerify(() => books.opened && books.editing);
        verify(!view.editing);
        compare(books.key, "studio");
        compare(books.book.label, "Studio");
        keyClick(Qt.Key_Escape);
        tryVerify(() => books.listing && books.ready);
        verify(window.online.actions.includes("listOnline"));
        findChild(books, "onlinePreferences").click();
        const dialog = findChild(books, "onlinePreferencesDialog");
        tryVerify(() => dialog.opened);
        const interval = findChild(dialog.contentItem, "onlineInterval");
        tryVerify(() => interval.activeFocus);
        compare(interval.currentIndex, 3);
        const option = findChild(dialog.contentItem, "onlineMakeDefault");
        verify(option.checked);
        verify(dialog.width <= window.width && dialog.height <= window.height);
        capture(window, "preferences-" + data.tag, true);
        keyClick(Qt.Key_Tab);
        tryVerify(() => !interval.activeFocus);
        keyClick(Qt.Key_Escape);
        tryVerify(() => !dialog.visible);
        verify(!window.online.actions.includes("sync"));
        window.visible = false;
    }

    function test_exchange_data() { return test_card_data(); }

    function test_exchange(data) {
        const mode = ["fluid", "precise"].includes(data.style) ? "dark" : "light";
        ShellTheme.previewMode = mode;
        ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: mode,
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const window = createTemporaryObject(harness, null, {width: data.width, height: 760});
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        const dialog = findChild(window, "contactExchange");
        verify(dialog);
        dialog.share(view.items[0]);
        tryVerify(() => dialog.opened);
        const selected = dialog.filteredCard();
        compare(selected.emails.length, 1);
        compare(selected.emails[0].value, "avery@example.test");
        compare(selected.phones.length, 1);
        compare(selected.addresses.length, 0);
        compare(selected.details.length, 0);
        for (const key of ["displayName", "id", "revision", "privateNote", "notes", "photo", "lists"])
            verify(!(key in selected));
        capture(window, "share-" + data.tag, true);
        const address = dialog.choices.findIndex(item => item.key === "addresses");
        findChild(dialog.contentItem, "contactShareField" + address).click();
        compare(dialog.filteredCard().addresses.length, 1);
        dialog.reject();
        tryVerify(() => !dialog.active);

        view.undoCard = {id: "stale"};
        window.transfer.finished("previewImport", {ok: true, cards: view.items.slice(0, 2), duplicates: [true, false]});
        tryVerify(() => dialog.opened);
        compare(dialog.incoming, 1);
        compare(window.transfer.applied, 0);
        capture(window, "import-" + data.tag, true);
        findChild(dialog.contentItem, "contactsPreviewNext").click();
        compare(dialog.currentCard.displayName, "Jamie Chen");
        findChild(dialog.footer, "contactExchangeApply").click();
        compare(window.transfer.applied, 1);
        dialog.close();
        tryVerify(() => !dialog.active);
        tryVerify(() => !view.undoCard && view.ready);

        findChild(view, "contactsFiles").click();
        tryVerify(() => dialog.opened);
        window.transfer.finished("previewRestore", {ok: true, total: 12});
        verify(!findChild(dialog.footer, "contactExchangeApply").enabled);
        findChild(dialog.contentItem, "contactsRestoreConfirm").click();
        verify(findChild(dialog.footer, "contactExchangeApply").enabled);
        dialog.reject();
        compare(window.transfer.applied, 1);
        window.visible = false;
    }

    function capture(window, name, overlay) {
        window.update();
        verify(waitForRendering(window.view));
        wait(80);
        let saved = false;
        if (overlay) {
            grabImage(window.capture).save("/tmp/hyprshelld-contacts-" + name + ".png");
            return;
        }
        window.capture.grabToImage(result => {
            saved = result.saveToFile("/tmp/hyprshelld-contacts-" + name + ".png");
        });
        tryVerify(() => saved, 5000);
    }

    function test_card(data) {
        const mode = ["fluid", "precise"].includes(data.style) ? "dark" : "light";
        ShellTheme.previewMode = mode;
        ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: mode,
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const window = createTemporaryObject(harness, null, {width: data.width, height: 800});
        verify(window);
        const view = window.view;
        tryVerify(() => view.items.length === 5);
        view.selectCard(view.items[0]);
        tryVerify(() => !!view.selected);
        compare(view.selected.displayName, "Avery Stone");
        capture(window, data.tag);
        view.edit(view.selected);
        tryCompare(view, "editing", true);
        const field = findChild(view, "contactFirstName");
        verify(field);
        compare(field.text, "Avery");
        capture(window, "edit-" + data.tag);
        field.forceActiveFocus();
        keyClick(Qt.Key_End);
        keyClick(Qt.Key_X);
        tryCompare(view, "unsavedChanges", true);
        view.save();
        tryVerify(() => window.lastOperation.action === "save");
        compare(window.lastOperation.card.emails.length, 2);
        compare(window.lastOperation.card.addresses[0].value, "27 Harbor Walk\nDetroit, MI 48226");
        wait(25);
        verify(view.editing);
        verify(view.unsavedChanges);
        window.visible = false;
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ShellTheme.previewMode = "";
        ControlMetrics.active = false;
    }
}
