pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog
    objectName: "noteDialog"
    required property var tabs
    enum Operation { Create, Save, Rename, Delete }
    property int operation: NoteDialog.Create
    property string noteId: ""
    property string revision: ""
    property string failure: ""
    readonly property bool deleting: operation === NoteDialog.Delete
    readonly property bool saving: operation === NoteDialog.Save
    readonly property bool creating: operation === NoteDialog.Create

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(414, parent.width - 24)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: deleting ? qsTr("Delete Note?") : creating ? qsTr("New Note")
        : saving ? qsTr("Save to Notes") : qsTr("Rename Note")

    function present(action: int, name: string, id: string, version: string) {
        operation = action;
        noteId = id;
        revision = version;
        input.text = name;
        failure = "";
        open();
    }

    onOpened: {
        if (deleting) {
            cancel.forceActiveFocus();
        } else {
            input.forceActiveFocus();
            input.selectAll();
        }
    }

    function submit() {
        if (!confirm.enabled)
            return;
        const name = input.text.trim();
        const ok = deleting ? tabs.deleteNote(noteId, revision)
            : creating ? tabs.createNote(name)
            : saving ? tabs.saveToNotes(name, revision)
            : tabs.renameNote(noteId, revision, name);
        if (ok) {
            accept();
        } else {
            failure = tabs.error || tabs.library.error || qsTr("Could not save this note. Review your changes.");
        }
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: dialog.deleting ? qsTr("Permanently remove “%1” from this computer?").arg(input.text)
                : qsTr("On This Computer")
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        ShellTextField {
            id: input
            objectName: "noteTitle"
            Layout.fillWidth: true
            visible: !dialog.deleting
            Accessible.name: qsTr("Note title")
            placeholderText: Accessible.name
            maximumLength: 120
            onAccepted: dialog.submit()
            onTextEdited: dialog.failure = ""
        }
        Label {
            Layout.fillWidth: true
            visible: dialog.saving && !dialog.failure
            text: dialog.tabs.current.pad ? qsTr("This clears Scratch Pad on every monitor after saving.")
                : dialog.tabs.current.fileUrl.toString() ? qsTr("Save an independent copy. Your file and its open tab stay unchanged.")
                : qsTr("This tab will save changes automatically as a local note.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "noteDialogError"
            Layout.fillWidth: true
            visible: !!dialog.failure
            text: dialog.failure
            textFormat: Text.PlainText
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            ShellButton { id: cancel; objectName: "cancelNote"; text: qsTr("Cancel"); onClicked: dialog.reject() }
            ShellButton {
                id: confirm
                objectName: "confirmNote"
                text: dialog.deleting ? qsTr("Delete") : dialog.creating ? qsTr("Create")
                    : dialog.saving ? qsTr("Save") : qsTr("Rename")
                highlighted: !dialog.deleting
                enabled: dialog.deleting || !!input.text.trim()
                onClicked: dialog.submit()
            }
        }
    }
}
