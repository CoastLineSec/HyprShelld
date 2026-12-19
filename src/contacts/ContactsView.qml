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
    property var selected: null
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
    readonly property bool unsavedChanges: writing || (editing && editor.dirty)
    readonly property bool compact: width < 760
    readonly property bool threePanes: width >= 1000
    readonly property bool ready: !pending && !contacts.busy && !lifecycleBlocked
        && !discard.visible && !trash.visible
    readonly property var filters: [qsTr("All Contacts"), qsTr("Favorites"), qsTr("Trash")]
    signal closeRequested()

    function request(payload) {
        pending = payload;
        error = "";
        contacts.request(payload);
    }

    function reload() {
        searchTimer.stop();
        if (editing || !ready)
            return;
        request({action: "list", filter: ["all", "favorites", "trash"][filterIndex],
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
        filterIndex = index;
        resetPage();
        reload();
    }

    function selectCard(card) {
        if (editing || !ready)
            return;
        selected = card;
        viewing = true;
        error = "";
    }

    function edit(card) {
        if (!ready || editing || card?.deleted)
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
        if (writing || discard.visible || trash.visible)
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
        if (command.action === "list" && command.query !== search.text) {
            Qt.callLater(root.reload);
            return;
        }
        if (!reply.ok) {
            error = reply.error || qsTr("Could not open the local address book.");
            return;
        }
        if (command.action === "list") {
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
        enabled: root.ready && !root.editing
        onActivated: root.edit(null)
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: !root.editing && !root.writing && !trash.visible
        onActivated: {
            root.viewing = false;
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
        enabled: root.ready && !root.editing && !!root.selected && !root.selected.deleted
            && (!root.compact || root.viewing)
        onActivated: root.edit(root.selected)
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.ready && (root.editing || (root.compact && root.viewing))
        onActivated: root.back()
    }
    Shortcut {
        sequences: [StandardKey.Refresh]
        enabled: root.ready && !root.editing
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
        anchors.margins: root.compact ? 12 : 20
        spacing: ControlMetrics.panelGap + 2
        enabled: !root.lifecycleBlocked
        RowLayout {
            Layout.fillWidth: true
            Heading {
                text: qsTr("Contactsd")
                font.pixelSize: ControlMetrics.precise ? 21 : 25
            }
            BusyIndicator {
                visible: running
                running: !!root.pending
                implicitHeight: 32
                implicitWidth: 32
            }
            ShellButton {
                objectName: "contactsBack"
                visible: root.compact && root.viewing && !root.editing
                text: qsTr("Back")
                enabled: root.ready
                onClicked: root.back()
            }
            ShellButton {
                objectName: "contactsNew"
                visible: !root.editing
                enabled: root.ready
                text: qsTr("New contact")
                highlighted: true
                onClicked: root.edit(null)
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
            spacing: ControlMetrics.panelGap + 3
            ShellSectionBackground {
                Layout.fillHeight: true
                Layout.preferredWidth: Math.min(240, root.width * 0.19)
                visible: root.threePanes
                color: ControlMetrics.structured ? ShellTheme.canvas : ShellTheme.card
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
                            selectedOption: root.filterIndex === index
                            Accessible.selected: selectedOption
                            font.weight: selectedOption ? Font.DemiBold : Font.Normal
                            onClicked: root.filterBy(index)
                        }
                    }
                    Item { Layout.fillHeight: true }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("On This Device")
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("These contacts are stored only on this computer.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
            }

            ShellSectionBackground {
                Layout.fillHeight: true
                Layout.fillWidth: root.compact
                Layout.preferredWidth: Math.min(330, root.width * 0.30)
                visible: !root.compact || (!root.viewing && !root.editing)
                enabled: !root.editing && !root.writing
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: ControlMetrics.precise ? 9 : 13
                    spacing: ControlMetrics.panelGap
                    RowLayout {
                        Layout.fillWidth: true
                        Heading { text: root.threePanes ? qsTr("People") : qsTr("On This Device") }
                        Label { text: root.total.toString(); color: ShellTheme.onSurfaceMuted }
                    }
                    ShellChoice {
                        objectName: "contactsFilter"
                        Layout.fillWidth: true
                        visible: !root.threePanes
                        model: root.filters
                        currentIndex: root.filterIndex
                        enabled: root.ready
                        Accessible.name: qsTr("Show contacts")
                        onActivated: index => root.filterBy(index)
                    }
                    ShellSearchField {
                        id: search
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
                            width: people.width - 8
                            implicitHeight: ControlMetrics.precise ? 51 : 62
                            horizontalPadding: 9
                            focusPolicy: Qt.ClickFocus
                            selectedOption: root.selected?.id === modelData.id || (people.activeFocus && ListView.isCurrentItem)
                            Accessible.selected: selectedOption
                            Accessible.name: modelData.displayName
                            onClicked: {
                                people.currentIndex = index;
                                root.selectCard(modelData);
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                ContactAvatar { name: person.modelData.displayName; size: ControlMetrics.precise ? 32 : 38 }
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
                                        color: ShellTheme.onSurface
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: person.modelData.organization !== person.modelData.displayName && person.modelData.organization
                                            || person.modelData.emails[0]?.value || person.modelData.phones[0]?.value || ""
                                        visible: !!text && text !== person.modelData.displayName
                                        elide: Text.ElideRight
                                        textFormat: Text.PlainText
                                        color: ShellTheme.onSurfaceMuted
                                    }
                                }
                                Label {
                                    visible: person.modelData.favorite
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

            ShellSectionBackground {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                visible: !root.compact || root.viewing || root.editing
                ContactCard {
                    anchors.fill: parent
                    anchors.margins: ControlMetrics.precise ? 13 : 18
                    visible: !root.editing && !!root.selected
                    enabled: root.ready
                    card: root.selected
                    onEditRequested: root.edit(root.selected)
                    onFavoriteRequested: root.request({action: "save",
                        card: Object.assign({}, root.selected, {favorite: !root.selected.favorite})})
                    onTrashRequested: trash.open()
                    onRestoreRequested: root.request({action: "restore",
                        id: root.selected.id, revision: root.selected.revision})
                }
                ContactEditor {
                    id: editor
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

    ShellAppDialog {
        id: trash
        objectName: "contactsTrashDialog"
        anchors.centerIn: parent
        width: Math.min(420, root.width - 32)
        modal: true
        title: qsTr("Move this contact to Trash?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Yes
        onAccepted: root.request({action: "trash", id: root.selected.id, revision: root.selected.revision})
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
