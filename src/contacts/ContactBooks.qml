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
    property string defaultKey: ""
    property string defaultLabel: ""
    property bool creatingDefault: false
    property bool refreshPending: false
    property string key: ""
    property var items: []
    property var skippedNames: []
    onKeyChanged: skippedNames = []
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
    readonly property bool unsavedChanges: preferences.saving || (editing && editor.dirty) || (!!pending && !["books", "listOnline"].includes(pending.action))
    readonly property bool ready: !blocked && !pending && !online?.busy && !confirm.visible && !editor.pickingPhoto
        && !membership.visible && !createGroup.visible && !moveDialog.visible && !preferences.visible
    readonly property bool jmap: book?.provider === "fastmail-jmap"
    readonly property bool google: book?.provider === "google"
    readonly property bool grouped: jmap || google
    readonly property bool microsoft: book?.provider === "microsoft"
    readonly property var destinations: microsoft ? (book.siblings || []).filter(folder =>
        folder.writable && !!folder.key && folder.key !== key) : []
    readonly property bool moving: microsoft && !!card?.moveState
    readonly property bool canMove: microsoft && cardWritable && !!card && !card.conflict && !card.deleted
        && !card.pending && !card.moveCopy && !moving && destinations.length > 0
    readonly property var groups: grouped ? book.groups || [] : []
    property string groupFilterId: ""
    property var memberGroups: []
    property var memberBooks: []
    readonly property var shown: server ? card?.remoteCard || null : card
    readonly property bool shared: jmap && (card?.books?.length > 1 || memberBooks.length > 1)
    readonly property bool connected: !!book && !book.removed && !book.paused && !book.reconnectRequired
    readonly property bool writable: connected && !!book.writable
    readonly property bool cardWritable: writable && !card?.incomplete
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
        creatingDefault = false;
        refreshPending = false;
        groupFilterId = "";
        memberGroups = memberBooks = [];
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
            requestedId = target.id || "";
            creatingDefault = target.create === true;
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
        const command = {action: "listOnline", key, query: search.text, offset, limit: 100};
        if (grouped && groupFilterId)
            command.group = groupFilterId;
        request(command);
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
        if (!ready || !writable || record?.incomplete)
            return;
        error = notice = "";
        server = false;
        memberGroups = record?.groups || [];
        memberBooks = record?.books || (jmap ? [book.sourceId] : []);
        editing = true;
        editor.load(record);
    }

    function cancelEdit() {
        clearEditor();
        if (!card && !total)
            browse();
    }

    function clearEditor() {
        editing = false;
        memberGroups = memberBooks = [];
        editor.load(null);
        error = "";
    }

    function editRequest(action) {
        return {action, key, id: card.id, revision: card.revision};
    }

    function saveOnDevice() {
        if (!editing || !ready || editor.tooLong)
            return;
        const values = editor.value();
        const local = {revision: 0};
        for (const name of ["firstName", "lastName", "organization", "company", "jobTitle", "notes", "details", "emails", "phones", "addresses", "photo"])
            if (name in values)
                local[name] = values[name];
        confirm.show(qsTr("Save a local copy?"),
            qsTr("Create a new contact on this device. This keeps the edited fields without changing the online card or copying its groups."),
            {action: "save", card: local});
    }

    function save() {
        if (!editing || !ready || !writable || editor.tooLong)
            return;
        const values = editor.value();
        if (grouped)
            values.groups = memberGroups;
        if (jmap)
            values.books = memberBooks;
        if (card?.conflict) {
            resolve("local", values);
            return;
        }
        const command = {action: "saveOnline", key, card: values};
        if (shared)
            confirm.show(qsTr("Save to multiple books?"),
                qsTr("This is one contact. Edits will appear in every book that contains it. Check the selected books before syncing."), command);
        else
            request(command);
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
        confirm.show(qsTr("Resolve conflict?"), shared && choice !== "remote"
            ? explanation + " " + qsTr("Changes may affect this contact in other books.") : explanation, command);
    }

    function request(command) {
        if (!ready || !online)
            return;
        if (command.action === "books")
            refreshPending = false;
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
            defaultKey = reply.defaultKey || "";
            defaultLabel = defaultKey ? reply.defaultLabel || qsTr("Unavailable book") : qsTr("On This Device");
            if (creatingDefault) {
                creatingDefault = false;
                if (writable && key === defaultKey) {
                    edit(null);
                    return;
                }
                key = "";
                error = qsTr("The default book changed or is unavailable. Choose a writable book or reset the default.");
                return;
            }
            if (groupFilterId && !groups.some(group => group.id === groupFilterId))
                groupFilterId = "";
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
            skippedNames = reply.skippedNames || [];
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
        clearEditor();
        card = null;
        server = false;
        firstPage();
        search.clear();
        notice = command.action === "resetDefaultOnline" ? qsTr("New contacts will be saved on this device.")
            : command.action === "startMoveOnline" ? qsTr("Copy queued. Sync the destination folder and review the copy before finishing the move.")
            : command.action === "finishMoveOnline" ? qsTr("Removal queued. Sync this folder to finish moving the contact.")
            : command.action === "cancelMoveOnline" ? qsTr("Move cancelled. The original and any uploaded copy stay in place.")
            : command.action === "createGroup" ? qsTr("Group created.")
            : command.action === "sync" ? qsTr("Sync finished.")
            : command.action === "recoverOnline" || command.action === "save" ? qsTr("Copy saved on this device.")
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
        return [entry.removed ? qsTr("Disconnected") : entry.reconnectRequired ? qsTr("Reconnect required") : entry.paused ? qsTr("Paused")
                : entry.downloadOnly ? qsTr("Download only") : entry.writable ? qsTr("Can edit") : qsTr("Read only"),
            entry.key === defaultKey ? qsTr("Default") : "",
            entry.intervalMinutes && !entry.removed ? qsTr("Scheduled") : "",
            entry.shared ? qsTr("Shared") : "",
            entry.skippedCount ? qsTr("%1 skipped").arg(entry.skippedCount) : "",
            entry.pending ? qsTr("%1 pending").arg(entry.pending) : "",
            entry.conflicts === 1 ? qsTr("1 conflict") : entry.conflicts ? qsTr("%1 conflicts").arg(entry.conflicts) : "",
            stamp && !isNaN(stamp) ? qsTr("Last sync %1").arg(ShellTime.formatDateTime(stamp, false))
                : entry.removed ? "" : qsTr("Never synced")].filter(Boolean).join(" · ");
    }

    Connections {
        target: root.online
        function onFinished(reply) { root.finish(reply); }
        function onBooksChanged() {
            if (root.visible)
                root.refreshPending = true;
        }
    }
    Timer {
        interval: 120
        running: root.visible && root.refreshPending && root.ready && !root.editing
            && !debounce.running && !groupFilter.popup.visible
        onTriggered: {
            root.refreshPending = false;
            if (root.card) {
                root.requestedId = root.card.id;
                root.card = null;
                root.server = false;
            }
            root.items = [];
            root.request({action: "books"});
        }
    }
    Timer { id: debounce; interval: 180; onTriggered: root.browse() }
    Shortcut { sequence: "Escape"; enabled: root.visible && root.ready && !groupFilter.popup.visible; onActivated: root.back() }
    Shortcut { sequences: [StandardKey.Save]; enabled: root.visible && root.ready && root.editing; onActivated: root.save() }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: root.visible && root.ready && root.listing
        onActivated: {
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        }
    }
    Shortcut {
        sequences: [StandardKey.New]
        enabled: root.visible && root.ready && root.listing && root.writable
        onActivated: root.edit(null)
    }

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
                text: root.account || qsTr("Connected accounts")
                font.weight: Font.DemiBold
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Action {
                objectName: "onlineMembership"
                visible: root.editing && root.grouped
                text: root.google ? qsTr("Groups…") : qsTr("Groups and books…")
                onClicked: membership.show()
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
                : root.error || (root.editing && root.refreshPending
                    ? qsTr("This book changed while you were editing. Your draft is still here.") : root.book?.error || root.notice)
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
                Keys.onEnterPressed: if (currentItem) (currentItem as Entry).click()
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
            Line {
                objectName: "onlineDefaultLabel"
                visible: !!root.defaultLabel
                text: qsTr("New contacts · %1").arg(root.defaultLabel)
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            RowLayout {
                Action {
                    objectName: "onlineReload"
                    text: qsTr("Reload books")
                    onClicked: root.request({action: "books"})
                }
                Action {
                    objectName: "onlineResetDefault"
                    visible: !!root.defaultKey
                    text: qsTr("Use this device")
                    Accessible.name: qsTr("Save new contacts on this device by default")
                    onClicked: root.request({action: "resetDefaultOnline"})
                }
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
                    objectName: "onlinePreferences"
                    visible: root.connected
                    text: qsTr("Settings…")
                    Accessible.name: qsTr("Address book settings")
                    onClicked: preferences.show(root.book, root.key === root.defaultKey)
                }
                Action {
                    visible: !!root.book?.removed && !root.book.pending
                    text: qsTr("Forget book")
                    onClicked: root.request({action: "purgeOnline", key: root.key})
                }
            }
            RowLayout {
                visible: root.grouped && (root.writable || !!root.groups.length)
                Layout.fillWidth: true
                ShellComboBox {
                    id: groupFilter
                    objectName: "onlineGroupFilter"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: 38
                    enabled: !root.pending && !!root.groups.length
                    Accessible.name: qsTr("Filter contacts by group")
                    model: [qsTr("All groups")].concat(root.groups.map(item => item.label.replace(/</g, "＜")))
                    currentIndex: 1 + root.groups.findIndex(row => row.id === root.groupFilterId)
                    onActivated: index => {
                        root.groupFilterId = root.groups[index - 1]?.id || "";
                        root.firstPage();
                        Qt.callLater(root.browse);
                    }
                }
                Action {
                    visible: root.writable
                    objectName: "onlineNewGroup"
                    text: qsTr("New group…")
                    onClicked: { groupName.clear(); createGroup.open(); }
                }
            }
            Flickable {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(50, skippedLabel.implicitHeight)
                visible: !!root.book?.skippedCount
                contentWidth: width
                contentHeight: skippedLabel.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                ScrollBar.vertical: ShellScrollBar {}
                Line {
                    id: skippedLabel
                    objectName: "onlineSkipped"
                    width: parent.width - 10
                    text: qsTr("%1 skipped").arg(root.book?.skippedCount || 0)
                        + (root.skippedNames.length ? " · " + root.skippedNames.join(" · ") : "")
                    color: ShellTheme.onSurfaceMuted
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
                Keys.onDownPressed: if (root.items.length) people.forceActiveFocus(Qt.TabFocusReason)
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
                Keys.onEnterPressed: if (currentItem) (currentItem as Entry).click()
                delegate: Entry {
                    objectName: "onlinePerson" + index
                    heading: modelData.displayName
                    detail: modelData.incomplete ? qsTr("Incomplete · Read only")
                        : modelData.conflict ? qsTr("Review conflict")
                        : modelData.moveCopy || modelData.moveState ? root.moveNote(modelData)
                        : modelData.deleted ? qsTr("Deletion pending")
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
                objectName: "onlineIncomplete"
                visible: !!root.card && (!!root.card.incomplete || !!root.card.pending || root.moving || !!root.card.moveCopy)
                maximumLineCount: 4
                elide: Text.ElideRight
                text: root.card?.incomplete
                    ? (root.card.pending ? qsTr("Incomplete · Read only. Your changes are saved here. Check the contact on the server and sync again.")
                        : qsTr("Incomplete · Read only. Some details could not be read. Check the contact on the server and sync again."))
                    : (root.moving || root.card?.moveCopy) && !root.card?.conflict ? root.moveNote(root.card)
                    : root.card?.conflict ? (root.card.deleted ? qsTr("You deleted a card the server changed.")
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
            Line {
                visible: !!text
                text: !root.grouped || !root.shown ? "" : [
                    ...root.groups.filter(group => root.shown.groups?.includes(group.id)).map(group => group.label),
                    ...(root.book.siblings || []).filter(entry => root.shown.books?.includes(entry.id)).map(entry => entry.label)
                ].join(" · ")
                maximumLineCount: 2
                elide: Text.ElideRight
                font.pixelSize: 13
                color: ShellTheme.onSurfaceMuted
            }
            ContactCard {
                combined: true
                online: true
                card: root.shown
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width < 480 ? 2 : 4
                visible: !!root.card?.conflict && root.cardWritable
                Action {
                    objectName: "onlineUseServer"
                    text: qsTr("Use server…")
                    onClicked: root.resolve("remote")
                }
                Action {
                    objectName: "onlineKeepLocal"
                    visible: !root.moving
                    text: root.card?.deleted ? qsTr("Delete remote…") : qsTr("Keep mine…")
                    onClicked: root.resolve("local")
                }
                Action {
                    visible: root.pair && !root.moving
                    objectName: "onlineKeepBoth"
                    text: qsTr("Keep both…")
                    onClicked: root.resolve("both")
                }
                Action {
                    visible: root.pair && !root.moving
                    objectName: "onlineMerge"
                    text: qsTr("Merge…")
                    onClicked: root.edit(root.card)
                }
            }
            RowLayout {
                visible: root.moving && !root.card?.conflict && !root.card?.attempted
                Action {
                    objectName: "onlineFinishMove"
                    text: qsTr("Finish move…")
                    visible: root.cardWritable && root.card?.moveState === "ready" && !root.card.pending
                    onClicked: confirm.show(qsTr("Remove original on next sync?"),
                        qsTr("The copy in %1 contains only supported visible fields. Photos and other extra data may be lost when the next sync removes the original. Check the saved copy before continuing.").arg(root.card.moveLabel),
                        root.editRequest("finishMoveOnline"))
                }
                Action {
                    objectName: "onlineCancelMove"
                    text: qsTr("Cancel move…")
                    onClicked: confirm.show(qsTr("Cancel move?"),
                        qsTr("Keep the original and any uploaded copy. Only an unsent, unchanged copy will be discarded."),
                        root.editRequest("cancelMoveOnline"))
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: root.width < 390 ? 2 : 3
                visible: root.cardWritable && !root.card?.conflict && !root.moving && !root.card?.moveCopy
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
                    objectName: "onlineMove"
                    visible: root.canMove
                    text: qsTr("Move to folder…")
                    onClicked: {
                        folderList.currentIndex = -1;
                        moveDialog.open();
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
                visible: !!root.card?.pending && !root.cardWritable
                objectName: "onlineRecover"
                text: qsTr("Save a local copy")
                onClicked: root.request(root.editRequest("recoverOnline"))
            }
        }
        Action {
            objectName: "onlineSaveLocalDraft"
            text: qsTr("Save a local copy…")
            visible: root.editing && (!!root.error || root.refreshPending)
            enabled: root.ready && !editor.tooLong
            onClicked: root.saveOnDevice()
        }
        ContactEditor {
            id: editor
            objectName: "onlineEditor"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.editing
            enabled: !root.pending && !root.blocked
            onlineBook: root.account || qsTr("Online book")
            jmap: root.jmap
            google: root.google
            microsoft: root.microsoft
            photoTool: root.grouped || root.microsoft ? null : root.photoTool
            onSaveRequested: root.save()
            onCancelRequested: root.back()
        }
    }

    function moveNote(record) {
        if (record?.moveCopy)
            return qsTr("Sync this folder to upload the copy. Review the original to finish the move.");
        if (!record?.moveState)
            return "";
        if (record.attempted)
            return qsTr("Removal is unconfirmed. Sync this folder again to check the original.");
        switch (record.moveState) {
        case "copying": return qsTr("Sync %1 to upload the copy. Return here to review the original.").arg(record.moveLabel);
        case "ready": return qsTr("Copy verified in %1. Check it before removing the original.").arg(record.moveLabel);
        case "removing": return qsTr("The next sync of this folder will remove the original. The copy stays in %1.").arg(record.moveLabel);
        default: return qsTr("The copy is unavailable or has changed. Check both folders before continuing.");
        }
    }

    function confirmDelete() {
        const multiple = jmap && card.books?.length > 1;
        confirm.show(multiple ? qsTr("Remove from this book?") : qsTr("Delete contact?"),
            multiple ? qsTr("The next sync will remove this contact from the current address book only. It stays in the other books.")
                : jmap ? qsTr("The next sync removes this contact from this book. If this is its only book, Fastmail deletes the contact.")
                : qsTr("Remove this card and any pending edits. If it already exists on the server, the next sync will delete it there too."),
            editRequest("deleteOnline"));
    }

    ContactBookPreferences {
        id: preferences
        online: root.online
        blocked: root.blocked
        onSaved: {
            root.notice = qsTr("Address book settings saved.");
            Qt.callLater(() => root.request({action: "books"}));
        }
    }

    ShellAppDialog {
        id: moveDialog
        objectName: "onlineMoveDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, parent ? parent.width - 32 : 480)
        height: Math.min(520, parent ? parent.height - 32 : 520)
        modal: true
        focus: true
        title: qsTr("Move to folder")
        contentItem: ColumnLayout {
            spacing: 8
            Line {
                text: qsTr("First, sync the destination to copy the visible contact fields. Photos and other unsupported data stay with the original. Removing the original requires a separate confirmation.")
            }
            ListView {
                id: folderList
                objectName: "onlineMoveFolders"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ShellScrollBar {}
                model: root.destinations
                delegate: ShellItemDelegate {
                    id: folder
                    required property int index
                    required property var modelData
                    objectName: "onlineMoveFolder" + index
                    width: folderList.width - 12
                    selectedOption: ListView.isCurrentItem
                    Accessible.name: modelData.label
                    Accessible.selected: selectedOption
                    contentItem: Line {
                        text: folder.modelData.label
                        font.weight: folder.selectedOption ? Font.DemiBold : Font.Normal
                    }
                    onClicked: folderList.currentIndex = index
                }
            }
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            ShellButton {
                Layout.margins: 10
                text: qsTr("Cancel")
                onClicked: moveDialog.close()
            }
            ShellButton {
                objectName: "onlineStartMove"
                Layout.margins: 10
                text: qsTr("Queue copy")
                highlighted: true
                enabled: root.canMove && !root.blocked && folderList.currentIndex >= 0
                onClicked: {
                    const command = root.editRequest("startMoveOnline");
                    command.destination = root.destinations[folderList.currentIndex].key;
                    moveDialog.close();
                    Qt.callLater(() => root.request(command));
                }
            }
        }
    }

    ShellAppDialog {
        id: createGroup
        objectName: "onlineCreateGroup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent ? parent.width - 32 : 440)
        modal: true
        focus: true
        title: root.google ? qsTr("New Google group") : qsTr("New Fastmail group")
        onOpened: groupName.forceActiveFocus()
        contentItem: ColumnLayout {
            Line {
                text: qsTr("This creates a group on the server now. Other pending edits stay on this device.")
            }
            ShellTextField {
                id: groupName
                objectName: "onlineGroupName"
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: qsTr("Group name")
                Accessible.name: placeholderText
                onAccepted: if (create.enabled) create.click()
            }
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            ShellButton {
                Layout.margins: 10
                text: qsTr("Cancel")
                onClicked: createGroup.close()
            }
            ShellButton {
                id: create
                objectName: "onlineGroupSubmit"
                Layout.margins: 10
                text: qsTr("Create group")
                highlighted: true
                enabled: root.writable && !!groupName.text.trim() && !root.blocked
                onClicked: {
                    const command = {action: "createGroup", key: root.key, label: groupName.text.trim()};
                    createGroup.close();
                    Qt.callLater(() => root.request(command));
                }
            }
        }
    }

    ShellAppDialog {
        id: membership
        objectName: "onlineMembershipDialog"
        property bool chooseBooks: false
        property var editedGroups: []
        property var editedBooks: []
        readonly property var choices: chooseBooks ? root.book?.siblings || [] : root.groups
        readonly property var selected: chooseBooks ? editedBooks : editedGroups
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(464, parent ? parent.width - 32 : 464)
        height: Math.min(530, parent ? parent.height - 32 : 530)
        modal: true
        focus: true
        title: root.google ? qsTr("Contact groups") : qsTr("Groups and address books")
        standardButtons: Dialog.Cancel | Dialog.Apply
        function show() {
            editedGroups = root.memberGroups;
            editedBooks = root.memberBooks;
            chooseBooks = root.jmap && !root.groups.length;
            filter.clear();
            open();
        }
        onApplied: {
            if (root.editing && !root.blocked) {
                root.memberGroups = editedGroups;
                root.memberBooks = editedBooks;
                editor.dirty = true;
            }
            close();
        }
        contentItem: ColumnLayout {
            spacing: 8
            ShellChoice {
                objectName: "onlineMembershipType"
                visible: root.jmap
                Layout.fillWidth: true
                model: [qsTr("Groups"), qsTr("Address books")]
                currentIndex: membership.chooseBooks ? 1 : 0
                onActivated: index => { membership.chooseBooks = index === 1; filter.clear(); }
            }
            Line {
                text: membership.chooseBooks ? qsTr("The current book stays selected. This card is shared across all selected books.")
                    : qsTr("Group changes in this book upload with the contact on the next sync.")
                color: ShellTheme.onSurfaceMuted
            }
            ShellSearchField {
                id: filter
                Layout.fillWidth: true
                placeholderText: qsTr("Filter by name")
                Accessible.name: placeholderText
            }
            ListView {
                id: entries
                objectName: "onlineMembershipList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ShellScrollBar {}
                model: membership.visible ? membership.choices.filter(row => row.label.toLowerCase().includes(filter.text.trim().toLowerCase())) : []
                delegate: ShellCheckBox {
                    id: option
                    required property var modelData
                    required property int index
                    objectName: "onlineMember" + index
                    width: entries.width - 10
                    enabled: modelData.writable && (checked || membership.selected.length < (membership.chooseBooks ? 64 : 256))
                    checked: membership.selected.includes(modelData.id)
                    text: modelData.writable ? modelData.label : qsTr("%1 · Read only").arg(modelData.label)
                    contentItem: Line {
                        leftPadding: option.indicator.width + option.spacing
                        text: option.text
                        color: option.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                    }
                    onToggled: {
                        const next = checked ? membership.selected.concat([modelData.id])
                            : membership.selected.filter(id => id !== modelData.id);
                        if (membership.chooseBooks)
                            membership.editedBooks = next;
                        else
                            membership.editedGroups = next;
                    }
                }
                Line {
                    anchors.centerIn: parent
                    width: parent.width
                    visible: !entries.count
                    horizontalAlignment: Text.AlignHCenter
                    text: filter.text ? qsTr("No matches.") : membership.chooseBooks
                        ? qsTr("No other books selected in Online Accounts.")
                        : qsTr("No groups yet. Use New group from the address book.")
                }
            }
        }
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
