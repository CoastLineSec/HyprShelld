pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var backup
    property string progress: ""
    property var selected: ({})
    readonly property bool reviewing: backup.reviewing && !backup.busy
    readonly property int selectedCount: Object.keys(selected).length
    readonly property bool compact: parent.height < 450
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var matches: !reviewing ? [] : !query ? backup.entries :
        backup.entries.filter(note => [note.title, note.folder, note.preview, ...note.tags]
            .some(text => text.toLowerCase().includes(query)))

    objectName: "noteBackupDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(reviewing ? 568 : 488, parent.width - 24)
    height: reviewing ? Math.min(544, parent.height - 20) : implicitHeight
    title: reviewing ? qsTr("Restore Notes") : qsTr("Back Up and Restore")
    modal: true
    focus: true
    closePolicy: backup.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    onClosed: backup.clear()
    onOpened: create.forceActiveFocus()
    onReviewingChanged: {
        if (reviewing) {
            search.clear();
            selectNotes("new");
            emptyFolders.checked = backup.emptyFolders.length > 0;
            search.forceActiveFocus();
        } else {
            selected = {};
        }
    }

    function selectNotes(which: string) {
        const next = query ? Object.assign({}, selected) : {};
        const entries = query ? matches : backup.entries;
        for (const note of entries) {
            if (which === "all" || (which === "new" && !note.conflict))
                next[note.id] = true;
            else if (query)
                delete next[note.id];
        }
        selected = next;
    }

    function toggle(id: string, checked: bool) {
        const next = Object.assign({}, selected);
        if (checked)
            next[id] = true;
        else
            delete next[id];
        selected = next;
    }

    FolderDialog {
        id: destination
        objectName: "noteBackupDestination"
        title: qsTr("Choose a Folder for the Backup")
        onAccepted: {
            dialog.progress = qsTr("Creating backup…");
            dialog.backup.save(selectedFolder);
        }
    }
    FileDialog {
        id: source
        objectName: "noteBackupSource"
        title: qsTr("Choose a Notes Backup")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Notepadd backups (*.notepadd.zip)")]
        onAccepted: {
            dialog.progress = qsTr("Checking notes and pictures…");
            dialog.backup.inspect(selectedFile);
        }
    }

    component Explanation: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
    }

    contentItem: ColumnLayout {
        spacing: dialog.compact ? 4 : 10
        ColumnLayout {
            visible: !dialog.reviewing && !dialog.backup.busy
            Layout.fillWidth: true
            spacing: 10
            Explanation {
                text: qsTr("Save all notes under On This Computer, including pictures, folders, tags and pins. Account collections and Recently Deleted are excluded.")
            }
            Explanation {
                text: qsTr("Backups are unencrypted. Choose a private folder.")
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
            }
            RowLayout {
                Layout.fillWidth: true
                ShellButton {
                    id: create
                    objectName: "createNoteBackup"
                    text: qsTr("Create Backup…")
                    Layout.fillWidth: true
                    onClicked: destination.open()
                }
                ShellButton {
                    objectName: "openNoteBackup"
                    text: qsTr("Open Backup…")
                    Layout.fillWidth: true
                    onClicked: source.open()
                }
            }
        }
        Explanation {
            objectName: "backupStatus"
            text: dialog.backup.busy ? dialog.progress : dialog.backup.error || dialog.backup.message
            visible: !!text
            color: dialog.backup.error ? ShellTheme.error : ShellTheme.accentText
            Accessible.role: Accessible.AlertMessage
        }
        ColumnLayout {
            visible: dialog.reviewing
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: dialog.compact ? 3 : 8
            Explanation {
                text: qsTr("Matches start unchecked. Select one to restore a separate copy. Existing notes stay unchanged.")
                visible: dialog.backup.entries.length > 0
            }
            RowLayout {
                visible: dialog.backup.entries.length > 0
                ShellSearchField {
                    id: search
                    objectName: "backupSearch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: qsTr("Filter notes")
                    Accessible.name: placeholderText
                }
                ShellToolButton {
                    objectName: "selectNewNotes"
                    text: qsTr("New only")
                    onClicked: dialog.selectNotes("new")
                }
                ShellToolButton {
                    objectName: "selectAllNotes"
                    text: qsTr("All")
                    onClicked: dialog.selectNotes("all")
                }
                ShellToolButton {
                    objectName: "selectNoNotes"
                    text: qsTr("None")
                    onClicked: dialog.selectNotes("none")
                }
            }
            ListView {
                id: list
                objectName: "backupNotes"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                visible: count > 0
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 4
                model: dialog.matches
                Accessible.name: qsTr("Notes in backup")
                ScrollBar.vertical: ShellScrollBar { id: scrollBar }

                delegate: ShellCheckBox {
                    id: row
                    required property int index
                    required property var modelData
                    readonly property string details: [
                        modelData.pinned ? qsTr("Pinned") : "",
                        modelData.pictureCount === 1 ? qsTr("1 picture") :
                            modelData.pictureCount ? qsTr("%1 pictures").arg(modelData.pictureCount) : "",
                        modelData.folder, ...modelData.tags.map(tag => "#" + tag)
                    ].filter(t => !!t).join("  ·  ")
                    objectName: "backupNote" + index
                    width: list.width - (scrollBar.visible ? scrollBar.width + 4 : 0)
                    checked: !!dialog.selected[modelData.id]
                    onToggled: dialog.toggle(modelData.id, checked)
                    onActiveFocusChanged: if (activeFocus) list.positionViewAtIndex(index, ListView.Contain)
                    Accessible.name: [modelData.title, status.text, details, modelData.preview].join(" ")
                    text: modelData.title
                    padding: dialog.compact ? 5 : 8
                    background: Rectangle {
                        radius: ControlMetrics.menuRadius
                        color: row.hovered ? ShellTheme.surfaceHover : ShellTheme.well
                        border.width: row.visualFocus ? ControlMetrics.focusWidth : ControlMetrics.borderWidth
                        border.color: row.visualFocus ? ControlMetrics.focusColor : ShellTheme.outline
                    }
                    contentItem: ColumnLayout {
                        spacing: 3
                        RowLayout {
                            Layout.leftMargin: row.indicator.width + 8
                            Label {
                                objectName: "backupTitle" + row.index
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: row.modelData.title
                                font.weight: Font.DemiBold
                                color: ShellTheme.onSurface
                            }
                            Label {
                                id: status
                                objectName: "backupMatch" + row.index
                                text: row.modelData.conflict === "existing" ? qsTr("Already in library")
                                    : row.modelData.conflict === "deleted" ? qsTr("Recently deleted")
                                    : row.modelData.conflict ? qsTr("Same title") : qsTr("New")
                                font.pixelSize: 12
                                color: ShellTheme.accentText
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.leftMargin: row.indicator.width + 8
                            visible: !!row.details && !!row.modelData.preview
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: row.modelData.preview
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.leftMargin: row.indicator.width + 8
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: row.details || row.modelData.preview || qsTr("Empty note")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                    }
                }
            }
            Explanation {
                Layout.fillHeight: true
                visible: !list.count
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: dialog.backup.entries.length ? qsTr("No matching notes.") : qsTr("This backup contains only empty folders.")
            }
            ShellCheckBox {
                id: emptyFolders
                objectName: "restoreEmptyFolders"
                visible: dialog.backup.emptyFolders.length > 0
                text: qsTr("Include empty folders (%1)").arg(dialog.backup.emptyFolders.length)
            }
        }
        RowLayout {
            visible: !dialog.backup.busy
            Label {
                objectName: "backupCount"
                visible: dialog.reviewing
                text: qsTr("%1 of %2 selected").arg(dialog.selectedCount).arg(dialog.backup.entries.length)
                color: ShellTheme.onSurfaceMuted
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "closeNoteBackups"
                text: dialog.reviewing ? qsTr("Cancel") : qsTr("Done")
                onClicked: dialog.reject()
            }
            ShellButton {
                objectName: "restoreSelectedNotes"
                visible: dialog.reviewing
                enabled: dialog.selectedCount > 0 || (emptyFolders.visible && emptyFolders.checked)
                highlighted: true
                text: qsTr("Restore")
                onClicked: {
                    dialog.progress = qsTr("Restoring notes…");
                    dialog.backup.restore(Object.keys(dialog.selected), emptyFolders.checked);
                }
            }
        }
    }
}
