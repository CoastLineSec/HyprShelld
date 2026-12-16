pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    required property var store
    required property bool locked
    readonly property bool busy: filePicker.visible || folderPicker.visible || conflict.visible
        || (!!store && !!store.exporting)
    readonly property string status: store?.exportStatus || ""
    readonly property bool failed: !!store?.exportFailed
    signal returnFocus()

    function saveAs(file) {
        if (!store || locked || busy)
            return;
        store.cancelExport();
        filePicker.fileId = file.id;
        filePicker.selectedFile = store.suggestedFile(file.id);
        filePicker.open();
    }

    function saveAll() {
        if (!store || locked || busy)
            return;
        store.cancelExport();
        folderPicker.open();
    }

    function cancel() {
        if (filePicker.visible)
            filePicker.close();
        if (folderPicker.visible)
            folderPicker.close();
        if (conflict.visible)
            conflict.reject();
        if (store?.exporting)
            store.cancelExport();
    }

    onBusyChanged: if (!busy && !locked) Qt.callLater(returnFocus)

    Dialogs.FileDialog {
        id: filePicker
        objectName: "emailAttachmentSaveFile"
        property string fileId
        title: qsTr("Save attachment")
        fileMode: Dialogs.FileDialog.SaveFile
        // Use the same Keep both / Replace decision for single and batch saves.
        options: Dialogs.FileDialog.DontConfirmOverwrite | Dialogs.FileDialog.DontResolveSymlinks
        onAccepted: {
            if (!root.locked && root.store)
                root.store.saveFile(fileId, selectedFile);
        }
    }
    Dialogs.FolderDialog {
        id: folderPicker
        objectName: "emailAttachmentSaveFolder"
        title: qsTr("Save all attachments")
        acceptLabel: qsTr("Save here")
        onAccepted: {
            if (!root.locked && root.store)
                root.store.saveAll(selectedFolder);
        }
    }

    Connections {
        target: root.store
        function onConfirmExport(names, canReplace) {
            if (root.locked) {
                root.store.cancelExport();
                return;
            }
            conflict.names = Array.from(names);
            conflict.canReplace = canReplace;
            conflict.open();
        }
    }

    ShellAppDialog {
        id: conflict
        objectName: "emailAttachmentConflict"
        property var names: []
        property bool canReplace: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, parent ? parent.width - 32 : 460)
        modal: true
        focus: true
        title: names.length === 1 ? qsTr("Name already in use") : qsTr("Names already in use")
        closePolicy: Popup.CloseOnEscape
        onOpened: cancelButton.forceActiveFocus(Qt.TabFocusReason)
        onRejected: root.store.cancelExport()
        onClosed: names = []
        function choose(replace) {
            if (!root.locked) {
                close();
                root.store.resolveConflict(replace);
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: conflict.canReplace
                    ? qsTr("Keep both adds a number to each new filename. Replace overwrites the files listed below.")
                    : qsTr("This selection includes a folder, link or special file. Keep both saves numbered copies instead.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            ShellScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(140, namesColumn.implicitHeight)
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Column {
                    id: namesColumn
                    width: parent.width - 12
                    spacing: 4
                    Repeater {
                        model: conflict.names
                        Label {
                            required property string modelData
                            width: namesColumn.width
                            text: modelData
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            color: ShellTheme.onSurface
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                EmailButton {
                    id: cancelButton
                    objectName: "emailAttachmentCancel"
                    text: qsTr("Cancel")
                    onClicked: conflict.reject()
                }
                Item { Layout.fillWidth: true }
                EmailButton {
                    objectName: "emailAttachmentReplace"
                    visible: conflict.canReplace
                    text: conflict.names.length > 1 ? qsTr("Replace all") : qsTr("Replace")
                    onClicked: conflict.choose(true)
                }
                EmailButton {
                    objectName: "emailAttachmentKeep"
                    highlighted: true
                    text: qsTr("Keep both")
                    onClicked: conflict.choose(false)
                }
            }
        }
    }
}
