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
                property bool registered: false
                property bool holdBrowser: false
                property bool jmap: false
                property bool google: false
                property var lastChange: null
                property var actions: []
                property var last: null
                signal finished(var reply)
                signal refreshNeeded()
                function cancelSignIn() {
                    busy = false;
                    finished({ok: false, error: "Cancelled"});
                }
                function request(operation) {
                    if (busy) return false;
                    busy = true;
                    actions = actions.concat(operation.action);
                    last = Object.assign({}, operation);
                    delete last.password;
                    if (operation.action === "discover" && ["fastmail-jmap", "google"].includes(operation.provider) && holdBrowser)
                        return true;
                    if (["saveOnline", "createGroup"].includes(operation.action))
                        lastChange = last;
                    const rows = [{id: "one", label: "Studio <b>group</b>", selected: true, writable: true},
                                  {id: "two", label: "Clients", selected: false, writable: false, shared: true}];
                    const account = {id: "a", generation: "stamp", label: "Studio", provider: "fastmail",
                        books: rows, paused: false, jmapAllowed: true};
                    const contact = {id: "first", revision: 8, displayName: "Taylor", firstName: "Taylor",
                        notes: "Local changes", emails: [], phones: [], addresses: [], details: [],
                        bookKey: "alpha", pending: true, conflict, groups: [], books: ["one"],
                        remoteCard: remoteGone ? null : {displayName: "Server name", emails: [], phones: [], addresses: []}};
                    Qt.callLater(() => {
                        if (!fake) return;
                        fake.busy = false;
                        if (failed)
                            finished({ok: false, error: "Offline"});
                        else if (operation.action === "status")
                            finished({ok: true, accounts: connected ? [account] : [],
                                fastmailRegistered: registered, googleRegistered: registered});
                        else if (operation.action === "discover" && operation.provider === "google")
                            finished({ok: true, books: [{id: "contacts", label: "Contacts", writable: operation.writable}], token: "preview"});
                        else if (operation.action === "discover")
                            finished({ok: true, books: rows, token: "preview"});
                        else if (operation.action === "books")
                            finished({ok: true, books: [{key: "alpha", label: "Studio", accountLabel: "Fastmail",
                                provider: google ? "google" : jmap ? "fastmail-jmap" : "fastmail", sourceId: "one",
                                siblings: [{id: "two", label: "Shared", writable: true}],
                                groups: [{id: "staff", label: "Studio", writable: true},
                                         {id: "readonly", label: "Clients", writable: false}],
                                paused, removed, writable, shared: true, pending: 1, conflicts: conflict ? 1 : 0}]});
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
        control("Provider").currentIndex = control("Provider").indexOfValue("custom");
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

    function test_cardDavPreset_data() {
        return [
            {tag: "Nextcloud subdirectory", provider: "nextcloud", input: "https://cloud.example.test/users/team/",
                url: "https://cloud.example.test/users/team/remote.php/dav/"},
            {tag: "Nextcloud DAV path", provider: "nextcloud", input: "https://cloud.example.test/remote.php/dav",
                url: "https://cloud.example.test/remote.php/dav/"},
            {tag: "iCloud", provider: "icloud", url: "https://contacts.icloud.com/"},
            {tag: "mailbox.org", provider: "mailbox-org", url: "https://dav.mailbox.org/carddav/"},
            {tag: "Synology port", provider: "synology", input: "https://nas.example.test:5001/dav/addressbook/home/",
                url: "https://nas.example.test:5001/dav/addressbook/home/"}
        ];
    }

    function test_cardDavPreset(data) {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        findChild(window, "onlineAccountsContactsManage").click();
        tryCompare(dialog, "ready", true);
        control("Add").click();
        control("Password").text = "fixture-only";
        control("Provider").currentIndex = control("Provider").indexOfValue(data.provider);
        compare(control("Password").text, "");
        compare(control("Endpoint").visible, !!data.input);
        control("Label").text = "Example";
        control("Login").text = "reader@example.test";
        control("Password").text = "fixture-only";
        if (data.input) {
            for (const invalid of ["http://example.test/", "https://user@example.test/book",
                    "https://example.test/book?item=1", "https://example.test/book#item"]) {
                control("Endpoint").text = invalid;
                verify(!control("Submit").enabled);
            }
            if (data.provider === "synology") {
                control("Endpoint").text = "https://nas.example.test:5001/";
                verify(!control("Submit").enabled);
            }
            control("Endpoint").text = data.input;
        }
        verify(control("Submit").enabled);
        control("Submit").click();
        compare(fake.last.url, data.url);
        compare(fake.last.provider, data.provider);
        compare(control("Password").text, "");
        tryCompare(dialog, "page", "connect");
        verify(!control("Submit").enabled);
        verify(!control("Book0").checked);
        verify(!control("Book1").checked);
        compare(control("Book1").text, "Clients · Shared · Read only");
        control("Book1").click();
        control("Submit").click();
        compare(fake.last, {action: "connect", token: "preview", selected: ["two"]});
        tryCompare(dialog, "ready", true);
    }

    function test_linkedCardDavPresets() {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        fake.connected = false;
        fake.refreshNeeded();
        tryCompare(dialog, "ready", true);
        window.page.selectedAccountId = "a";
        for (const kind of ["mailbox", "icloud", "synology", "nextcloud", "yahoo"]) {
            window.page.accounts = [{id: "a", displayName: "Saved", provider: kind, status: "connected",
                server: "https://cloud.example.test/tenant"}];
            compare(window.page.canLinkContacts, kind !== "yahoo");
            if (kind === "yahoo") break;
            findChild(window, "onlineAccountsContactsConnect").click();
            tryCompare(dialog, "opened", true);
            compare(dialog.route, kind === "mailbox" ? "mailbox-org" : kind);
            verify(!control("Provider").enabled);
            if (kind === "nextcloud") {
                verify(control("Endpoint").readOnly);
                compare(dialog.server, "https://cloud.example.test/tenant/remote.php/dav/");
            }
            dialog.close();
            tryCompare(dialog, "visible", false);
        }
    }

    function test_googleConsent_data() {
        return [{tag: "read only", write: false}, {tag: "edit", write: true}];
    }

    function test_googleConsent(data) {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        findChild(window, "onlineAccountsContactsManage").click();
        tryCompare(dialog, "ready", true);
        control("Add").click();
        control("Provider").currentIndex = control("Provider").indexOfValue("google");
        control("Label").text = "Google";
        verify(!control("Submit").enabled);
        verify(!control("Access").visible);
        verify(!control("Password").visible);
        control("Back").click();
        fake.registered = true;
        fake.refreshNeeded();
        tryCompare(dialog, "googleRegistered", true);
        control("Add").click();
        control("Provider").currentIndex = control("Provider").indexOfValue("google");
        control("Label").text = "Example";
        verify(control("Access").visible);
        compare(control("Access").currentIndex, 0);
        if (data.write)
            control("Access").select(1);
        control("Submit").click();
        compare(fake.last, {action: "discover", provider: "google", label: "Example", writable: data.write});
        tryCompare(dialog, "page", "connect");
        compare(control("Book0").text, data.write ? "Contacts · Can edit" : "Contacts · Read only");
        verify(!control("Submit").enabled);
        control("Book0").click();
        control("Submit").click();
        compare(fake.last, {action: "connect", token: "preview", selected: ["contacts"]});
        tryCompare(dialog, "ready", true);
    }

    function test_googleGroupMembership() {
        const window = setup();
        const fake = window.client;
        fake.google = true;
        const books = showBook(window);
        const control = suffix => findChild(books, "online" + suffix);
        control("Edit").click();
        const editor = control("Editor");
        verify(!findChild(editor, "contactType").visible);
        const add = findChild(editor, "contactDetailAdd");
        add.click();
        verify(!add.enabled);
        const label = findChild(editor, "contactDetailsLabel0");
        verify(label.readOnly);
        const field = findChild(editor, "contactDetailsValue0");
        field.text = "Tay";
        field.textEdited();
        control("Membership").click();
        const dialog = control("MembershipDialog");
        const item = suffix => findChild(dialog.contentItem, "online" + suffix);
        tryCompare(dialog, "opened", true);
        verify(!item("MembershipType").visible);
        tryVerify(() => !!item("Member0"));
        item("Member0").click();
        dialog.standardButton(Dialog.Apply).click();
        tryCompare(books, "ready", true);
        findChild(editor, "contactsSave").click();
        tryVerify(() => !!fake.lastChange);
        compare(fake.lastChange.card.groups, ["staff"]);
        compare(fake.lastChange.card.details, [{type: "nickname", value: "Tay", label: ""}]);
        verify(!("books" in fake.lastChange.card));
        verify(!("photo" in fake.lastChange.card));
        tryCompare(books, "editing", false);
    }

    function test_fastmailBrowserConsentAndCancellation() {
        const window = setup();
        const fake = window.client;
        const dialog = findChild(window, "accountContactsDialog");
        const control = suffix => findChild(dialog.contentItem, "contactsAccount" + suffix) || findChild(dialog, "contactsAccount" + suffix);
        fake.registered = true;
        fake.refreshNeeded();
        tryCompare(dialog, "fastmailRegistered", true);
        findChild(window, "onlineAccountsContactsManage").click();
        tryCompare(dialog, "ready", true);
        control("Reconnect0").click();
        control("Method").select(1);
        verify(!control("Submit").enabled);
        control("Replace").click();
        fake.holdBrowser = true;
        control("Submit").click();
        compare(fake.last, {action: "discover", accountId: "a", label: "Studio", provider: "fastmail-jmap", replaceRoute: true});
        verify(dialog.authorizing);
        control("Back").click();
        tryCompare(dialog, "error", "Cancelled");
        control("Back").click();
        control("Add").click();
        control("Label").text = "Other";
        verify(!control("Submit").enabled);
        control("Separate").click();
        fake.holdBrowser = false;
        control("Submit").click();
        compare(fake.last, {action: "discover", label: "Other", provider: "fastmail-jmap", confirmParallel: true});
        tryCompare(dialog, "page", "connect");
        verify(!control("Submit").enabled);
        control("Book0").click();
        control("Submit").click();
        compare(fake.last, {action: "connect", token: "preview", selected: ["one"]});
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

    function test_filterAndCreateGroup_data() {
        return [{tag: "Fastmail", google: false}, {tag: "Google", google: true}];
    }

    function test_filterAndCreateGroup(data) {
        const window = setup();
        const fake = window.client;
        fake.jmap = !data.google;
        fake.google = data.google;
        const books = showBook(window);
        const control = suffix => findChild(books, "online" + suffix);
        books.back();
        tryVerify(() => books.ready && books.listing);
        control("GroupFilter").activated(1);
        tryVerify(() => fake.last.group === "staff" && books.ready);
        control("NewGroup").click();
        const group = control("CreateGroup");
        tryCompare(group, "opened", true);
        const submit = findChild(group.footer, "onlineGroupSubmit");
        verify(!submit.enabled);
        findChild(group.contentItem, "onlineGroupName").text = "  Friends ";
        submit.click();
        tryVerify(() => !!fake.lastChange);
        compare(fake.lastChange, {action: "createGroup", key: "alpha", label: "Friends"});
        tryVerify(() => books.ready && fake.last.action === "listOnline");
    }

    function test_groupAndSharedBookEdit() {
        const window = setup();
        const fake = window.client;
        fake.jmap = true;
        const books = showBook(window);
        const control = suffix => findChild(books, "online" + suffix);
        control("Edit").click();
        control("Membership").click();
        const dialog = control("MembershipDialog");
        const item = suffix => findChild(dialog.contentItem, "online" + suffix);
        tryCompare(dialog, "opened", true);
        tryVerify(() => !!item("Member1"));
        verify(!item("Member1").enabled);
        item("Member0").click();
        dialog.reject();
        tryCompare(books, "ready", true);
        compare(books.memberGroups, []);
        control("Membership").click();
        tryCompare(dialog, "opened", true);
        tryVerify(() => !!item("Member0"));
        item("Member0").click();
        item("MembershipType").select(1);
        tryVerify(() => item("Member0")?.modelData.id === "two");
        item("Member0").click();
        dialog.standardButton(Dialog.Apply).click();
        tryCompare(books, "ready", true);
        compare(books.memberGroups, ["staff"]);
        compare(books.memberBooks, ["one", "two"]);
        findChild(control("Editor"), "contactsSave").click();
        const confirm = control("Confirm");
        tryCompare(confirm, "opened", true);
        verify(!fake.lastChange);
        confirm.accept();
        tryVerify(() => !!fake.lastChange);
        compare(fake.lastChange.action, "saveOnline");
        compare(fake.lastChange.card.books, ["one", "two"]);
        compare(fake.lastChange.card.groups, ["staff"]);
        tryCompare(books, "editing", false);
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
        verify(books.status(books.book).includes("Shared"));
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
