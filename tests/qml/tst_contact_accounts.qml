pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import "../../src/contacts" as Contacts
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "ContactAccounts"
    when: windowShown
    Component {
        id: harness
        ApplicationWindow {
            id: host
            width: 444
            height: 514
            visible: true
            property alias page: page
            property alias client: fake
            property alias books: books
            QtObject {
                id: fake
                property bool busy: false
                property bool paused: false
                property bool removed: false
                property bool writable: true
                property bool conflict: false
                property bool remoteGone: false
                property bool connected: true
                property bool failed: false
                property var actions: []
                property var last: null
                signal finished(var reply)
                signal refreshNeeded()
                function request(operation) {
                    if (busy) return false;
                    busy = true;
                    actions = actions.concat(operation.action);
                    last = Object.assign({}, operation);
                    delete last.password;
                    const rows = [{id: "one", label: "Studio <b>group</b>", selected: true, writable: true},
                                  {id: "two", label: "Clients", selected: false, writable: false}];
                    const account = {id: "a", generation: "stamp", label: "Studio", provider: "fastmail",
                        books: rows, paused: false};
                    const contact = {id: "first", revision: 8, displayName: "Taylor", firstName: "Taylor",
                        notes: "Local changes", emails: [], phones: [], addresses: [], details: [],
                        bookKey: "alpha", pending: true, conflict,
                        remoteCard: remoteGone ? null : {displayName: "Server name", emails: [], phones: [], addresses: []}};
                    Qt.callLater(() => {
                        if (!fake) return;
                        fake.busy = false;
                        if (failed)
                            finished({ok: false, error: "Offline"});
                        else if (operation.action === "status")
                            finished({ok: true, accounts: connected ? [account] : []});
                        else if (operation.action === "discover")
                            finished({ok: true, books: rows, token: "preview"});
                        else if (operation.action === "books")
                            finished({ok: true, books: [{key: "alpha", label: "Studio", accountLabel: "Fastmail",
                                paused, removed, writable, pending: 1, conflicts: conflict ? 1 : 0}]});
                        else if (operation.action === "listOnline")
                            finished({ok: true, items: [contact], total: 1});
                        else
                            finished({ok: true});
                    });
                    return true;
                }
            }
            Settings.OnlineAccountsPage {
                id: page
                anchors.fill: parent
                serviceAvailable: true
                storeReady: true
                contactAccounts: fake
                accounts: [{id: "a", displayName: "Studio", provider: "fastmail", status: "connected"}]
            }
            Contacts.ContactBooks {
                id: books
                online: fake
                photoTool: null
                blocked: false
            }
        }
    }

    function setup() {
        const window = createTemporaryObject(harness, null);
        const dialog = findChild(window, "accountContactsDialog");
        tryCompare(dialog, "loaded", true);
        return window;
    }

    function test_discoverAndSelect() {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        findChild(window, "onlineAccountsContactsManage").click();
        tryCompare(dialog, "ready", true);
        control("Add").click();
        control("Provider").select(1);
        control("Label").text = "Contacts";
        control("Login").text = "fixture";
        control("Endpoint").text = "http://example.test/";
        control("Password").text = "fixture-only";
        verify(!control("Submit").enabled);
        control("Endpoint").text = "https://example.test/";
        control("Submit").click();
        compare(control("Password").text, "");
        tryCompare(dialog, "page", "connect");
        compare(fake.last.provider, "custom");
        verify(!control("Submit").enabled);
        control("Book1").click();
        control("Submit").click();
        compare(fake.last, {action: "connect", token: "preview", selected: ["two"]});
        tryCompare(dialog, "page", "accounts");
        tryCompare(dialog, "ready", true);
        control("Books0").click();
        control("Book0").click();
        control("Submit").click();
        compare(fake.last, {action: "select", id: "a", generation: "stamp", selected: []});
        tryCompare(dialog, "page", "accounts");
        tryCompare(dialog, "ready", true);
        control("Pause0").click();
        control("Submit").click();
        compare(fake.last, {action: "pause", id: "a", generation: "stamp", paused: true});
        tryCompare(dialog, "page", "accounts");
        tryCompare(dialog, "ready", true);
        control("Disconnect0").click();
        control("Back").click();
        verify(!fake.actions.includes("remove"));
        control("Disconnect0").click();
        control("Submit").click();
        compare(fake.last, {action: "remove", id: "a", generation: "stamp"});
        tryCompare(dialog, "ready", true);
    }

    function test_linkAndCancelDiscovery() {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        window.page.selectedAccountId = "a";
        verify(!findChild(window, "onlineAccountsRemove").enabled);
        fake.connected = false;
        fake.refreshNeeded();
        tryCompare(dialog, "ready", true);
        findChild(window, "onlineAccountsContactsConnect").click();
        tryCompare(dialog, "page", "discover");
        control("Login").text = "fixture";
        control("Password").text = "fixture-only";
        control("Submit").click();
        compare(fake.last.accountId, "a");
        compare(fake.last.provider, "fastmail");
        tryCompare(dialog, "page", "connect");
        control("Back").click();
        compare(fake.last, {action: "cancel", token: "preview"});
        tryCompare(dialog, "ready", true);
        verify(!fake.actions.includes("connect"));
    }

    function showBook(window) {
        const books = window.books;
        books.show({bookKey: "alpha", id: "first", displayName: "Taylor"});
        tryVerify(() => !!books.card && books.ready);
        return books;
    }

    function test_offlineEdit() {
        const window = setup();
        const fake = window.client;
        const books = showBook(window);
        const control = suffix => findChild(books, "online" + suffix);
        control("Edit").click();
        const editor = control("Editor");
        verify(editor.visible);
        verify(!findChild(editor, "contactFavorite").visible);
        verify(!findChild(editor, "contactPrivateNote").visible);
        findChild(editor, "contactFirstName").text = "Jamie";
        fake.failed = true;
        findChild(editor, "contactsSave").click();
        tryCompare(books, "error", "Offline");
        verify(books.editing);
        compare(fake.last.action, "saveOnline");
        compare(fake.last.card.revision, 8);
        compare(fake.last.card.firstName, "Jamie");
        for (const key of ["favorite", "lists", "privateNote"])
            verify(!(key in fake.last.card));
        fake.failed = false;
        findChild(editor, "contactsSave").click();
        tryCompare(books, "editing", false);
        tryVerify(() => books.ready && books.items.length > 0);
        control("Sync").click();
        tryVerify(() => fake.actions.includes("sync"));
    }

    function test_recoverRemovedAndReadOnly() {
        const window = setup();
        const fake = window.client;
        fake.removed = true;
        fake.writable = false;
        const books = showBook(window);
        verify(!findChild(books, "onlineEdit").visible);
        verify(!findChild(books, "onlineDelete").visible);
        findChild(books, "onlineRecover").click();
        compare(fake.last, {action: "recoverOnline", key: "alpha", id: "first", revision: 8});
        tryCompare(books, "card", null);
    }

    function test_conflict_data() {
        return [{tag: "both", gone: false}, {tag: "deleted", gone: true}];
    }

    function test_conflict(data) {
        const window = setup();
        const fake = window.client;
        fake.conflict = true;
        fake.remoteGone = data.gone;
        const books = showBook(window);
        const control = suffix => findChild(books, "online" + suffix);
        verify(!control("Edit").visible);
        compare(control("KeepBoth").visible, !data.gone);
        if (!data.gone) {
            control("Compare").select(1);
            verify(books.server);
            control("KeepBoth").click();
        } else {
            control("KeepLocal").click();
        }
        const dialog = control("Confirm");
        tryCompare(dialog, "opened", true);
        dialog.accept();
        tryVerify(() => fake.actions.includes("resolveOnline"));
        tryCompare(books, "card", null);
    }
}
