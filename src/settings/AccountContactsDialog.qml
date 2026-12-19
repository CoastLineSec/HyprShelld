pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsDialog {
    id: root
    objectName: "accountContactsDialog"
    required property var client
    required property bool available
    required property bool controlsEnabled
    property var accounts: []
    property string page: "accounts"
    property var target: null
    property var choices: []
    property var selected: []
    property string token: ""
    property string error: ""
    property string pending: ""
    property bool refreshQueued: false
    property bool loaded: false
    readonly property bool busy: !!pending || !!client?.busy
    readonly property bool ready: controlsEnabled && available && loaded && !busy
    readonly property bool fastmail: provider.currentIndex === 0
    readonly property bool configuring: page === "discover"
    readonly property bool selecting: page === "connect" || page === "select"
    readonly property bool canDiscover: !!accountLabel.text.trim() && !!login.text.trim()
        && !/[:\x00-\x1f\x7f]/.test(login.text) && !!password.text && !/[\x00-\x1f\x7f]/.test(password.text)
        && (fastmail || /^https:\/\/[^\s/@?#]+(?:\/[^\s#]*)?$/i.test(endpoint.text.trim()))

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(570, parent ? parent.width - 28 : 570)
    height: Math.min(640, parent ? parent.height - 28 : 640)
    modal: true
    focus: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: configuring ? (target ? qsTr("Connect Contacts") : qsTr("Add a Contacts account"))
        : selecting ? qsTr("Choose address books") : page === "remove" ? qsTr("Disconnect Contacts?")
        : page === "pause" ? (target?.paused ? qsTr("Resume Contacts?") : qsTr("Pause Contacts?"))
        : qsTr("Contacts accounts")
    onClosed: resetView()
    onPageChanged: if (scroll.contentItem) (scroll.contentItem as Flickable).contentY = 0
    onAvailableChanged: {
        if (available)
            refresh();
        else {
            accounts = [];
            loaded = false;
            resetView();
            close();
        }
    }
    Component.onCompleted: refresh()

    function resetView() {
        if (token && page === "connect" && available && !busy)
            invoke({action: "cancel", token});
        page = "accounts";
        target = null;
        token = "";
        choices = selected = [];
        accountLabel.clear();
        endpoint.clear();
        login.clear();
        password.clear();
        error = "";
        if (refreshQueued && !pending)
            Qt.callLater(refresh);
    }

    function openFor(account) {
        resetView();
        open();
        if (account) {
            const saved = accounts.find(row => row.id === account.id);
            if (saved)
                choose(saved);
            else
                discover(account);
        } else
            refresh();
    }

    function discover(account) {
        target = account;
        provider.currentIndex = !account || account.provider === "fastmail" ? 0 : 1;
        accountLabel.text = account?.label || account?.displayName || "";
        login.text = account?.identity || "";
        password.clear();
        endpoint.clear();
        page = "discover";
    }

    function choose(account) {
        target = account;
        choices = account.books;
        selected = choices.filter(book => book.selected).map(book => book.id);
        page = "select";
    }

    function invoke(payload) {
        if (!client || busy || !available)
            return;
        error = "";
        pending = payload.action;
        if (client.request(payload) === false) {
            pending = "";
            error = qsTr("Online Accounts is busy. Try again.");
        }
    }

    function refresh() {
        if (!client || !available)
            return;
        if (busy || page !== "accounts") {
            refreshQueued = true;
            return;
        }
        refreshQueued = false;
        invoke({action: "status"});
    }

    function submit() {
        if (!ready)
            return;
        if (configuring && canDiscover) {
            const request = {action: "discover", label: accountLabel.text.trim(),
                provider: fastmail ? "fastmail" : "custom",
                url: fastmail ? "https://carddav.fastmail.com/" : endpoint.text.trim(),
                login: login.text.trim(), password: password.text};
            if (target)
                request.accountId = target.id;
            password.clear();
            invoke(request);
        } else if (page === "connect" && token && selected.length) {
            invoke({action: "connect", token, selected});
        } else if (target && ["select", "pause", "remove"].includes(page)) {
            const payload = {action: page, id: target.id, generation: target.generation};
            if (page === "select") payload.selected = selected;
            if (page === "pause") payload.paused = !target.paused;
            invoke(payload);
        }
    }

    Connections {
        target: root.client
        function onRefreshNeeded() { root.refresh(); }
        function onFinished(reply) {
            const action = root.pending;
            root.pending = "";
            if (!action || !root.available)
                return;
            if (!reply.ok) {
                root.error = reply.error || qsTr("Could not update Contacts. Reload accounts and try again.");
                if (action === "status")
                    root.loaded = false;
                return;
            }
            if (action === "status") {
                root.accounts = reply.accounts || [];
                root.loaded = true;
                if (root.refreshQueued)
                    Qt.callLater(root.refresh);
            } else if (action === "discover") {
                if (!root.visible)
                    return;
                root.token = reply.token;
                root.choices = reply.books;
                root.selected = [];
                root.page = "connect";
            } else {
                root.token = "";
                root.refreshQueued = false;
                root.resetView();
                root.refresh();
            }
        }
    }

    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
    }
    component Field: ShellTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Accessible.name: placeholderText
    }
    component Action: ShellButton {
        implicitHeight: 40
        enabled: root.ready
    }

    contentItem: ColumnLayout {
        spacing: 10
        Line {
            visible: root.busy || !!root.error
            color: root.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            text: root.error || (root.pending === "discover" ? qsTr("Finding address books…") : qsTr("Checking accounts…"))
            Accessible.role: Accessible.StatusBar
        }
        SettingsScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12
                ColumnLayout {
                    visible: root.page === "accounts"
                    Layout.fillWidth: true
                    spacing: 10
                    Line {
                        text: qsTr("Connect just Contacts with Fastmail or another CardDAV server. Sync and review offline changes in the Contacts app.")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Action {
                        objectName: "contactsAccountAdd"
                        text: qsTr("Add Contacts account…")
                        highlighted: true
                        onClicked: root.discover(null)
                    }
                    Repeater {
                        model: root.accounts
                        delegate: Frame {
                            id: account
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            readonly property int count: modelData.books.filter(book => book.selected).length
                            padding: 12
                            background: Rectangle {
                                radius: ControlMetrics.fieldRadius
                                color: ShellTheme.well
                                border.color: ShellTheme.outline
                            }
                            contentItem: ColumnLayout {
                                spacing: 8
                                Line { text: account.modelData.label; font.weight: Font.DemiBold }
                                Line {
                                    text: [account.modelData.provider === "fastmail" ? qsTr("Fastmail") : qsTr("CardDAV"),
                                        account.modelData.paused ? qsTr("Paused") : account.count === 1
                                            ? qsTr("1 book selected") : qsTr("%1 books selected").arg(account.count)].join(" · ")
                                    color: ShellTheme.onSurfaceMuted
                                }
                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: root.width >= 388 ? 2 : 1
                                    Action {
                                        objectName: "contactsAccountBooks" + account.index
                                        text: qsTr("Address books…")
                                        onClicked: root.choose(account.modelData)
                                    }
                                    Action {
                                        objectName: "contactsAccountPause" + account.index
                                        text: account.modelData.paused ? qsTr("Resume…") : qsTr("Pause…")
                                        onClicked: { root.target = account.modelData; root.page = "pause"; }
                                    }
                                    Action {
                                        text: qsTr("Reconnect…")
                                        onClicked: root.discover(account.modelData)
                                    }
                                    Action {
                                        objectName: "contactsAccountDisconnect" + account.index
                                        text: qsTr("Disconnect…")
                                        onClicked: { root.target = account.modelData; root.page = "remove"; }
                                    }
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: root.configuring
                    Layout.fillWidth: true
                    enabled: root.ready
                    spacing: 10
                    ShellChoice {
                        id: provider
                        objectName: "contactsAccountProvider"
                        Layout.fillWidth: true
                        enabled: !root.target
                        model: [qsTr("Fastmail"), qsTr("Custom CardDAV server")]
                        Accessible.name: qsTr("Contacts provider")
                        currentIndex: 0
                        onActivated: index => { currentIndex = index; password.clear(); }
                    }
                    Field {
                        id: accountLabel
                        objectName: "contactsAccountLabel"
                        maximumLength: 128
                        placeholderText: qsTr("Account name")
                    }
                    Field {
                        id: endpoint
                        objectName: "contactsAccountEndpoint"
                        visible: !root.fastmail
                        maximumLength: 4096
                        placeholderText: qsTr("HTTPS CardDAV server or address book URL")
                        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                        onTextEdited: password.clear()
                    }
                    Field {
                        id: login
                        objectName: "contactsAccountLogin"
                        maximumLength: 320
                        placeholderText: root.fastmail ? qsTr("Fastmail username") : qsTr("Username")
                        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    }
                    Field {
                        id: password
                        objectName: "contactsAccountPassword"
                        maximumLength: 4096
                        echoMode: TextInput.Password
                        placeholderText: qsTr("App password")
                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                        onAccepted: root.submit()
                    }
                    Line {
                        text: root.fastmail
                            ? qsTr("Use a Fastmail app password with Contacts access. Email and Calendar keep their existing permissions.")
                            : qsTr("Verify the HTTPS address before entering a password. Use an app password with Contacts access where available.")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Line {
                        visible: !!root.target?.generation
                        text: qsTr("Reconnecting replaces this grant. Review pending changes in Contacts first.")
                    }
                }
                ColumnLayout {
                    visible: root.selecting
                    Layout.fillWidth: true
                    enabled: root.ready
                    Line {
                        text: qsTr("Selected books can download contacts. Edits in writable books can upload to the server. Email suggestions need separate approval.")
                    }
                    Line {
                        visible: root.page === "select"
                        color: ShellTheme.onSurfaceMuted
                        text: qsTr("Deselecting a book stops sync and retains offline changes. Reconnecting discovers new books.")
                    }
                    Repeater {
                        model: root.choices
                        delegate: ShellCheckBox {
                            id: choice
                            required property int index
                            required property var modelData
                            objectName: "contactsAccountBook" + index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            checked: root.selected.includes(modelData.id)
                            text: modelData.label + " · " + (modelData.writable ? qsTr("Can edit") : qsTr("Read only"))
                            contentItem: Line {
                                leftPadding: choice.indicator.width + choice.spacing
                                text: choice.text
                            }
                            onToggled: root.selected = checked
                                ? root.selected.concat([modelData.id]) : root.selected.filter(id => id !== modelData.id)
                        }
                    }
                }
                Line {
                    visible: root.page === "pause" || root.page === "remove"
                    text: [root.target?.label || "", root.page === "remove"
                        ? qsTr("Revoke Contacts access and queue the keyring credential for removal. Remote contacts stay on the server. Recover pending edits in Contacts.")
                        : root.target?.paused ? qsTr("Resuming allows offline changes to upload on the next sync.")
                            : qsTr("Pausing stops sync after current work finishes. Downloaded contacts and pending edits stay on this device.")].join("\n\n")
                }
            }
        }
    }

    footer: RowLayout {
        ShellButton {
            objectName: "contactsAccountBack"
            Layout.margins: 12
            enabled: !root.busy
            text: root.page === "accounts" ? qsTr("Done") : qsTr("Cancel")
            onClicked: {
                if (root.page === "accounts") root.close();
                else root.resetView();
            }
        }
        Item { Layout.fillWidth: true }
        ShellButton {
            objectName: "contactsAccountSubmit"
            Layout.margins: 12
            highlighted: root.page !== "accounts" && root.page !== "remove"
            enabled: root.page === "accounts" ? root.available && !root.busy : root.ready
                && (!root.configuring || root.canDiscover) && (root.page !== "connect" || root.selected.length > 0)
            text: root.configuring ? qsTr("Find address books") : root.page === "connect" ? qsTr("Connect")
                : root.page === "select" ? qsTr("Apply") : root.page === "remove" ? qsTr("Disconnect")
                : root.page === "pause" ? (root.target?.paused ? qsTr("Resume") : qsTr("Pause")) : qsTr("Reload")
            onClicked: {
                if (root.page === "accounts") root.refresh();
                else root.submit();
            }
        }
    }
}
