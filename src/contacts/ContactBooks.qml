pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "contactsBooksDialog"
    required property var online
    required property var photoTool
    required property bool blocked
    property var books: []
    property string key: ""
    property var items: []
    property int total: 0
    property int offset: 0
    property var previous: []
    property var card: null
    property string requestedId: ""
    property bool server: false
    property bool editing: false
    property string error: ""
    property string notice: ""
    property var pending: null
    readonly property var book: books.find(row => row.key === key)
    readonly property bool active: visible || !!pending || editor.pickingPhoto || confirm.visible
    readonly property bool unsavedChanges: (editing && editor.dirty) || (!!pending && !["books", "listOnline"].includes(pending.action))
    readonly property bool ready: !blocked && !pending && !online?.busy && !confirm.visible && !editor.pickingPhoto
    readonly property bool connected: !!book && !book.removed && !book.paused
    readonly property bool writable: connected && !!book.writable
    readonly property bool pair: !!card?.conflict && !!card.remoteCard && !card.deleted
    readonly property bool listing: !!book && !card && !editing
    readonly property string account: book ? [book.accountLabel, book.label].join(" · ") : ""

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent ? parent.width - 24 : 680)
    height: Math.min(780, parent ? parent.height - 24 : 780)
    modal: true
    focus: true
    title: card?.conflict ? qsTr("Review changes") : qsTr("Online address books")
    closePolicy: Popup.NoAutoClose
    onClosed: {
        resetView();
        books = [];
    }

    function resetView() {
        debounce.stop();
        key = "";
        card = null;
        requestedId = "";
        server = false;
        editing = false;
        items = [];
        error = notice = "";
        search.clear();
        firstPage();
    }

    function show(target) {
        if (!online || active || blocked || online.busy)
            return;
        resetView();
        if (target?.bookKey) {
            key = target.bookKey;
            requestedId = target.id;
            search.text = (target.displayName || "").slice(0, 120);
        }
        open();
        request({action: "books"});
    }

    function firstPage() {
        previous = [];
        offset = total = 0;
    }

    function browse() {
        if (!book || !ready || editing || card)
            return;
        debounce.stop();
        request({action: "listOnline", key, query: search.text, offset, limit: 100});
    }

    function back() {
        if (!ready)
            return;
        if (editing) {
            if (editor.dirty)
                confirm.show(qsTr("Discard changes?"), qsTr("Unsaved edits will be lost."), null);
            else
                cancelEdit();
        } else if (card) {
            card = null;
            server = false;
            error = notice = "";
            browse();
        } else if (book) {
            resetView();
            request({action: "books"});
        } else
            close();
    }

    function edit(record) {
        if (!ready || !writable)
            return;
        error = notice = "";
        server = false;
        editing = true;
        editor.load(record);
    }

    function cancelEdit() {
        editing = false;
        editor.load(null);
        error = "";
    }

    function editRequest(action) {
        return {action, key, id: card.id, revision: card.revision};
    }

    function save() {
        if (!editing || !ready || !writable || editor.tooLong)
            return;
        if (card?.conflict)
            resolve("local", editor.value());
        else
            request({action: "saveOnline", key, card: editor.value()});
    }

    function resolve(choice, combined) {
        const command = editRequest("resolveOnline");
        command.choice = choice;
        if (combined)
            command.card = combined;
        const explanation = choice === "remote" ? (card.remoteCard
            ? qsTr("Discard local changes and keep the server version.")
            : qsTr("Discard your changes and accept the server deletion."))
            : choice === "both" ? qsTr("Keep the server card and upload your changes as a separate contact on the next sync.")
            : card.deleted ? qsTr("Delete the updated server contact on the next sync.")
            : !card.remoteCard ? qsTr("Recreate this deleted contact on the next sync.")
            : qsTr("Replace the server version with these changes on the next sync.");
        confirm.show(qsTr("Resolve conflict?"), explanation, command);
    }

    function request(command) {
        if (!ready || !online)
            return;
        pending = command;
        error = "";
        if (online.request(command) === false) {
            pending = null;
            error = qsTr("Contacts is busy. Try again.");
        }
    }

    function finish(reply) {
        const command = pending;
        if (!command)
            return;
        pending = null;
        if (!reply.ok) {
            error = reply.error || qsTr("Could not update the address book. Try again.");
            if (command.action === "sync") {
                notice = error;
                Qt.callLater(() => root.request({action: "books"}));
            }
            return;
        }
        if (command.action === "books") {
            books = reply.books;
            if (key && !book) {
                key = requestedId = "";
                search.clear();
                notice = qsTr("This book is no longer available.");
            }
            if (book)
                Qt.callLater(browse);
            return;
        }
        if (command.action === "listOnline") {
            if (command.query !== search.text) {
                Qt.callLater(browse);
                return;
            }
            items = reply.items;
            total = reply.total;
            if (!items.length && offset) {
                firstPage();
                Qt.callLater(browse);
                return;
            }
            if (requestedId) {
                card = items.find(row => row.id === requestedId) || null;
                if (!card && items.length && offset + items.length < total) {
                    previous = previous.concat(offset);
                    offset += items.length;
                    Qt.callLater(browse);
                    return;
                }
                requestedId = "";
                if (!card)
                    notice = qsTr("The contact changed. Search this book again.");
            }
            return;
        }
        cancelEdit();
        card = null;
        server = false;
        firstPage();
        search.clear();
        notice = command.action === "sync" ? qsTr("Sync finished.")
            : command.action === "recoverOnline" ? qsTr("Copy saved on this device.")
            : command.action === "resolveOnline" ? qsTr("Conflict resolved. Sync to apply pending changes.")
            : command.action === "purgeOnline" ? qsTr("Book removed.")
            : qsTr("Changes saved on this device. Sync to update the server.");
        if (command.action === "purgeOnline")
            key = "";
        Qt.callLater(() => root.request({action: "books"}));
    }

    function status(entry) {
        if (!entry)
            return "";
        const stamp = entry.lastSync ? new Date(entry.lastSync) : null;
        return [entry.removed ? qsTr("Disconnected") : entry.paused ? qsTr("Paused")
                : entry.writable ? qsTr("Can edit") : qsTr("Read only"),
            entry.pending ? qsTr("%1 pending").arg(entry.pending) : "",
            entry.conflicts === 1 ? qsTr("1 conflict") : entry.conflicts ? qsTr("%1 conflicts").arg(entry.conflicts) : "",
            stamp && !isNaN(stamp) ? qsTr("Last sync %1").arg(ShellTime.formatDateTime(stamp, false))
                : entry.removed ? "" : qsTr("Never synced")].filter(Boolean).join(" · ");
    }

    Connections {
        target: root.online
        function onFinished(reply) { root.finish(reply); }
    }
    Timer { id: debounce; interval: 180; onTriggered: root.browse() }
    Shortcut { sequence: "Escape"; enabled: root.visible && root.ready; onActivated: root.back() }
    Shortcut { sequences: [StandardKey.Save]; enabled: root.visible && root.ready && root.editing; onActivated: root.save() }

    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
    }
    component Action: ShellButton {
        implicitHeight: 38
        horizontalPadding: 10
        enabled: root.ready
    }
    component Entry: ShellItemDelegate {
        id: entry
        required property var modelData
        required property int index
        required property string heading
        required property string detail
        width: ListView.view.width
        implicitHeight: Math.max(62, contentItem.implicitHeight + 18)
        enabled: root.ready
        selectedOption: ListView.isCurrentItem && ListView.view.activeFocus
        Accessible.name: heading + " · " + detail
        contentItem: ColumnLayout {
            spacing: 3
            Line {
                text: entry.heading
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                maximumLineCount: 2
            }
            Line {
                text: entry.detail
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 13
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Line {
                text: root.account || qsTr("Fastmail and CardDAV")
                font.weight: Font.DemiBold
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Action {
                objectName: "onlineBooksBack"
                visible: !root.editing
                text: root.book ? qsTr("Back") : qsTr("Done")
                onClicked: root.back()
            }
        }
        Line {
            visible: !!text
            text: root.pending ? (root.pending.action === "sync" ? qsTr("Syncing…") : qsTr("Loading…"))
                : root.error || root.book?.error || root.notice
            color: root.error || root.book?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        ColumnLayout {
            visible: !root.book && !root.editing
            Layout.fillWidth: true
            Layout.fillHeight: true
            Line {
                text: qsTr("Choose books in Settings → Online Accounts → Contacts accounts. Select a book here to sync or review offline edits.")
                color: ShellTheme.onSurfaceMuted
            }
            ListView {
                id: bookList
                objectName: "onlineBookList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                model: root.books
                Keys.onReturnPressed: if (currentItem) (currentItem as Entry).click()
                ScrollBar.vertical: ShellScrollBar {}
                delegate: Entry {
                    objectName: "onlineBook" + index
                    heading: [modelData.accountLabel, modelData.label].join(" · ")
                    detail: root.status(modelData)
                    onClicked: {
                        root.key = modelData.key;
                        root.notice = "";
                        root.browse();
                    }
                }
                Line {
                    anchors.centerIn: parent
                    width: parent.width
                    visible: !bookList.count && root.ready && !root.error
                    text: qsTr("No online books selected.")
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            Action {
                objectName: "onlineReload"
                text: qsTr("Reload books")
                onClicked: root.request({action: "books"})
            }
        }
        ColumnLayout {
            visible: root.listing
            Layout.fillWidth: true
            Layout.fillHeight: true
            Line {
                text: root.status(root.book)
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 13
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    objectName: "onlineSync"
                    visible: root.connected
                    text: qsTr("Sync now")
                    highlighted: true
                    onClicked: root.request({action: "sync", key: root.key})
                }
                Action {
                    objectName: "onlineNew"
                    visible: root.writable
                    text: qsTr("New contact")
                    onClicked: root.edit(null)
                }
                Action {
                    visible: !!root.book?.removed && !root.book.pending
                    text: qsTr("Forget book")
                    onClicked: root.request({action: "purgeOnline", key: root.key})
                }
            }
            ShellSearchField {
                id: search
                objectName: "onlineSearch"
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: qsTr("Search this book")
                Accessible.name: placeholderText
                onTextEdited: { root.firstPage(); debounce.restart(); }
                onAccepted: root.browse()
            }
            ListView {
                id: people
                objectName: "onlinePeople"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                model: root.items
                ScrollBar.vertical: ShellScrollBar {}
                Keys.onReturnPressed: if (currentItem) (currentItem as Entry).click()
                delegate: Entry {
                    objectName: "onlinePerson" + index
                    heading: modelData.displayName
                    detail: modelData.conflict ? qsTr("Review conflict") : modelData.deleted ? qsTr("Deletion pending")
                        : modelData.pending ? qsTr("Sync pending") : modelData.emails?.[0]?.value || modelData.organization || ""
                    onClicked: {
                        root.card = modelData;
                        root.notice = "";
                        root.server = false;
                    }
                }
                Line {
                    anchors.centerIn: parent
                    width: parent.width
                    visible: !people.count && root.ready
                    text: search.text ? qsTr("No matches.") : root.connected
                        ? qsTr("No contacts yet. Sync to check the server.") : qsTr("No contacts in this book.")
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.offset > 0 || root.total > root.items.length
                Action {
                    text: qsTr("Previous")
                    enabled: root.ready && !!root.previous.length
                    onClicked: {
                        root.offset = root.previous[root.previous.length - 1];
                        root.previous = root.previous.slice(0, -1);
                        root.browse();
                    }
                }
                Line {
                    text: qsTr("%1–%2 of %3").arg(root.offset + 1).arg(root.offset + root.items.length).arg(root.total)
                    horizontalAlignment: Text.AlignHCenter
                }
                Action {
                    text: qsTr("Next")
                    enabled: root.ready && root.offset + root.items.length < root.total
                    onClicked: {
                        root.previous = root.previous.concat(root.offset);
                        root.offset += root.items.length;
                        root.browse();
                    }
                }
            }
        }
        ColumnLayout {
            visible: !!root.card && !root.editing
            Layout.fillWidth: true
            Layout.fillHeight: true
            Line {
                visible: !!root.card?.pending
                text: root.card?.conflict ? (root.card.deleted ? qsTr("You deleted a card the server changed.")
                    : !root.card.remoteCard ? qsTr("The server deleted your edited contact.") : qsTr("Both versions changed. Compare them before choosing."))
                    : root.card?.deleted ? qsTr("Deletion pending") : qsTr("Sync pending")
                color: ShellTheme.onSurfaceMuted
            }
            ShellChoice {
                objectName: "onlineCompare"
                Layout.fillWidth: true
                visible: !!root.card?.conflict && !!root.card.remoteCard
                model: [qsTr("On this device"), qsTr("Server")]
                currentIndex: root.server ? 1 : 0
                onActivated: index => root.server = index === 1
            }
            ContactCard {
                combined: true
                online: true
                card: root.server ? root.card?.remoteCard || null : root.card
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width < 480 ? 2 : 4
                visible: !!root.card?.conflict && root.writable
                Action {
                    objectName: "onlineUseServer"
                    text: qsTr("Use server…")
                    onClicked: root.resolve("remote")
                }
                Action {
                    objectName: "onlineKeepLocal"
                    text: root.card?.deleted ? qsTr("Delete remote…") : qsTr("Keep mine…")
                    onClicked: root.resolve("local")
                }
                Action {
                    visible: root.pair
                    objectName: "onlineKeepBoth"
                    text: qsTr("Keep both…")
                    onClicked: root.resolve("both")
                }
                Action {
                    visible: root.pair
                    objectName: "onlineMerge"
                    text: qsTr("Merge…")
                    onClicked: root.edit(root.card)
                }
            }
            RowLayout {
                visible: root.writable && !root.card?.conflict
                Action {
                    objectName: "onlineEdit"
                    text: root.card?.deleted ? qsTr("Undo deletion") : qsTr("Edit")
                    onClicked: {
                        if (root.card.deleted)
                            root.request({action: "saveOnline", key: root.key, card: root.card});
                        else
                            root.edit(root.card);
                    }
                }
                Action {
                    objectName: "onlineDelete"
                    text: qsTr("Delete…")
                    visible: !root.card?.deleted
                    onClicked: root.confirmDelete()
                }
            }
            Action {
                visible: !!root.card?.pending && !root.writable
                objectName: "onlineRecover"
                text: qsTr("Save a local copy")
                onClicked: root.request(root.editRequest("recoverOnline"))
            }
        }
        ContactEditor {
            id: editor
            objectName: "onlineEditor"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.editing
            enabled: !root.pending && !root.blocked
            onlineBook: root.account || qsTr("Online book")
            photoTool: root.photoTool
            onSaveRequested: root.save()
            onCancelRequested: root.back()
        }
    }

    function confirmDelete() {
        confirm.show(qsTr("Delete contact?"),
            qsTr("Remove this card and any pending edits. If it already exists on the server, the next sync will delete it there too."),
            editRequest("deleteOnline"));
    }

    ShellAppDialog {
        id: confirm
        objectName: "onlineConfirm"
        property var command: null
        property string explanation: ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, parent ? parent.width - 32 : 430)
        modal: true
        focus: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        function show(heading, detail, operation) {
            title = heading;
            explanation = detail;
            command = operation;
            open();
        }
        contentItem: Line { text: confirm.explanation }
        onAccepted: {
            const operation = command;
            Qt.callLater(() => {
                if (operation)
                    root.request(operation);
                else
                    root.cancelEdit();
            });
        }
    }
}
