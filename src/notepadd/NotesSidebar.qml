pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: root

    required property var library
    required property var sync
    required property var backup
    required property bool imagesBusy
    required property string currentId
    required property bool canSave
    readonly property bool multiple: sync.collections.length > 1
    readonly property var selected: sync.collections.find(c => c.id === library.collection)
    readonly property bool disconnected: !!selected?.disconnected
    readonly property bool fastmail: selected?.provider === "fastmail"
    readonly property bool dialogOpen: organization.visible || deleted.visible || backups.visible || backup.busy
    readonly property string filters: [
        library.folderFilter === "*" ? qsTr("Unfiled") : library.folderFilter,
        library.tagFilter ? "#" + library.tagFilter : "",
        library.picturesOnly ? qsTr("With pictures") : ""
    ].filter(s => !!s).join("  ·  ")

    signal openRequested(string noteId)
    signal newRequested()
    signal saveRequested()
    signal renameRequested(string noteId, string title, string revision)
    signal pinRequested(string noteId, bool pinned, string revision)
    signal deleteRequested(string noteId, string title, string revision)
    signal dismissRequested()
    signal disconnectRequested(string key, string name, bool remove)

    objectName: "notesSidebar"
    implicitWidth: 270
    Keys.onEscapePressed: root.dismissRequested()

    function focusSearch() {
        if (search.enabled) {
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        } else {
            retry.forceActiveFocus(Qt.ShortcutFocusReason);
        }
    }

    function resetSearch() {
        search.clear();
        applySearch();
    }

    function applySearch() {
        searchDelay.stop();
        root.library.query = search.text;
    }

    Timer {
        id: searchDelay
        interval: 140
        onTriggered: root.applySearch()
    }

    NoteOrganizationDialog {
        id: organization
        library: root.library
        onClosed: if (root.visible) Qt.callLater(root.focusSearch)
    }

    RecentlyDeletedDialog {
        id: deleted
        library: root.library
        onRestored: id => root.openRequested(id)
        onRejected: if (root.visible) deletedButton.forceActiveFocus()
    }

    NoteBackupDialog {
        id: backups
        backup: root.backup
        onClosed: if (root.visible) backupButton.forceActiveFocus()
    }

    function firstResult(open: bool) {
        applySearch();
        if (!notes.visible || !notes.count)
            return;
        notes.currentIndex = 0;
        notes.positionViewAtBeginning();
        notes.forceLayout();
        const first = notes.currentItem as ShellItemDelegate;
        if (open && first)
            first.click();
        else
            notes.forceActiveFocus(Qt.TabFocusReason);
    }

    component NoteAction: ShellToolButton {
        Layout.fillWidth: true
        implicitHeight: 30
        horizontalPadding: 3
        font.pixelSize: 12
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }

    Rectangle {
        anchors.fill: parent
        color: ShellTheme.card
        radius: ControlMetrics.menuRadius
        border.width: ControlMetrics.borderWidth
        border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ControlMetrics.precise || root.height < 380 ? 8 : 10
        spacing: root.height < 380 ? 2 : ControlMetrics.panelGap

        RowLayout {
            Label {
                visible: !root.multiple
                Layout.fillWidth: true
                Layout.leftMargin: 4
                text: qsTr("On This Computer")
                color: ShellTheme.onSurface
                font.pixelSize: 16
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                elide: Text.ElideRight
            }
            ShellComboBox {
                id: picker
                objectName: "noteCollection"
                visible: root.multiple
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: qsTr("Note collection")
                model: root.sync.collections
                textRole: "label"
                currentIndex: root.sync.collections.findIndex(c => c.id === root.library.collection)
                onActivated: index => {
                    root.resetSearch();
                    root.sync.select(model[index].id);
                }
            }
            ShellToolButton {
                objectName: "closeNotes"
                implicitWidth: 34
                implicitHeight: 34
                text: "×"
                font.pixelSize: 20
                Accessible.name: qsTr("Close notes sidebar")
                onClicked: root.dismissRequested()
            }
        }

        RowLayout {
            visible: !!root.library.collection && !root.disconnected
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                objectName: "syncStatus"
                text: root.sync.status
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            NoteAction {
                objectName: "syncNow"
                text: qsTr("Sync")
                Layout.fillWidth: false
                enabled: !root.sync.busy
                onClicked: root.sync.sync()
            }
        }

        RowLayout {
            visible: root.disconnected
            NoteAction {
                objectName: "keepCollection"
                text: qsTr("Keep Locally")
                onClicked: root.disconnectRequested(root.selected.id, root.selected.label, false)
            }
            NoteAction {
                objectName: "removeCollection"
                text: qsTr("Remove Copies")
                onClicked: root.disconnectRequested(root.selected.id, root.selected.label, true)
            }
        }

        RowLayout {
            visible: root.library.available && !root.disconnected
            spacing: ControlMetrics.panelGap
            ShellButton {
                objectName: "newNote"
                Layout.fillWidth: true
                highlighted: true
                text: qsTr("New Note")
                onClicked: root.newRequested()
            }
            ShellButton {
                objectName: "saveToNotes"
                Layout.fillWidth: true
                text: qsTr("Save to Notes")
                enabled: root.canSave
                onClicked: root.saveRequested()
            }
        }

        RowLayout {
            spacing: 4
            ShellSearchField {
                id: search
                objectName: "notesSearch"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                enabled: root.library.available
                placeholderText: qsTr("Search notes")
                Accessible.name: placeholderText
                text: root.library.query
                onTextEdited: {
                    if (text.length)
                        searchDelay.restart();
                    else
                        root.applySearch();
                }
                onAccepted: root.firstResult(true)
                Keys.onDownPressed: root.firstResult(false)
            }
            ShellToolButton {
                objectName: "filterNotes"
                text: qsTr("Filters")
                checked: !!root.filters || root.library.sortOrder !== "recent"
                enabled: root.library.available
                Accessible.name: qsTr("Sort and filter notes")
                onClicked: {
                    root.applySearch();
                    organization.browse();
                }
            }
        }

        RowLayout {
            visible: !!root.filters
            Label {
                objectName: "activeNoteFilters"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.filters
                textFormat: Text.PlainText
                font.pixelSize: 12
                color: ShellTheme.accentText
                elide: Text.ElideRight
            }
            NoteAction {
                Layout.fillWidth: false
                objectName: "clearNoteFilters"
                text: qsTr("Clear")
                Accessible.name: qsTr("Clear folder, tag and picture filters")
                onClicked: root.library.setView("", "", false, root.library.sortOrder)
            }
        }

        Label {
            id: error
            objectName: "notesError"
            Layout.fillWidth: true
            visible: !root.library.available || !!root.library.error
            text: root.library.error || qsTr("Local notes are unavailable.")
            textFormat: Text.PlainText
            color: ShellTheme.error
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
        }
        ShellButton {
            id: retry
            objectName: "retryNotes"
            visible: error.visible
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Retry")
            onClicked: if (root.library.open()) root.focusSearch()
        }

        Label {
            objectName: "notesEmpty"
            Layout.fillWidth: true
            Layout.topMargin: 12
            visible: !error.visible && !root.library.count
            text: root.filters ? qsTr("No matching notes. Adjust the filters or search.")
                : root.library.query.trim().length ? qsTr("No matching notes. Try another search.")
                : qsTr("Create a note or save a copy of your current text here.")
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
        }

        ListView {
            id: notes
            objectName: "notesList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            visible: !error.visible
            clip: true
            model: root.library
            boundsBehavior: Flickable.StopAtBounds
            spacing: ControlMetrics.panelGap
            highlightMoveDuration: ControlMetrics.feedbackDuration
            Accessible.name: qsTr("Saved notes")
            ScrollBar.vertical: ShellScrollBar { id: scrollBar }

            delegate: ShellItemDelegate {
                id: row
                required property int index
                required property string noteId
                required property string title
                required property string preview
                required property bool pinned
                required property bool lockedNote
                required property bool hasOriginal
                required property int pictureCount
                required property string matchedCaption
                required property string folderName
                required property var noteTags
                required property string labelVersion
                readonly property bool editable: !lockedNote && !root.disconnected
                readonly property string labels: [folderName, ...noteTags.map(tag => "#" + tag)].filter(s => !!s).join("  ·  ")
                required property string syncState
                required property string revision
                required property real updated

                objectName: "noteRow" + index
                width: notes.width - (scrollBar.visible ? scrollBar.width : 0)
                horizontalPadding: 8
                verticalPadding: 5
                selectedOption: noteId === root.currentId
                Accessible.selected: selectedOption
                Accessible.name: pinned ? qsTr("Pinned, %1").arg(title) : title
                Accessible.description: [labels, matchedCaption || preview].join(" ")
                onClicked: root.openRequested(noteId)
                KeyNavigation.tab: pin.visible ? pin : rename.visible ? rename : organize
                Keys.onReturnPressed: root.openRequested(noteId)
                Keys.onEnterPressed: root.openRequested(noteId)
                Keys.onUpPressed: event => {
                    event.accepted = row.index === 0;
                    if (event.accepted)
                        root.focusSearch();
                }

                contentItem: ColumnLayout {
                    spacing: 3
                    RowLayout {
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: row.selectedOption ? ShellTheme.accentText : ShellTheme.onSurface
                            font.weight: Font.DemiBold
                        }
                        Label {
                            text: row.lockedNote ? qsTr("Read-only")
                                : row.syncState === "uncertain" ? qsTr("Unconfirmed")
                                : row.syncState === "queued" ? (root.fastmail ? qsTr("Local draft") : qsTr("Pending"))
                                : Qt.formatDate(new Date(row.updated), Locale.ShortFormat)
                            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.matchedCaption ? qsTr("Caption · %1").arg(row.matchedCaption)
                            : row.pictureCount ? (row.pictureCount === 1 ? qsTr("1 image")
                            : qsTr("%1 images").arg(row.pictureCount)) + (row.preview ? " · " + row.preview : "")
                            : row.preview || qsTr("Empty note")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                        font.pixelSize: 13
                    }
                    Label {
                        objectName: "noteLabels" + row.index
                        visible: !!row.labels
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.labels
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.accentText
                        font.pixelSize: 12
                    }
                    RowLayout {
                        spacing: 2
                        NoteAction {
                            id: pin
                            visible: row.editable && !root.fastmail && row.syncState !== "uncertain"
                            KeyNavigation.tab: rename
                            objectName: "pinNote" + row.index
                            text: row.pinned ? qsTr("Unpin") : qsTr("Pin")
                            checked: row.pinned
                            Accessible.name: row.pinned ? qsTr("Unpin %1").arg(row.title) : qsTr("Pin %1").arg(row.title)
                            onClicked: root.pinRequested(row.noteId, !row.pinned, row.revision)
                        }
                        NoteAction {
                            id: rename
                            visible: row.editable && row.syncState !== "uncertain"
                            KeyNavigation.tab: organize
                            objectName: "renameNote" + row.index
                            text: qsTr("Rename")
                            Accessible.name: qsTr("Rename %1").arg(row.title)
                            onClicked: root.renameRequested(row.noteId, row.title, row.revision)
                        }
                        NoteAction {
                            id: organize
                            objectName: "organizeNote" + row.index
                            text: qsTr("Organize")
                            Accessible.name: qsTr("Organize %1").arg(row.title)
                            onClicked: organization.fileNote(row.noteId, row.labelVersion, row.title, row.folderName, row.noteTags)
                        }
                        NoteAction {
                            id: remove
                            visible: row.editable && row.syncState !== "uncertain" && (!root.fastmail || !row.hasOriginal)
                            objectName: "deleteNote" + row.index
                            text: qsTr("Delete")
                            Accessible.name: qsTr("Delete %1").arg(row.title)
                            onClicked: root.deleteRequested(row.noteId, row.title, row.revision)
                        }
                        NoteAction {
                            objectName: "keepUnconfirmed" + row.index
                            visible: row.editable && row.syncState === "uncertain"
                            enabled: !root.sync.busy
                            text: qsTr("Keep Locally")
                            onClicked: if (root.sync.keepUncertain(row.noteId, row.revision)) root.sync.select("")
                        }
                    }
                }
            }
        }
        Item { Layout.fillHeight: true; visible: error.visible }
        RowLayout {
            visible: root.library.available && !root.library.collection
            NoteAction {
                id: deletedButton
                objectName: "recentlyDeleted"
                text: root.library.recentlyDeleted.length
                    ? qsTr("Recently Deleted (%1)").arg(root.library.recentlyDeleted.length)
                    : qsTr("Recently Deleted")
                onClicked: deleted.present()
            }
            NoteAction {
                id: backupButton
                objectName: "noteBackups"
                text: qsTr("Backups…")
                enabled: !root.imagesBusy && !root.backup.busy
                Accessible.name: qsTr("Back up and restore local notes")
                onClicked: backups.open()
            }
        }
    }
}
