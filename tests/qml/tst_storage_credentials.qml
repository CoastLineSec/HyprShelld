pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/files" as Files

TestCase {
    id: test
    name: "StorageCredentials"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 760
            height: 610
            visible: true
            property alias dialog: dialog
            property alias storage: storage
            property alias shortcuts: shortcuts
            property string opened: ""

            QtObject {
                id: storage
                property bool busy: false
                property string server: ""
                property string error: ""
                property var items: []
                property var prompt: ({})
                property int challenge: 0
                property int cancellations: 0
                property var calls: []
                signal openRequested(string path)
                signal credentialWarning(string message)

                property int discoveries: 0
                function discover() { ++discoveries; }
                function connectPin(address) {
                    calls = [...calls, ["connect", address]];
                    error = calls.length === 1 ? "Offline" : "";
                    if (!error)
                        ask();
                }
                function devices() {}
                function ask(network = true) {
                    busy = true;
                    prompt = {
                        target: network ? "smb://nas.local/Photos" : "USB drive",
                        user: network ? "Alex" : "", domain: network ? "STUDIO" : "",
                        needsUser: network, needsDomain: network, needsPassword: true,
                        guest: network, canRemember: network, challenge: ++challenge
                    };
                }
                function listSaved() {
                    prompt = Object.assign({}, prompt, {accounts: [
                        {id: "one", user: "Alex", domain: "STUDIO", lifetime: "session"},
                        {id: "two", user: "Blake", domain: "", lifetime: "permanent"}
                    ]});
                }
                function authenticate(user, domain, secret, guest, lifetime) {
                    calls = [...calls, [user, domain, secret.length, guest, lifetime]];
                    prompt = {};
                }
                function useSaved(id) {
                    calls = [...calls, ["saved", id]];
                    prompt = Object.assign({}, prompt, {reading: true});
                }
                function cancel() {
                    ++cancellations;
                    busy = false;
                    prompt = {};
                }
                function close() { cancel(); }
            }
            QtObject {
                id: shortcuts
                property string target: "smb://nas.local/Photos"
                property var items: []
                property string error: ""
                function refresh() {}
                function candidate(address) {
                    return address === target ? {address, label: "Photos on nas.local"} : {};
                }
                function pin(address, label) {
                    if (error)
                        return false;
                    items = [{address, label}];
                    return true;
                }
                function rename(address, label) { return pin(address, label); }
                function remove(address) {
                    items = items.filter(item => item.address !== address);
                    return true;
                }
            }
            Files.StorageDialog {
                id: dialog
                anchors.fill: parent
                storage: storage
                transfers: ({busy: false})
                files: QtObject { function navigate(path) { window.opened = path; } }
            }
        }
    }

    function openPrompt(network = true, properties = {}) {
        const w = createTemporaryObject(fixture, null, properties);
        verify(w);
        if (network)
            w.dialog.showNetwork();
        else
            w.dialog.showDevices();
        tryCompare(w.dialog, "active", true);
        w.storage.ask(network);
        tryCompare(w.dialog, "editing", true);
        verify(waitForRendering(w.contentItem));
        return w;
    }

    function focusItem(w, name) {
        const item = findChild(w.dialog, name);
        verify(item && item.visible && item.enabled, name);
        item.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(item, "activeFocus", true);
        return item;
    }

    function test_lifetimeAndKeyboard_data() {
        return [{tag: "never", index: 0}, {tag: "session", index: 1}, {tag: "permanent", index: 2}];
    }

    function test_lifetimeAndKeyboard(data) {
        const w = openPrompt();
        const lifetime = focusItem(w, "storageLifetime");
        compare(lifetime.currentIndex, 0);
        compare(lifetime.count, 3);
        compare(lifetime.textAt(0), "Never remember");
        compare(lifetime.textAt(1), "Remember until logout");
        compare(lifetime.textAt(2), "Remember permanently");
        for (let n = 0; n < data.index; n++)
            keyClick(Qt.Key_Down);
        compare(lifetime.currentIndex, data.index);
        const signIn = findChild(w.dialog, "storageSignIn");
        if (data.index)
            verify(!signIn.enabled);
        const password = focusItem(w, "storagePassword");
        compare(password.echoMode, TextInput.Password);
        compare(password.passwordMaskDelay, 0);
        verify(password.inputMethodHints & Qt.ImhSensitiveData);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_Space);
        w.storage.listSaved();
        compare(password.length, 2);
        compare(lifetime.currentIndex, data.index);
        verify(signIn.enabled);
        keyClick(Qt.Key_Return);
        compare(w.storage.calls, [["Alex", "STUDIO", 2, false, data.tag]]);
        compare(password.length, 0);
        w.storage.ask();
        tryCompare(lifetime, "visible", true);
        compare(lifetime.currentIndex, 0);
        compare(password.length, 0);
    }

    function test_guestIsNeverSaved() {
        const w = openPrompt();
        w.storage.listSaved();
        const lifetime = focusItem(w, "storageLifetime");
        keyClick(Qt.Key_Down);
        const field = focusItem(w, "storagePassword");
        keyClick(Qt.Key_B);
        const guest = focusItem(w, "storageGuest");
        keyClick(Qt.Key_Space);
        verify(guest.checked);
        verify(!field.visible);
        compare(field.length, 0);
        verify(!findChild(w.dialog, "storageAccount").visible);
        verify(!lifetime.visible);
        compare(lifetime.currentIndex, 0);
        focusItem(w, "storageSignIn");
        keyClick(Qt.Key_Space);
        compare(w.storage.calls.length, 1);
        compare(w.storage.calls[0].slice(2), [0, true, "never"]);
    }

    function test_unlockNeverOffersNetworkCredentials() {
        const w = openPrompt(false);
        verify(!findChild(w.dialog, "storageLifetime").visible);
        verify(!findChild(w.dialog, "storageAccount").visible);
        const password = focusItem(w, "storagePassword");
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_Return);
        compare(w.storage.calls, [["", "", 1, false, "never"]]);
        compare(password.length, 0);
    }

    function test_savedSelectionAndKeyringFailure() {
        const w = openPrompt(true, {width: 360, height: 420});
        w.storage.listSaved();
        const field = focusItem(w, "storagePassword");
        keyClick(Qt.Key_A);
        const accounts = focusItem(w, "storageAccount");
        compare(accounts.currentIndex, 0);
        compare(accounts.count, 3);
        verify(accounts.textAt(1).includes("STUDIO\\Alex"));
        verify(accounts.textAt(2).includes("Blake"));
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Down);
        compare(accounts.currentIndex, 2);
        compare(field.length, 0);
        verify(!field.visible);
        verify(!findChild(w.dialog, "storageLifetime").visible);
        compare(w.storage.calls.length, 0);
        const submit = focusItem(w, "storageSignIn");
        keyClick(Qt.Key_Space);
        compare(w.storage.calls, [["saved", "two"]]);
        verify(!submit.enabled);
        verify(!accounts.enabled);
        verify(!field.visible);
        compare(accounts.currentIndex, 2);
        w.storage.prompt = Object.assign({}, w.storage.prompt, {reading: false, accounts: [], keyringError: "Unlock your keyring."});
        const error = findChild(w.dialog, "storageKeyringError");
        tryCompare(error, "visible", true);
        compare(error.text, w.storage.prompt.keyringError);
        verify(field.visible);
        compare(field.length, 0);
        verify(!accounts.visible);
        compare(findChild(w.dialog, "storageLifetime").currentIndex, 0);
        w.dialog.cancelEdit();
        compare(w.storage.cancellations, 1);
        verify(!w.dialog.editing);
        compare(w.storage.calls.length, 1);
    }

    function test_promptReplacementAndEscape() {
        const w = openPrompt();
        const lifetime = focusItem(w, "storageLifetime");
        keyClick(Qt.Key_Down);
        const field = focusItem(w, "storagePassword");
        keyClick(Qt.Key_X);
        w.storage.ask();
        compare(lifetime.currentIndex, 0);
        compare(field.length, 0);
        verify(!field.canUndo);
        focusItem(w, "storagePassword");
        keyClick(Qt.Key_Y);
        keyClick(Qt.Key_Escape);
        tryCompare(w.dialog, "active", false);
        compare(field.length, 0);
        compare(w.storage.cancellations, 1);
        compare(w.storage.calls, []);
    }

    function test_pinShareAndEditWithoutConnecting() {
        const w = createTemporaryObject(fixture, null, {width: 360, height: 420});
        w.dialog.pins = w.shortcuts;
        verify(waitForRendering(w.contentItem));
        w.dialog.showNetwork();
        tryCompare(w.dialog, "active", true);
        w.storage.items = [{id: 1, name: "Photos", detail: w.shortcuts.target, address: w.shortcuts.target, kind: "share"}];
        const pin = findChild(w.dialog, "storagePin");
        tryCompare(pin, "visible", true);
        compare(pin.text, "Pin to sidebar");
        mouseClick(pin);
        const field = focusItem(w, "storagePinName");
        compare(field.text, "Photos on nas.local");
        field.text = "  ";
        verify(!findChild(w.dialog, "storagePinSave").enabled);
        field.text = "Home NAS";
        w.shortcuts.error = "Save failed";
        keyClick(Qt.Key_Return);
        compare(findChild(w.dialog, "storagePinError").text, "Save failed");
        verify(w.dialog.editing);
        w.shortcuts.error = "";
        keyClick(Qt.Key_Return);
        tryCompare(w.dialog, "editing", false);
        compare(w.shortcuts.items[0].label, "Home NAS");
        compare(pin.text, "Edit shortcut");
        keyClick(Qt.Key_Escape);
        tryCompare(w.dialog, "active", false);
        w.dialog.editPin(w.shortcuts.target);
        tryCompare(w.dialog, "editing", true);
        compare(field.text, "Home NAS");
        field.text = "Local photos";
        verify(waitForRendering(w.contentItem));
        mouseClick(findChild(w.dialog, "storagePinSave"));
        tryCompare(w.dialog, "active", false);
        compare(w.shortcuts.items[0].label, "Local photos");
        w.dialog.editPin(w.shortcuts.target);
        focusItem(w, "storagePinRemove");
        keyClick(Qt.Key_Space);
        tryCompare(w.dialog, "active", false);
        compare(w.shortcuts.items, []);
        compare(w.storage.calls, []);
    }

    function test_manualPinAndRetry() {
        const w = createTemporaryObject(fixture, null);
        w.dialog.pins = w.shortcuts;
        verify(waitForRendering(w.contentItem));
        w.dialog.showNetwork();
        const address = focusItem(w, "storageAddress");
        const pin = findChild(w.dialog, "storagePin");
        address.text = "smb://user@nas.local/Photos";
        verify(!pin.visible);
        address.text = w.shortcuts.target;
        verify(pin.visible);
        mouseClick(pin);
        focusItem(w, "storagePinName");
        keyClick(Qt.Key_Return);
        tryCompare(w.dialog, "editing", false);
        compare(w.shortcuts.items.length, 1);
        keyClick(Qt.Key_Escape);
        tryCompare(w.dialog, "active", false);
        compare(w.storage.calls, []);
        w.dialog.openPin(w.shortcuts.target);
        const retry = focusItem(w, "storageRefresh");
        compare(retry.text, "Retry");
        compare(findChild(w.dialog, "storageError").text, "Offline");
        verify(!address.visible);
        keyClick(Qt.Key_Space);
        tryCompare(w.dialog, "editing", true);
        compare(w.storage.discoveries, 1);
        compare(w.storage.calls, [["connect", w.shortcuts.target], ["connect", w.shortcuts.target]]);
        compare(findChild(w.dialog, "storageLifetime").currentIndex, 0);
        w.storage.openRequested("/tmp/photos");
        tryCompare(w.dialog, "active", false);
        compare(w.opened, "/tmp/photos");
    }

    function test_saveWarningSurvivesOpen() {
        const w = openPrompt();
        w.storage.prompt = {};
        w.storage.credentialWarning("Connected. Saving failed.");
        const warning = findChild(w.dialog, "storageError");
        verify(warning.visible);
        compare(warning.text, "Connected. Saving failed.");
        w.storage.openRequested("/tmp/share");
        tryCompare(w.dialog, "active", false);
        compare(w.opened, "/tmp/share");
        compare(w.dialog.warning, "Connected. Saving failed.");
        w.dialog.showNetwork();
        compare(w.dialog.warning, "");
    }
}
