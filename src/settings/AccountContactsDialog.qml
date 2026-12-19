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
    property bool fastmailRegistered: false
    property bool googleRegistered: false
    property bool microsoftRegistered: false
    property bool cancelling: false
    readonly property var providers: [
        {key: "fastmail", label: qsTr("Fastmail"), url: "https://carddav.fastmail.com/",
            user: qsTr("Fastmail username"),
            help: qsTr("Use a Fastmail app password with Contacts access. Email and Calendar keep their existing permissions.")},
        {key: "google", label: qsTr("Google"),
            help: qsTr("Sign in to share saved contacts and groups. Other Contacts, directories and Gmail stay separate.")},
        {key: "microsoft", label: qsTr("Microsoft · Outlook and Microsoft 365"),
            help: qsTr("Sign in and choose contact folders. Mail, people suggestions and organization directories stay separate.")},
        {key: "nextcloud", label: qsTr("Nextcloud"), prompt: qsTr("HTTPS server URL, including any installation path"),
            help: qsTr("Use your Nextcloud login and a separate app password. Choose personal or shared books. The system directory is excluded.")},
        {key: "icloud", label: qsTr("iCloud"), url: "https://contacts.icloud.com/",
            user: qsTr("Apple Account email"),
            help: qsTr("Generate an app-specific password for Contacts in your Apple Account. Keep your main Apple password private.")},
        {key: "mailbox-org", label: qsTr("mailbox.org"), url: "https://dav.mailbox.org/carddav/",
            user: qsTr("Primary email address"),
            help: qsTr("Use your mailbox.org application password for CardDAV.")},
        {key: "synology", label: qsTr("Synology NAS"), prompt: qsTr("Full HTTPS CardDAV URL from Synology Contacts"),
            help: qsTr("Copy the address book URL from Synology Contacts, including the HTTPS port and book path. Check the host before entering credentials.")},
        {key: "custom", label: qsTr("Custom CardDAV server"), prompt: qsTr("HTTPS CardDAV server or address book URL"),
            help: qsTr("Verify the HTTPS address before entering a password. Use an app password with Contacts access where available.")}
    ]
    readonly property var preset: providers[provider.currentIndex] || providers[0]
    readonly property bool fastmail: preset.key === "fastmail"
    readonly property bool google: preset.key === "google"
    readonly property bool microsoft: preset.key === "microsoft"
    readonly property bool selectableAccess: microsoft || google
    readonly property bool browser: selectableAccess || (fastmail && method.currentIndex === 1)
    readonly property string route: browser && fastmail ? "fastmail-jmap" : preset.key
    readonly property string server: preset.url || serverAddress(endpoint.text.trim())
    readonly property bool switching: !!target?.generation && target.provider !== route
    readonly property bool parallel: fastmail && accounts.some(row => row.id !== target?.id
        && row.provider === (browser ? "fastmail" : "fastmail-jmap"))
    readonly property bool authorizing: pending === "discover" && browser
    readonly property bool supportsBrowser: microsoft ? microsoftRegistered : google ? googleRegistered
        : fastmailRegistered && (!target || (target.generation ? target.jmapAllowed === true : target.server === "https://api.fastmail.com"))
    onRouteChanged: clearConsent()
    readonly property bool configuring: page === "discover"
    readonly property bool selecting: page === "connect" || page === "select"
    readonly property bool canDiscover: provider.currentIndex >= 0 && !!accountLabel.text.trim()
        && (!switching || replace.checked) && (!parallel || separate.checked)
        && (browser ? supportsBrowser : validPassword)
    readonly property bool validPassword: !!login.text.trim()
        && !/[:\x00-\x1f\x7f]/.test(login.text) && !!password.text && !/[\x00-\x1f\x7f]/.test(password.text)
        && !!server

    function serverAddress(value) {
        if (!/^https:\/\/[^\s/@?#\\]+(?:\/[^\s?#\\]*)?$/i.test(value))
            return "";
        if (route === "synology" && !/^https:\/\/[^/]+\/[^/]/i.test(value))
            return "";
        if (route !== "nextcloud")
            return value;
        const base = value.replace(/\/$/, "");
        if (base.includes("/remote.php/") && !base.endsWith("/remote.php/dav"))
            return "";
        return base.endsWith("/remote.php/dav") ? base + "/" : base + "/remote.php/dav/";
    }

    function providerIndex(key) {
        const kind = ["caldav", "webdav"].includes(key) ? "custom"
            : key === "mailbox" ? "mailbox-org" : key === "fastmail-jmap" ? "fastmail" : key;
        return providers.findIndex(row => row.key === kind);
    }

    function connectionLabel(key) {
        if (key === "fastmail-jmap")
            return qsTr("Fastmail · Browser");
        if (key === "fastmail")
            return qsTr("Fastmail · App password");
        return providers[providerIndex(key)]?.label || qsTr("Unknown provider");
    }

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
            if (authorizing)
                client?.cancelSignIn();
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

    function clearConsent() {
        replace.checked = separate.checked = false;
        password.clear();
    }

    function discover(account) {
        target = account;
        provider.currentIndex = account ? providerIndex(account.provider) : 0;
        method.currentIndex = target?.provider === "fastmail-jmap"
            || (supportsBrowser && !target?.generation) ? 1 : 0;
        access.currentIndex = selectableAccess && target?.writable === true ? 1 : 0;
        clearConsent();
        accountLabel.text = account?.label || account?.displayName || "";
        login.text = account?.identity?.includes("@") ? account.identity : "";
        endpoint.text = route === "nextcloud" ? account?.server || "" : "";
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
            const request = {action: "discover", label: accountLabel.text.trim(), provider: route};
            if (selectableAccess)
                request.writable = access.currentIndex === 1;
            if (!browser) {
                request.url = server;
                request.login = login.text.trim();
                request.password = password.text;
            }
            if (switching)
                request.replaceRoute = true;
            if (parallel)
                request.confirmParallel = true;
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
            root.cancelling = false;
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
                root.fastmailRegistered = reply.fastmailRegistered === true;
                root.googleRegistered = reply.googleRegistered === true;
                root.microsoftRegistered = reply.microsoftRegistered === true;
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
            text: root.error || (root.cancelling ? qsTr("Cancelling sign-in…")
                : root.authorizing ? qsTr("Complete sign-in in your browser. You can cancel here.")
                : root.pending === "discover" ? qsTr("Finding address books…") : qsTr("Checking accounts…"))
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
                        text: qsTr("Choose providers and address books here. Sync and review offline changes in Contacts.")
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
                                    text: [root.connectionLabel(account.modelData.provider),
                                        ["google", "microsoft"].includes(account.modelData.provider)
                                            ? (account.modelData.writable ? qsTr("Read and edit") : qsTr("Read only")) : "",
                                        account.modelData.reconnectRequired ? qsTr("Reconnect required") : account.modelData.paused ? qsTr("Paused") : account.count === 1
                                            ? qsTr("1 book selected") : qsTr("%1 books selected").arg(account.count)].filter(Boolean).join(" · ")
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
                                        objectName: "contactsAccountReconnect" + account.index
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
                    ShellComboBox {
                        id: provider
                        objectName: "contactsAccountProvider"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 40
                        enabled: !root.target
                        model: root.providers
                        textRole: "label"
                        valueRole: "key"
                        Accessible.name: qsTr("Contacts provider")
                        currentIndex: 0
                        onActivated: {
                            access.currentIndex = 0;
                            login.clear();
                            password.clear();
                            endpoint.clear();
                            root.error = "";
                        }
                    }
                    ShellChoice {
                        id: method
                        objectName: "contactsAccountMethod"
                        visible: root.fastmail && (root.supportsBrowser || root.browser)
                        Layout.fillWidth: true
                        model: [qsTr("App password"), qsTr("Browser sign-in")]
                        currentIndex: 0
                        Accessible.name: qsTr("Fastmail connection method")
                        onActivated: index => currentIndex = index
                    }
                    ShellChoice {
                        id: access
                        objectName: "contactsAccountAccess"
                        visible: root.selectableAccess && root.supportsBrowser
                        Layout.fillWidth: true
                        model: [qsTr("Read only"), qsTr("Read and edit")]
                        currentIndex: 0
                        Accessible.name: qsTr("Contacts permission")
                        onActivated: index => currentIndex = index
                    }
                    Line {
                        visible: root.selectableAccess
                        text: !root.supportsBrowser ? (root.microsoft
                            ? qsTr("This build needs Microsoft sign-in to connect contact folders.")
                            : qsTr("Google Contacts needs a build configured for Google sign-in."))
                            : access.currentIndex === 1 ? (root.microsoft
                            ? qsTr("Contacts can add, change and delete people in the Outlook folders you choose.")
                            : qsTr("Contacts can add, change and delete saved Google contacts and edit groups."))
                            : qsTr("Download saved contacts. To edit them later, reconnect with Read and edit.")
                        color: root.supportsBrowser ? ShellTheme.onSurfaceMuted : ShellTheme.error
                    }
                    Line {
                        visible: root.fastmail && !root.supportsBrowser
                        text: root.fastmailRegistered
                            ? qsTr("This account uses a password. Browser sign-in requires a standalone Contacts account or an account linked through the browser.")
                            : qsTr("This build lacks a Fastmail browser registration. Connect with an app password instead.")
                        color: ShellTheme.onSurfaceMuted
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
                        visible: !!root.preset.prompt
                        readOnly: root.route === "nextcloud" && !!root.target?.server
                        maximumLength: 4096
                        placeholderText: root.preset.prompt || ""
                        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                        onTextEdited: password.clear()
                    }
                    Field {
                        id: login
                        objectName: "contactsAccountLogin"
                        visible: !root.browser
                        maximumLength: 320
                        placeholderText: root.preset.user || qsTr("Username")
                        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    }
                    Field {
                        id: password
                        objectName: "contactsAccountPassword"
                        visible: !root.browser
                        maximumLength: 4096
                        echoMode: TextInput.Password
                        placeholderText: qsTr("App password")
                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                        onAccepted: root.submit()
                    }
                    Line {
                        visible: !root.selectableAccess || root.supportsBrowser
                        text: root.browser && root.fastmail
                            ? qsTr("Sign in to Fastmail and authorize Contacts. HyprShelld requests the account identity and Contacts access. Email permissions stay separate.")
                            : root.preset.help
                        color: ShellTheme.onSurfaceMuted
                    }
                    Line {
                        visible: !!root.target?.generation && !root.switching
                        text: qsTr("Reconnecting replaces this grant. Review pending changes in Contacts first.")
                    }
                    Line {
                        visible: root.switching
                        text: qsTr("Changing the connection method replaces the selected books. Sync outstanding edits first to avoid losing changes or creating duplicate contacts.")
                    }
                    ShellCheckBox {
                        id: replace
                        objectName: "contactsAccountReplace"
                        visible: root.switching
                        text: qsTr("Replace this connection")
                    }
                    Line {
                        visible: root.parallel
                        text: qsTr("A Fastmail account already uses the other connection method. If this is the same account, use Reconnect there to avoid syncing it twice.")
                    }
                    ShellCheckBox {
                        id: separate
                        objectName: "contactsAccountSeparate"
                        visible: root.parallel
                        text: qsTr("This is a different Fastmail account")
                    }
                }
                ColumnLayout {
                    visible: root.selecting
                    Layout.fillWidth: true
                    enabled: root.ready
                    Line {
                        text: (root.page === "select" ? root.target?.provider === "microsoft" : root.microsoft)
                            ? qsTr("Choose folders individually. Selecting a parent leaves its subfolders unchanged. Email suggestions need separate approval.")
                            : qsTr("Choose which books to download. Changes to writable shared books can reach other people. Email suggestions need separate approval.")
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
                            text: [modelData.label, modelData.shared ? qsTr("Shared") : "",
                                modelData.writable ? qsTr("Can edit") : qsTr("Read only")].filter(Boolean).join(" · ")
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
            enabled: !root.busy || (root.authorizing && !root.cancelling)
            text: root.authorizing ? qsTr("Cancel sign-in") : root.page === "accounts" ? qsTr("Done") : qsTr("Cancel")
            onClicked: {
                if (root.authorizing) {
                    root.cancelling = true;
                    root.client.cancelSignIn();
                } else if (root.page === "accounts") root.close();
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
            text: root.configuring && root.browser && !root.supportsBrowser ? qsTr("Unavailable")
                : root.configuring && root.browser ? qsTr("Sign in") : root.configuring ? qsTr("Find address books") : root.page === "connect" ? qsTr("Connect")
                : root.page === "select" ? qsTr("Apply") : root.page === "remove" ? qsTr("Disconnect")
                : root.page === "pause" ? (root.target?.paused ? qsTr("Resume") : qsTr("Pause")) : qsTr("Reload")
            onClicked: {
                if (root.page === "accounts") root.refresh();
                else root.submit();
            }
        }
    }
}
