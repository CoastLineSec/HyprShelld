pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root
    objectName: "contactsView"

    required property var contacts
    property bool lifecycleBlocked: false
    property var photoTool: null
    property var exchange: null
    property var online: null
    property bool pendingDefault: false

    function newContact() {
        if (!ready || editing || linking || library.visible)
            return;
        if (!online) {
            edit(null);
            return;
        }
        searchTimer.stop();
        error = "";
        pendingDefault = true;
        if (online.request({action: "defaultOnline"}) === false) {
            pendingDefault = false;
            error = qsTr("Could not check the default address book. Try again.");
        }
    }
    Connections {
        target: root.online
        function onFinished(reply) {
            if (root.pendingDefault)
                Qt.callLater(root.beginNewContact, reply);
        }
    }

    function beginNewContact(reply) {
        pendingDefault = false;
        if (!reply.ok || typeof reply.key !== "string") {
            error = reply.error || qsTr("Check the default book under Organize → Online address books.");
            return;
        }
        if (reply.key)
            openBooks({bookKey: reply.key, create: true});
        else
            edit(null);
    }

    function openBooks(card) {
        if (online && !online.busy && !editing && !linking)
            booksDialog.show(card);
    }
    ContactBooks {
        id: booksDialog
        online: root.online
        photoTool: root.photoTool
        blocked: root.lifecycleBlocked
        onClosed: {
            if (root.selected?.bookKey) {
                root.selected = null;
                root.viewing = false;
            }
            root.reload();
        }
    }
    property var mailStore: null
    property var mailReview: null
    function manageEmail() { mailSheet.start({action: "manage"}); }
    function reviewEmail(request): bool {
        if (!mailReview || !mailStore || mailStore.busy || online?.busy || booksDialog.active || lifecycleBlocked || editing || writing || linking ||
            exchanging || library.visible || mailSheet.visible || linkReview.visible || trash.visible)
            return false;
        if (request.action === "import") {
            if (!transfer)
                return false;
            transfer.showFiles();
            exchange.previewMail(request.vcard);
            mailReview.finishEmail(true, "");
            return true;
        }
        mailSheet.start(request);
        return true;
    }

    ContactMail {
        id: mailSheet
        online: root.online
        store: root.mailStore
        bridge: root.mailReview
        onShowCard: (card, address) => {
            if (root.pending) {
                root.deferredMail = {card, address};
                return;
            }
            root.filterIndex = 0;
            root.listName = root.smartName = "";
            search.clear();
            root.resetPage();
            root.selected = card;
            root.viewing = true;
            if (address) {
                const emails = (card?.emails || []).concat([{label: qsTr("Email"), value: address}]);
                root.edit(Object.assign({}, card || {}, {emails}));
                editor.dirty = true;
            } else {
                Qt.callLater(root.reload);
            }
        }
    }
    readonly property ContactExchange transfer: exchangeDialog.item as ContactExchange
    readonly property bool exchanging: !!transfer?.active
    function shareCard(card) { transfer?.share(card); }

    Loader {
        id: exchangeDialog
        active: !!root.exchange
        sourceComponent: ContactExchange {
            exchange: root.exchange
            onChanged: Qt.callLater(() => {
                root.undoCard = null;
                search.clear();
                root.filterBy(0);
            })
        }
    }
    property var deferredMail: null
    property var selected: null
    property var linked: []
    property int source: 0
    property var linking: null
    property var linkTarget: null
    property var lists: []
    property var smartLists: []
    property string myCardId: ""
    property string listName: ""
    property string smartName: ""
    readonly property var sources: selected ? [selected].concat(linked) : []
    readonly property var sourceCard: sources[Math.max(0, source - 1)] || null
    readonly property var displayCard: {
        if (source !== 0 || !linked.length || !selected)
            return sourceCard;
        const card = Object.assign({}, selected);
        for (const key of ["emails", "phones", "addresses", "details"]) {
            const seen = new Set();
            const rows = [];
            for (const record of sources)
                for (const row of record[key] || []) {
                    const k = JSON.stringify([row.type, row.label, row.value]);
                    if (!seen.has(k)) {
                        seen.add(k);
                        rows.push(row);
                    }
                }
            card[key] = rows;
        }
        return card;
    }
    onSelectedChanged: {
        linked = [];
        source = 0;
        if (selected?.linkedIds?.length)
            Qt.callLater(root.loadLinked);
    }
    function loadLinked() {
        if (!selected || !ready || editing || selected.deleted)
            return;
        const next = selected.linkedIds?.[linked.length];
        if (next)
            request({action: "get", id: next});
    }
    function beginLink(card) {
        linking = card;
        search.clear();
        filterBy(0);
        searching = true;
        Qt.callLater(() => search.forceActiveFocus(Qt.ShortcutFocusReason));
    }
    function showList(name, smart) {
        filterIndex = 0;
        listName = smart ? "" : name;
        smartName = smart ? name : "";
        search.clear();
        resetPage();
        reload();
    }
    property var items: []
    property var undoCard: null
    property int filterIndex: 0
    property int total: 0
    property int offset: 0
    property var previousPages: []
    property bool viewing: false
    property bool editing: false
    property string error: ""
    property var pending: null
    property bool closeAfterDiscard: false
    readonly property bool writing: !!pending && pending.action !== "list"
    readonly property bool unsavedChanges: writing || (editing && editor.dirty) || booksDialog.unsavedChanges
    readonly property bool compact: width < 760
    readonly property bool threePanes: width >= 1260 && height >= 540
    readonly property color accent: ShellTheme.appAccent("Contactsd")
    property bool searching: false
    readonly property bool ready: !pendingDefault && !booksDialog.active && !mailSheet.visible && !root.exchanging && !pending && !contacts.busy && !lifecycleBlocked
        && !discard.visible && !trash.visible && !linkReview.visible && !editor.pickingPhoto
    readonly property var filters: [qsTr("All Contacts"), qsTr("Favorites"), qsTr("Trash"), qsTr("My Card")]
    signal closeRequested()

    function request(payload) {
        pending = payload;
        error = "";
        if (contacts.request(payload) === false) {
            pending = null;
            error = qsTr("Contacts is busy. Try again.");
        }
    }

    function reload() {
        searchTimer.stop();
        if (editing || !ready)
            return;
        request({action: "list", filter: ["all", "favorites", "trash", "me"][filterIndex],
            list: listName, smartList: smartName,
            unified: !linking && filterIndex === 0 && !listName && !smartName,
            query: search.text, offset: offset, limit: 100});
    }

    function resetPage() {
        previousPages = [];
        offset = 0;
        selected = null;
        items = [];
        total = 0;
        viewing = false;
    }

    function filterBy(index) {
        if (editing || !ready)
            return;
        listName = smartName = "";
        filterIndex = index;
        resetPage();
        reload();
    }

    function selectCard(card) {
        if (editing || !ready)
            return;
        if (linking) {
            if (card.bookKey || card.id === linking.id || card.deleted || linking.linkedIds?.includes(card.id)) {
                error = qsTr("Choose another active contact outside this group.");
                return;
            }
            linkTarget = card;
            linkReview.open();
            return;
        }
        selected = card;
        viewing = true;
        error = "";
    }

    function edit(card) {
        if (!ready || editing || card?.bookKey || card?.deleted || linking || library.visible)
            return;
        searchTimer.stop();
        error = "";
        editing = true;
        editor.load(card);
    }

    function save() {
        if (!ready || !editing || editor.tooLong)
            return;
        request({action: "save", card: editor.value()});
    }

    function cancelEdit() {
        editing = false;
        editor.load(null);
        error = "";
    }

    function requestClose(): bool {
        if (booksDialog.active || mailSheet.visible || exchanging || writing || discard.visible || trash.visible || editor.pickingPhoto || linkReview.visible || library.visible)
            return false;
        if (!unsavedChanges)
            return true;
        closeAfterDiscard = true;
        discard.open();
        return false;
    }

    function back() {
        if (!ready)
            return;
        if (editing && editor.dirty) {
            closeAfterDiscard = false;
            discard.open();
        } else if (editing) {
            cancelEdit();
        } else {
            viewing = false;
        }
    }

    function finish(reply) {
        const command = pending;
        if (!command)
            return;
        pending = null;
        if (deferredMail) {
            const open = deferredMail;
            deferredMail = null;
            mailSheet.showCard(open.card, open.address);
            return;
        }
        if (command.action === "list" && command.query !== search.text) {
            Qt.callLater(root.reload);
            return;
        }
        if (!reply.ok) {
            error = reply.error || qsTr("Could not open the local address book.");
            return;
        }
        if (command.action === "get") {
            if (selected?.linkedIds?.[linked.length] === reply.card.id) {
                linked = linked.concat([reply.card]);
                Qt.callLater(root.loadLinked);
            }
            return;
        }
        if (["link","unlink","myCard","saveSmartList","deleteSmartList"].includes(command.action)) {
            if (command.action === "deleteSmartList" && smartName === command.name)
                smartName = "";
            if (command.action === "link" || command.action === "unlink") {
                linking = linkTarget = null;
                search.clear();
                resetPage();
            }
            Qt.callLater(root.reload);
            return;
        }
        if (command.action === "list") {
            myCardId = reply.myCardId || "";
            lists = reply.lists || [];
            smartLists = reply.smartLists || [];
            if (listName && !lists.includes(listName)) {
                listName = "";
                Qt.callLater(root.reload);
                return;
            }
            total = reply.total;
            items = reply.items;
            if (!items.length && offset > 0) {
                resetPage();
                Qt.callLater(root.reload);
                return;
            }
            const match = items.findIndex(item => item.id === selected?.id);
            if (match >= 0 || !viewing || !selected)
                selected = items[Math.max(0, match)] || null;
            people.currentIndex = items.findIndex(item => item.id === selected?.id);
            if (people.currentIndex >= 0)
                people.positionViewAtIndex(people.currentIndex, ListView.Contain);
            return;
        }

        if (command.action === "trash") {
            undoCard = reply.card;
            selected = null;
            viewing = false;
        } else if (editing || command.action === "restore") {
            cancelEdit();
            undoCard = null;
            search.clear();
            filterIndex = 0;
            listName = smartName = "";
            resetPage();
            selected = reply.card;
            viewing = true;
        } else {
            selected = filterIndex === 1 && !reply.card.favorite ? null : reply.card;
            viewing = !!selected;
        }
        Qt.callLater(root.reload);
    }

    Component.onCompleted: reload()
    Connections {
        target: root.contacts
        function onFinished(reply) { root.finish(reply); }
    }
    Timer { id: searchTimer; interval: 140; onTriggered: root.reload() }
    Shortcut {
        sequences: [StandardKey.New]
        enabled: root.ready && !root.editing && !root.linking && !library.visible
        onActivated: root.newContact()
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: !booksDialog.active && !mailSheet.visible && !library.visible && !root.exchanging && !root.editing && !root.writing && !trash.visible
        onActivated: {
            root.viewing = false;
            root.searching = true;
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        }
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: root.ready && root.editing
        onActivated: root.save()
    }
    Shortcut {
        sequence: "Ctrl+E"
        enabled: root.ready && !root.editing && !!root.selected && !root.selected.bookKey && !root.selected.deleted && (!root.linked.length || root.source > 0)
            && (!root.compact || root.viewing)
        onActivated: root.edit(root.sourceCard)
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.ready && !library.visible && (root.editing || (root.compact && root.viewing))
        onActivated: root.back()
    }
    Shortcut {
        sequences: [StandardKey.Refresh]
        enabled: root.ready && !root.editing && !library.visible
        onActivated: { root.viewing = false; root.reload(); }
    }

    component Heading: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        elide: Text.ElideRight
        font.pixelSize: ControlMetrics.precise ? 17 : 19
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        enabled: !root.lifecycleBlocked
        ShellAppHeader {
            appId: "Contactsd"
            Layout.fillWidth: true
            BusyIndicator {
                visible: running && root.width >= 550
                running: !!root.pending || root.pendingDefault
                implicitHeight: 26
                implicitWidth: 26
            }
            ShellAction {
                visible: !root.editing && !(root.compact && root.viewing)
                glyph: "search"
                hint: qsTr("Search contacts")
                onClicked: {
                    root.searching = !root.searching;
                    if (root.searching)
                        search.forceActiveFocus(Qt.ShortcutFocusReason);
                    else if (search.text) {
                        search.clear();
                        root.resetPage();
                        root.reload();
                    }
                }
            }
            ShellAction {
                objectName: "contactsEdit"
                glyph: "pencil"
                hint: qsTr("Edit contact")
                visible: !!root.selected && !root.selected.bookKey && !root.selected.deleted
                    && !root.editing && !root.linking && (!root.linked.length || root.source > 0)
                    && (!root.compact || root.viewing)
                enabled: root.ready
                onClicked: root.edit(root.sourceCard)
            }
            ShellAction {
                objectName: "contactsBack"
                visible: root.compact && root.viewing && !root.editing
                glyph: "arrow-left"
                hint: qsTr("Back")
                enabled: root.ready
                onClicked: root.back()
            }
            ShellAction {
                objectName: "contactsNew"
                visible: !root.editing && !root.linking && !(root.compact && root.viewing)
                enabled: root.ready
                glyph: "plus"
                hint: qsTr("New contact")
                text: root.width >= 570 ? hint : ""
                accent: root.accent
                onClicked: root.newContact()
            }
        }
        RowLayout {
            visible: !root.editing && (!!root.linking || !!root.smartName || !!root.listName)
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: root.linking ? qsTr("Choose a card to link to %1").arg(root.linking.displayName)
                    : root.listName || root.smartName
            }
            ShellButton {
                text: root.linking ? qsTr("Cancel") : qsTr("Clear list")
                enabled: root.ready
                onClicked: { root.linking = null; root.filterBy(0); }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !!root.error || (!!root.undoCard && !root.editing)
            Label {
                objectName: "contactsStatus"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: root.error || qsTr("Moved to Trash")
                color: root.error ? ShellTheme.error : ShellTheme.onSurface
            }
            ShellButton {
                objectName: "contactsReload"
                visible: !!root.error && !root.editing
                enabled: root.ready
                text: qsTr("Reload")
                onClicked: { root.resetPage(); root.reload(); }
            }
            ShellButton {
                objectName: "contactsUndo"
                visible: !!root.undoCard && !root.error && !root.editing
                enabled: root.ready
                text: qsTr("Undo")
                onClicked: root.request({action: "restore", id: root.undoCard.id, revision: root.undoCard.revision})
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            spacing: 0
            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: Math.min(240, root.width * 0.19)
                visible: root.threePanes
                color: ShellTheme.sidebar
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 13
                    spacing: 6
                    Heading { text: qsTr("Library"); Layout.bottomMargin: 10 }
                    Repeater {
                        model: root.filters
                        ShellItemDelegate {
                            required property int index
                            required property string modelData
                            objectName: "contactsFilter" + index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: ControlMetrics.precise ? 38 : 44
                            enabled: root.ready && !root.editing
                            text: modelData
                            selectedOption: !root.listName && !root.smartName && root.filterIndex === index
                            Accessible.selected: selectedOption
                            font.weight: selectedOption ? Font.DemiBold : Font.Normal
                            onClicked: root.filterBy(index)
                        }
                    }
                    ShellItemDelegate {
                        objectName: "contactsOnlineBooks"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!root.online
                        enabled: root.ready && !root.editing && !root.linking
                        text: qsTr("Online books…")
                        onClicked: root.openBooks(null)
                    }
                    Item { Layout.fillHeight: true }
                    ShellItemDelegate {
                        objectName: "contactsNewLocalSidebar"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!root.online && root.height >= 520
                        enabled: root.ready && !root.editing && !root.linking
                        text: qsTr("New on this device")
                        onClicked: root.edit(null)
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: root.height >= 600
                        text: root.online ? qsTr("Choose a default for new contacts in Online books.")
                            : qsTr("New contacts stay on this device.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
            }

            Rectangle {
                Layout.fillHeight: true
                Layout.fillWidth: root.compact
                Layout.preferredWidth: Math.max(240, Math.min(330, root.width * 0.284))
                visible: !root.compact || (!root.viewing && !root.editing)
                enabled: !root.editing && !root.writing
                color: ShellTheme.sidebar
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: ShellTheme.divider
                }
                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 11
                    anchors.rightMargin: 11
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 56
                        spacing: 2
                        Heading { text: qsTr("People"); visible: root.threePanes }
                        ShellComboBox {
                            objectName: "contactsFilter"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: !root.threePanes
                            model: root.filters
                            flat: true
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            currentIndex: root.filterIndex
                            enabled: root.ready
                            Accessible.name: qsTr("Show contacts")
                            onActivated: index => root.filterBy(index)
                        }
                        ShellAction {
                            objectName: "contactsFiles"
                            glyph: "folder"
                            hint: qsTr("Import, export and backups")
                            visible: !!root.exchange && !root.linking
                            enabled: root.ready
                            onClicked: root.transfer.showFiles()
                        }
                        ShellAction {
                            objectName: "contactsLibrary"
                            glyph: "list-filter"
                            hint: qsTr("Organize contacts")
                            visible: !root.linking
                            enabled: root.ready
                            onClicked: library.open()
                        }
                    }
                    ShellSearchField {
                        id: search
                        visible: root.searching || !!text || !!root.linking
                        Layout.bottomMargin: 6
                        objectName: "contactsSearch"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        maximumLength: 256
                        placeholderText: qsTr("Search contacts")
                        Accessible.name: placeholderText
                        onTextEdited: { root.resetPage(); searchTimer.restart(); }
                        onAccepted: if (root.items.length) root.selectCard(root.items[0])
                        Keys.onDownPressed: if (root.items.length) people.forceActiveFocus(Qt.TabFocusReason)
                    }

                    ListView {
                        id: people
                        objectName: "contactsList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 0
                        clip: true
                        spacing: 3
                        enabled: root.ready
                        model: root.items
                        activeFocusOnTab: true
                        keyNavigationEnabled: true
                        ScrollBar.vertical: ShellScrollBar {}
                        Keys.onReturnPressed: if (currentItem) root.selectCard(root.items[currentIndex])
                        Keys.onEnterPressed: if (currentItem) root.selectCard(root.items[currentIndex])
                        onCurrentIndexChanged: {
                            if (activeFocus && currentIndex >= 0 && !root.compact && root.ready)
                                root.selected = root.items[currentIndex];
                        }
                        delegate: ShellItemDelegate {
                            id: person
                            required property var modelData
                            required property int index
                            objectName: "contactRow" + index
                            width: people.width
                            implicitHeight: ControlMetrics.precise ? 51 : 58
                            horizontalPadding: 12
                            focusPolicy: Qt.ClickFocus
                            selectedOption: root.selected?.id === modelData.id || (people.activeFocus && ListView.isCurrentItem)
                            background: Rectangle {
                                radius: ControlMetrics.structured ? 4 : 11
                                color: person.selectedOption ? ShellTheme.selection(root.accent)
                                    : person.hovered ? ShellTheme.surfaceHover : "transparent"
                                border.width: person.visualFocus || (person.selectedOption && ControlMetrics.highContrast) ? 2 : 0
                                border.color: ControlMetrics.focusColor
                            }
                            Accessible.selected: selectedOption
                            Accessible.name: modelData.displayName
                            onClicked: {
                                people.currentIndex = index;
                                root.selectCard(modelData);
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                ContactAvatar { name: person.modelData.displayName; cardPhoto: person.modelData.photo || ""; size: ControlMetrics.precise ? 32 : 38 }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: person.modelData.displayName
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 14
                                        color: person.selectedOption ? root.accent : ShellTheme.onSurface
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        font.pixelSize: 12
                                        text: person.modelData.incomplete ? qsTr("Incomplete · Read only")
                                            : person.modelData.bookLabel || person.modelData.lists?.[0] || person.modelData.organization !== person.modelData.displayName && person.modelData.organization
                                            || person.modelData.emails[0]?.value || person.modelData.phones[0]?.value || ""
                                        visible: !!text && text !== person.modelData.displayName
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        color: ShellTheme.onSurfaceMuted
                                    }
                                }
                                Label {
                                    visible: person.modelData.favorite && !person.selectedOption
                                    text: "★"
                                    color: ShellTheme.warning
                                    Accessible.name: qsTr("Favorite")
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            visible: !root.pending && !root.items.length && !root.error
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: search.text ? qsTr("No matching contacts")
                                : root.filterIndex === 1 ? qsTr("No favorites yet")
                                : root.filterIndex === 2 ? qsTr("Trash is empty") : qsTr("No contacts yet")
                            color: ShellTheme.onSurfaceMuted
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.offset > 0 || root.items.length < root.total
                        enabled: root.ready
                        ShellButton {
                            text: "‹"
                            Accessible.name: qsTr("Previous page")
                            implicitWidth: 40
                            enabled: root.previousPages.length > 0
                            onClicked: {
                                root.offset = root.previousPages[root.previousPages.length - 1];
                                root.previousPages = root.previousPages.slice(0, -1);
                                root.viewing = false;
                                root.selected = null;
                                root.reload();
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("%1–%2").arg(root.offset + 1).arg(root.offset + root.items.length)
                            elide: Text.ElideRight
                            color: ShellTheme.onSurfaceMuted
                        }
                        ShellButton {
                            text: "›"
                            Accessible.name: qsTr("Next page")
                            implicitWidth: 40
                            enabled: root.offset + root.items.length < root.total
                            onClicked: {
                                root.previousPages = root.previousPages.concat([root.offset]);
                                root.offset += root.items.length;
                                root.viewing = false;
                                root.selected = null;
                                root.reload();
                            }
                        }
                    }
                }
            }

            Rectangle {
                color: ShellTheme.canvas
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                visible: !root.compact || root.viewing || root.editing
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: root.compact || ControlMetrics.precise ? 16 : 32
                    anchors.leftMargin: root.compact ? 16 : 38
                    visible: !root.editing && !!root.selected
                    ShellChoice {
                        objectName: "contactsSource"
                        visible: root.linked.length > 0
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        model: [qsTr("Combined")].concat(root.sources.map((c,i) => (i + 1) + " · " + c.displayName))
                        currentIndex: root.source
                        Accessible.name: qsTr("Linked card")
                        onActivated: index => root.source = index
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        visible: root.linked.length > 0 && root.source === 0
                        text: qsTr("Choose a source above to edit or delete a card.")
                        color: ShellTheme.onSurfaceMuted
                    }
                    RowLayout {
                        visible: !!root.selected?.bookKey
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            text: [root.selected?.incomplete ? qsTr("Incomplete · Read only") : "",
                                root.selected?.accountLabel, root.selected?.bookLabel].filter(Boolean).join(" · ")
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurfaceMuted
                        }
                        ShellButton {
                            objectName: "contactsOpenBook"
                            text: qsTr("Open book")
                            enabled: root.ready && !root.linking
                            onClicked: root.openBooks(root.selected)
                        }
                    }
                    ContactCard {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 0
                        visible: !root.editing && !!root.selected
                        enabled: root.ready && !root.linking
                        online: !!root.selected?.bookKey
                        combined: online || (root.linked.length > 0 && root.source === 0)
                        card: root.displayCard
                        onFavoriteRequested: root.request({action: "save",
                            card: Object.assign({}, root.sourceCard, {favorite: !root.sourceCard.favorite})})
                        onTrashRequested: trash.open()
                        onRestoreRequested: root.request({action: "restore",
                            id: root.sourceCard.id, revision: root.sourceCard.revision})
                    }
                }
                ContactEditor {
                    id: editor
                    photoTool: root.photoTool
                    anchors.fill: parent
                    anchors.margins: ControlMetrics.precise ? 13 : 18
                    visible: root.editing
                    enabled: !root.writing
                    onSaveRequested: root.save()
                    onCancelRequested: root.back()
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: !root.editing && !root.selected && !root.pending
                    text: search.text || root.filterIndex !== 0 ? qsTr("Select a contact")
                        : qsTr("Add your first contact with New contact.")
                    color: ShellTheme.onSurfaceMuted
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    ContactLibrary {
        id: library
        view: root
        query: search.text
    }
    ShellAppDialog {
        id: linkReview
        objectName: "contactsLinkReview"
        anchors.centerIn: parent
        width: Math.min(440, root.width - 32)
        modal: true
        title: qsTr("Link these contacts?")
        standardButtons: Dialog.Yes | Dialog.Cancel
        height: Math.min(root.height - 32, 315)
        contentItem: ShellScrollView {
            id: preview
            clip: true
            contentWidth: availableWidth
            Label {
                width: preview.availableWidth
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: [root.linking, root.linkTarget].map(card => [card?.displayName, card?.emails?.[0]?.value || card?.phones?.[0]?.value]
                .filter(Boolean).join(" · ")).join("\n") + "\n\n" + qsTr("Both original cards will be kept. You can unlink them later.")
            }
        }
        onAccepted: root.request({action: "link", id: root.linking.id, otherId: root.linkTarget.id})
    }

    ShellAppDialog {
        id: trash
        objectName: "contactsTrashDialog"
        anchors.centerIn: parent
        width: Math.min(420, root.width - 32)
        modal: true
        title: qsTr("Move this contact to Trash?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Yes
        onAccepted: root.request({action: "trash", id: root.sourceCard.id, revision: root.sourceCard.revision})
    }

    ShellAppDialog {
        id: discard
        objectName: "contactsDiscardDialog"
        anchors.centerIn: parent
        width: Math.min(420, root.width - 32)
        modal: true
        title: qsTr("Discard your unsaved changes?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: {
            root.cancelEdit();
            if (root.closeAfterDiscard)
                root.closeRequested();
        }
    }
}
