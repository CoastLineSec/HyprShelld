pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "NetworkCredentials"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            visible: true
            width: 720
            height: 530
            property alias page: page
            property alias client: client
            property bool back: false

            QtObject {
                id: client
                property bool busy: false
                property string error: ""
                property string notice: ""
                property var items: [
                    {id: "one", target: "smb://nas.local/Photos", user: "<b>Alex</b>", domain: "STUDIO", lifetime: "session"},
                    {id: "two", target: "smb://nas.local/Photos", user: "Blake", domain: "", lifetime: "permanent"}
                ]
                property var calls: []
                function refresh() { calls = [...calls, ["refresh"]]; }
                function updatePassword(id, secret) { calls = [...calls, ["update", id, secret.length]]; }
                function forget(id) { calls = [...calls, ["forget", id]]; busy = true; }
            }

            Settings.NetworkCredentialsPage {
                id: page
                anchors.fill: parent
                credentials: client
                onBackRequested: window.back = true
            }
        }
    }

    function openPage(properties = {}) {
        const w = createTemporaryObject(fixture, null, properties);
        verify(w);
        verify(waitForRendering(w.page));
        compare(w.client.calls, [["refresh"]]);
        w.client.calls = [];
        return w;
    }

    function activate(item) {
        verify(item && item.visible && item.enabled);
        item.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(item, "activeFocus", true);
        keyClick(Qt.Key_Space);
    }

    function test_listAndStates() {
        const w = openPage();
        const first = findChild(w.page, "credentialAccount_0");
        compare(first.text, "STUDIO\\<b>Alex</b>  ·  Until logout");
        compare(first.textFormat, Text.PlainText);
        compare(findChild(w.page, "credentialAccount_1").text, "Blake  ·  Permanent");
        const refresh = findChild(w.page, "credentialsRefresh");
        const status = findChild(w.page, "credentialsStatus");
        const empty = findChild(w.page, "credentialsEmpty");
        w.client.busy = true;
        verify(!refresh.enabled);
        verify(!findChild(w.page, "credentialUpdate_1").enabled);
        verify(!findChild(w.page, "credentialForget_0").enabled);
        verify(status.visible);
        w.client.items = [];
        verify(!empty.visible);
        w.client.error = "Keyring unavailable.";
        w.client.busy = false;
        compare(status.text, w.client.error);
        verify(!empty.visible);
        activate(refresh);
        compare(w.client.calls, [["refresh"]]);
        w.client.error = "";
        w.client.notice = "Saved password removed.";
        compare(status.text, w.client.notice);
        verify(empty.visible);
        w.client.error = "Session collection unavailable.";
        verify(status.text.includes(w.client.error) && status.text.includes(w.client.notice));
        verify(!empty.visible);
        activate(findChild(w.page, "credentialsBack"));
        verify(w.back);
    }

    function test_passwordUpdateAndDismissal() {
        const w = openPage();
        const dialog = findChild(w.page, "credentialReview");
        const password = findChild(dialog, "credentialPassword");
        const update = findChild(w.page, "credentialUpdate_1");
        const apply = findChild(dialog, "credentialApply");
        activate(update);
        tryCompare(password, "activeFocus", true);
        compare(password.echoMode, TextInput.Password);
        compare(password.passwordMaskDelay, 0);
        verify(!apply.enabled);
        keyClick(Qt.Key_A);
        verify(apply.enabled);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "visible", false);
        compare(password.length, 0);
        compare(w.client.calls, []);
        activate(update);
        tryCompare(password, "activeFocus", true);
        verify(!password.canUndo);
        keyClick(Qt.Key_B);
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "visible", false);
        compare(password.length, 0);
        compare(w.client.calls, [["update", "two", 2]]);
        activate(update);
        tryCompare(password, "activeFocus", true);
        keyClick(Qt.Key_X);
        w.page.visible = false;
        tryCompare(dialog, "visible", false);
        compare(password.length, 0);
        compare(w.client.calls.length, 1);
    }

    function test_confirmForgetAndDiscardStalePrompt() {
        const w = openPage({width: 360, height: 400});
        const dialog = findChild(w.page, "credentialReview");
        const cancel = findChild(dialog, "credentialCancel");
        const apply = findChild(dialog, "credentialApply");
        const forget = findChild(w.page, "credentialForget_1");
        activate(forget);
        tryCompare(cancel, "activeFocus", true);
        verify(!findChild(dialog, "credentialPassword").visible);
        compare(w.client.calls, []);
        keyClick(Qt.Key_Return);
        compare(w.client.calls, []);
        if (dialog.opened)
            activate(cancel);
        tryCompare(dialog, "visible", false);
        compare(w.client.calls, []);
        activate(forget);
        tryCompare(cancel, "activeFocus", true);
        activate(apply);
        compare(w.client.calls, [["forget", "two"]]);
        tryCompare(dialog, "visible", false);
        w.client.notice = "Sign-in forgotten.";
        w.client.busy = false;
        activate(findChild(w.page, "credentialUpdate_0"));
        const field = findChild(dialog, "credentialPassword");
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_A);
        w.client.items = [w.client.items[1]];
        tryCompare(dialog, "visible", false);
        compare(field.length, 0);
        compare(w.client.calls.length, 1);
    }
}
