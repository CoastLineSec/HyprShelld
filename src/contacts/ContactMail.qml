pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog
    required property var store
    property var online: null
    property var books: []
    readonly property string selectedBook: books[bookChoice.currentIndex - 1]?.key || ""
    required property var bridge
    signal showCard(var card, string address)

    property var request: null
    property var rows: []
    property int total: 0
    property int offset: 0
    property var history: []
    property string lastQuery: ""
    property string error: ""
    property string operation: ""
    readonly property string action: request?.action || ""
    readonly property bool selecting: ["view", "add", "create", "pick"].includes(action)
    readonly property bool busy: !!store?.busy

    objectName: "contactMail"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: Math.min(520, parent ? parent.width - 32 : 520)
    height: Math.min(selecting ? 580 : action === "access" ? 375 : 390, parent ? parent.height - 32 : 580)
    title: action === "pick" ? qsTr("Choose an email address")
        : action === "access" ? qsTr("Use Contacts in Emaild?")
        : action === "manage" ? qsTr("Emaild access") : qsTr("Review an email address")
    closePolicy: busy && operation === "shareEmail" ? Popup.NoAutoClose : Popup.CloseOnEscape

    function start(data) {
        if (busy || visible) {
            if (data.action !== "manage")
                bridge.finishEmail(false, "");
            return;
        }
        books = [];
        bookChoice.currentIndex = 0;
        request = data;
        error = "";
        rows = [];
        offset = total = 0;
        history = [];
        search.text = data.action === "add" ? "" : data.address || "";
        open();
        if (online && (action === "pick" || action === "access"))
            send({action: "books"});
        else
            refresh();
    }
    function send(command) {
        operation = command.action;
        error = "";
        if (!store.request(command))
            error = qsTr("Try again when Contacts is ready.");
    }
    function refresh() {
        delay.stop();
        if (busy || !request)
            return;
        if (action === "manage")
            send({action: "emailGrants"});
        else if (selecting) {
            lastQuery = search.text;
            send({action: selectedBook ? "listOnline" : "list", key: selectedBook,
                query: search.text, unified: false, offset, limit: 30});
        }
    }
    function finish(ok, mailbox) {
        const notify = request && action !== "manage";
        request = null;
        rows = [];
        search.clear();
        close();
        if (notify)
            bridge.finishEmail(ok, mailbox || "");
    }
    function openCard(card, edit) {
        const address = edit ? request.address : "";
        finish(true, "");
        Qt.callLater(() => dialog.showCard(card, address));
    }
    onClosed: if (request) finish(false, "")
    Timer { id: delay; interval: 130; onTriggered: dialog.refresh() }
    Connections {
        target: dialog.bridge
        function onReviewEnded() {
            if (dialog.request && dialog.action !== "manage") {
                dialog.request = null;
                dialog.rows = [];
                dialog.close();
            }
        }
    }
    Connections {
        target: dialog.store
        function onFinished(reply) {
            if (!dialog.request)
                return;
            if (dialog.operation === "books") {
                dialog.books = (reply.books || []).filter(b => !b.paused && !b.removed);
                bookChoice.currentIndex = 0;
                dialog.refresh();
                return;
            }
            if (!reply.ok) {
                dialog.error = reply.error || qsTr("Could not load contacts.");
            } else if (["shareEmail", "shareOnline"].includes(dialog.operation)) {
                if (dialog.action === "access")
                    dialog.finish(true, "");
                else
                    dialog.refresh();
            } else if (dialog.selecting && search.text !== dialog.lastQuery) {
                dialog.refresh();
            } else {
                if (dialog.operation === "onlineGrants") {
                    dialog.rows = dialog.rows.concat(reply.grants || []);
                    return;
                }
                dialog.rows = (reply.items || reply.grants || []).filter(item => !item.deleted);
                if (dialog.operation === "emailGrants" && dialog.online)
                    dialog.send({action: "onlineGrants"});
                dialog.total = reply.total || 0;
                list.positionViewAtBeginning();
            }
        }
    }
    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        visible: !!text
    }
    contentItem: ColumnLayout {
        spacing: ControlMetrics.panelGap
        Caption { text: dialog.request?.label || ""; font.weight: Font.DemiBold }
        Caption { text: dialog.request?.mailbox || "" }
        Caption {
            text: dialog.action === "access" ? qsTr("Allow this sending profile to suggest names and email addresses from the selected address book. Emaild can use up to 1,000 addresses until you revoke access. Notes, photos and other details stay in Contacts.")
                : dialog.action === "pick" ? qsTr("Choose one address for this draft. This does not grant ongoing access.")
                : dialog.action === "manage" ? qsTr("Profiles allowed to suggest addresses. Revoking access leaves existing drafts and recent recipients alone.")
                : qsTr("Review the local card before saving any changes.")
        }
        ShellComboBox {
            id: bookChoice
            objectName: "mailBookChoice"
            Layout.fillWidth: true
            visible: ["pick","access"].includes(dialog.action)
            enabled: !dialog.busy
            Accessible.name: qsTr("Address book")
            model: [qsTr("On This Device")].concat(dialog.books.map(b => b.accountLabel + " · " + b.label))
            onActivated: {
                dialog.offset = 0;
                dialog.history = [];
                dialog.rows = [];
                dialog.refresh();
            }
        }
        Caption { text: dialog.error; color: ShellTheme.error }
        ShellTextField {
            id: search
            visible: dialog.selecting && dialog.action !== "create"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: qsTr("Find a contact")
            Accessible.name: placeholderText
            onTextEdited: {
                dialog.offset = 0;
                dialog.history = [];
                dialog.rows = [];
                delay.restart();
            }
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            model: dialog.rows
            enabled: !dialog.busy
            ScrollBar.vertical: ScrollBar {}
            delegate: ColumnLayout {
                id: entry
                required property var modelData
                width: list.width - 14
                readonly property var emails: modelData.emails || []
                readonly property bool exists: emails.some(e => e.value.toLowerCase() === dialog.request?.address?.toLowerCase())
                Caption {
                    text: entry.modelData.displayName || (entry.modelData.label + " · " + (entry.modelData.bookLabel || qsTr("On This Device")))
                    font.weight: Font.DemiBold
                }
                Caption {
                    text: dialog.action === "pick" ? "" : entry.emails.map(e => e.value).join(" · ")
                    color: ShellTheme.onSurfaceMuted
                }
                Repeater {
                    model: dialog.action === "pick" ? entry.emails : []
                    ShellButton {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.value
                        onClicked: dialog.finish(true, modelData.value)
                    }
                }
                ShellButton {
                    visible: dialog.action !== "pick"
                    text: dialog.action === "manage" ? qsTr("Revoke access")
                        : entry.exists || dialog.action === "view" ? qsTr("View contact") : qsTr("Add to this card…")
                    onClicked: {
                        if (dialog.action === "manage")
                            dialog.send({action: entry.modelData.key ? "shareOnline" : "shareEmail", key: entry.modelData.key || "", profile: entry.modelData.profile, allowed: false});
                        else
                            dialog.openCard(entry.modelData, !entry.exists && dialog.action !== "view");
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: !dialog.busy && !dialog.rows.length && dialog.action !== "access" && !dialog.error
                text: dialog.action === "manage" ? qsTr("No profiles have access") : qsTr("No matching contacts")
                color: ShellTheme.onSurfaceMuted
            }
        }
        RowLayout {
            visible: dialog.selecting && (!!dialog.offset || dialog.total > dialog.rows.length)
            enabled: !dialog.busy
            ShellButton {
                enabled: dialog.offset > 0
                text: qsTr("Previous")
                onClicked: {
                    dialog.offset = dialog.history[dialog.history.length - 1];
                    dialog.history = dialog.history.slice(0, -1);
                    dialog.refresh();
                }
            }
            ShellButton {
                enabled: dialog.offset + dialog.rows.length < dialog.total
                text: qsTr("Next")
                onClicked: {
                    dialog.history = dialog.history.concat(dialog.offset);
                    dialog.offset += dialog.rows.length;
                    dialog.refresh();
                }
            }
        }
    }
    footer: RowLayout {
        Item { Layout.fillWidth: true }
        ShellButton {
            text: dialog.action === "access" ? qsTr("Deny") : qsTr("Close")
            enabled: !dialog.busy || dialog.operation !== "shareEmail"
            Layout.margins: dialog.padding
            onClicked: dialog.finish(false, "")
        }
        ShellButton {
            objectName: "contactMailConfirm"
            visible: ["access", "create", "add", "view"].includes(dialog.action)
            enabled: !dialog.busy
            text: dialog.action === "access" ? qsTr("Allow") : qsTr("Create contact…")
            Layout.rightMargin: dialog.padding
            onClicked: {
                if (dialog.action === "access")
                    dialog.send({action: dialog.selectedBook ? "shareOnline" : "shareEmail", key: dialog.selectedBook, profile: dialog.request.profile, label: dialog.request.label, allowed: true});
                else
                    dialog.openCard(null, true);
            }
        }
    }
}
