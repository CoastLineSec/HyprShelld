pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var library
    property string failure: ""
    signal restored(string noteId)

    objectName: "deletedNotesDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(524, parent.width - 24)
    height: Math.min(parent.height - 24, 170 + Math.min(2, notes.count) * 134)
    title: qsTr("Recently Deleted")
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape

    function present() {
        failure = "";
        if (!library.refreshDeleted())
            return;
        open();
    }

    function restore(id: string, revision: string) {
        if (library.restoreNote(id, revision)) {
            accept();
            restored(id);
        } else {
            failure = library.error;
            library.clearError();
        }
    }

    onOpened: {
        notes.positionViewAtBeginning();
        done.forceActiveFocus();
    }
    Connections {
        target: dialog.library
        function onCollectionChanged() {
            confirm.close();
            dialog.close();
        }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Label {
            objectName: "deletedNotesMessage"
            Layout.fillWidth: true
            color: dialog.failure ? ShellTheme.error : ShellTheme.onSurfaceMuted
            text: dialog.failure || qsTr("Local notes are kept here for 30 days.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "deletedNotesEmpty"
            Layout.fillHeight: true
            Layout.fillWidth: true
            visible: !notes.count
            text: qsTr("No recently deleted notes")
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            color: ShellTheme.onSurface
        }
        ListView {
            id: notes
            objectName: "deletedNotesList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            visible: count > 0
            clip: true
            spacing: 8
            model: dialog.library.recentlyDeleted
            boundsBehavior: Flickable.StopAtBounds
            Accessible.name: dialog.title
            ScrollBar.vertical: ShellScrollBar { id: scrollBar }

            delegate: Rectangle {
                id: row
                required property int index
                required property var modelData
                readonly property string details: [
                    modelData.pinned ? qsTr("Pinned") : "",
                    modelData.pictureCount === 1 ? qsTr("1 picture")
                        : modelData.pictureCount ? qsTr("%1 pictures").arg(modelData.pictureCount) : "",
                    modelData.folderName, ...modelData.noteTags.map(tag => "#" + tag)
                ].filter(text => !!text).join("  ·  ")

                width: notes.width - (scrollBar.visible ? scrollBar.width + 4 : 0)
                height: content.implicitHeight + 20
                color: ShellTheme.well
                radius: ControlMetrics.menuRadius
                border.width: ControlMetrics.borderWidth
                border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline

                ColumnLayout {
                    id: content
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4
                    RowLayout {
                        Label {
                            objectName: "deletedTitle" + row.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                        Label {
                            text: qsTr("Expires %1").arg(ShellTime.formatDateTime(new Date(row.modelData.expiresAt), false))
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!text
                        text: row.modelData.preview
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.onSurfaceMuted
                    }
                    Label {
                        objectName: "deletedDetails" + row.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!text
                        text: row.details
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.accentText
                        font.pixelSize: 12
                    }
                    RowLayout {
                        Layout.topMargin: 3
                        Layout.alignment: Qt.AlignRight
                        ShellToolButton {
                            objectName: "deleteForever" + row.index
                            text: qsTr("Delete Forever…")
                            Accessible.name: qsTr("Permanently delete %1").arg(row.modelData.title)
                            onActiveFocusChanged: if (activeFocus) notes.positionViewAtIndex(row.index, ListView.Contain)
                            onClicked: confirm.ask(row.modelData.noteId, row.modelData.revision, row.modelData.title)
                        }
                        ShellButton {
                            objectName: "restoreNote" + row.index
                            text: qsTr("Restore")
                            Accessible.name: qsTr("Restore %1").arg(row.modelData.title)
                            onActiveFocusChanged: if (activeFocus) notes.positionViewAtIndex(row.index, ListView.Contain)
                            onClicked: dialog.restore(row.modelData.noteId, row.modelData.revision)
                        }
                    }
                }
            }
        }
        ShellButton {
            id: done
            objectName: "closeDeletedNotes"
            Layout.alignment: Qt.AlignRight
            highlighted: true
            text: qsTr("Done")
            onClicked: dialog.reject()
        }
    }

    ShellAppDialog {
        id: confirm
        property string noteId: ""
        property string revision: ""
        property string noteTitle: ""

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(428, parent.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Delete Forever?")

        function ask(id: string, version: string, name: string) {
            noteId = id;
            revision = version;
            noteTitle = name;
            open();
        }

        onOpened: cancel.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                objectName: "permanentDeleteMessage"
                Layout.fillWidth: true
                text: qsTr("Permanently delete “%1” and all its pictures from this computer? This cannot be undone.").arg(confirm.noteTitle)
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    id: cancel
                    objectName: "cancelPermanentDelete"
                    text: qsTr("Cancel")
                    onClicked: confirm.reject()
                }
                ShellButton {
                    objectName: "confirmPermanentDelete"
                    text: qsTr("Delete Forever")
                    onClicked: {
                        dialog.failure = "";
                        if (!dialog.library.deleteForever(confirm.noteId, confirm.revision)) {
                            dialog.failure = dialog.library.error;
                            dialog.library.clearError();
                        }
                        confirm.accept();
                        done.forceActiveFocus();
                    }
                }
            }
        }
    }
}
