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
    property var source: null
    property string destination: ""
    readonly property var choices: tabs.noteSync.collections.filter(c => !c.disconnected)
    readonly property bool fastmail: choices.some(c => c.id === destination && c.provider === "fastmail")
    readonly property bool localOnly: saving && (!!tabs.current.pad || !!tabs.current.noteError)
    readonly property bool choosing: (creating || saving) && !localOnly && choices.length > 1
    readonly property bool deleting: operation === NoteDialog.Delete
    readonly property bool saving: operation === NoteDialog.Save
    readonly property bool creating: operation === NoteDialog.Create

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(414, parent.width - 24)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: deleting ? (destination ? qsTr("Delete Note?") : qsTr("Move to Recently Deleted?")) : creating ? qsTr("New Note")
        : saving ? qsTr("Save to Notes") : qsTr("Rename Note")

    function present(action: int, name: string, id: string, version: string) {
        operation = action;
        source = saving ? { document: tabs.current, text: tabs.current.text } : null;
        // Copying a file or a local note never defaults to a network upload.
        destination = saving || (creating && !choices.some(c => c.id === tabs.library.collection))
            ? "" : tabs.library.collection;
        noteId = id;
        revision = version;
        input.text = name;
        failure = "";
        open();
    }

    onClosed: source = null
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
        if (saving && (!source || source.document !== tabs.current || (!tabs.current.pad && source.text !== tabs.current.text))) {
            failure = qsTr("The source changed. Cancel and review the note before copying it.");
            return;
        }
        const name = input.text.trim();
        const ok = deleting ? tabs.deleteNote(noteId, revision)
            : creating ? tabs.createNote(name, destination)
            : saving ? tabs.saveToNotes(name, revision, destination)
            : tabs.renameNote(noteId, revision, name);
        if (ok) {
            if (creating || saving)
                tabs.noteSync.select(destination);
            accept();
        } else {
            failure = tabs.error || tabs.library.error || qsTr("Could not save this note. Review your changes.");
        }
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            visible: !dialog.choosing
            text: dialog.deleting ? (dialog.fastmail ? qsTr("Permanently delete the local Fastmail draft “%1”?").arg(input.text) : dialog.destination
                ? qsTr("Delete “%1” on Nextcloud and all synced devices? If offline, deletion waits for sync.").arg(input.text)
                : qsTr("You can restore “%1” and its pictures for 30 days. After that, the note is deleted permanently.").arg(input.text))
                : dialog.fastmail ? qsTr("Fastmail draft") : dialog.destination ? qsTr("Nextcloud") : qsTr("On This Computer")
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        ShellComboBox {
            objectName: "noteDestination"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: dialog.choosing
            Accessible.name: qsTr("Save in")
            model: dialog.choices
            textRole: "label"
            currentIndex: dialog.choices.findIndex(c => c.id === dialog.destination)
            onActivated: index => dialog.destination = model[index].id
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
            visible: (dialog.saving || (dialog.creating && !!dialog.destination)) && !dialog.failure
            text: dialog.saving && dialog.tabs.current.localImageCount
                ? (dialog.fastmail ? qsTr("Only text goes into the local Fastmail draft. Choose Publish to upload it. Images stay in this note.")
                    : dialog.destination ? qsTr("Only text will upload to Nextcloud. Images stay in this note.")
                    : qsTr("This copies only the text. Images stay with the original local note."))
                : dialog.fastmail ? qsTr("Drafts stay on this computer until you choose Publish to Fastmail.")
                : dialog.saving && dialog.tabs.current.pad ? qsTr("This clears Scratch Pad on every monitor after saving.")
                : dialog.destination ? qsTr("This note will upload to the selected Nextcloud account.")
                : dialog.tabs.current.fileUrl.toString() || dialog.tabs.current.noteId
                    ? qsTr("Save an independent copy on this computer.")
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
                text: dialog.deleting ? (dialog.destination ? qsTr("Delete") : qsTr("Move")) : dialog.creating ? qsTr("Create")
                    : dialog.saving ? qsTr("Save") : qsTr("Rename")
                highlighted: !dialog.deleting
                enabled: (dialog.deleting || !!input.text.trim()) && dialog.choices.some(c => c.id === dialog.destination)
                onClicked: dialog.submit()
            }
        }
    }
}
