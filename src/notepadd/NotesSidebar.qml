pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: root

    required property var library
    required property string currentId
    required property bool canSave

    signal openRequested(string noteId)
    signal newRequested()
    signal saveRequested()
    signal renameRequested(string noteId, string title, string revision)
    signal pinRequested(string noteId, bool pinned, string revision)
    signal deleteRequested(string noteId, string title, string revision)
    signal dismissRequested()

    objectName: "notesSidebar"
    implicitWidth: 260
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
        horizontalPadding: 6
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
        anchors.margins: ControlMetrics.precise ? 8 : 10
        spacing: ControlMetrics.panelGap

        RowLayout {
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                text: qsTr("On This Computer")
                color: ShellTheme.onSurface
                font.pixelSize: 16
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                elide: Text.ElideRight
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
            visible: root.library.available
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

        ShellSearchField {
            id: search
            objectName: "notesSearch"
            Layout.fillWidth: true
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
            text: root.library.query.trim().length ? qsTr("No matching notes. Try another search.")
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
                required property string revision
                required property real updated

                objectName: "noteRow" + index
                width: notes.width - (scrollBar.visible ? scrollBar.width : 0)
                horizontalPadding: 8
                verticalPadding: 5
                selectedOption: noteId === root.currentId
                Accessible.selected: selectedOption
                Accessible.name: pinned ? qsTr("Pinned, %1").arg(title) : title
                Accessible.description: preview
                onClicked: root.openRequested(noteId)
                KeyNavigation.tab: pin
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
                            text: Qt.formatDate(new Date(row.updated), Locale.ShortFormat)
                            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.preview || qsTr("Empty note")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                        font.pixelSize: 13
                    }
                    RowLayout {
                        spacing: 2
                        NoteAction {
                            id: pin
                            KeyNavigation.tab: rename
                            objectName: "pinNote" + row.index
                            text: row.pinned ? qsTr("Unpin") : qsTr("Pin")
                            checked: row.pinned
                            Accessible.name: row.pinned ? qsTr("Unpin %1").arg(row.title) : qsTr("Pin %1").arg(row.title)
                            onClicked: root.pinRequested(row.noteId, !row.pinned, row.revision)
                        }
                        NoteAction {
                            id: rename
                            KeyNavigation.tab: remove
                            objectName: "renameNote" + row.index
                            text: qsTr("Rename")
                            Accessible.name: qsTr("Rename %1").arg(row.title)
                            onClicked: root.renameRequested(row.noteId, row.title, row.revision)
                        }
                        NoteAction {
                            id: remove
                            objectName: "deleteNote" + row.index
                            text: qsTr("Delete")
                            Accessible.name: qsTr("Delete %1").arg(row.title)
                            onClicked: root.deleteRequested(row.noteId, row.title, row.revision)
                        }
                    }
                }
            }
        }
        Item { Layout.fillHeight: true; visible: error.visible }
    }
}
