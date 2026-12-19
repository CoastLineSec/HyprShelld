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
    readonly property bool busy: review.visible || filePicker.visible || folderPicker.visible || conflict.visible
        || (!!store && !!store.exporting)
    readonly property string status: store?.exportStatus || ""
    readonly property bool failed: !!store?.exportFailed
    readonly property var copies: Array.from(store?.items || [])
    property bool preparing: false
    signal returnFocus()

    function saveAs(file) {
        if (file?.id)
            beginSave(file.id);
    }

    function saveAll() {
        beginSave("");
    }

    function beginSave(fileId) {
        if (!store || locked || busy)
            return;
        // Inspect the downloaded copies, including files added by Save all.
        const selection = copies.filter(file => !fileId || file.id === fileId);
        if (!selection.length)
            return;
        store.cancelExport();
        preparing = true;
        filePicker.fileId = fileId;
        review.warnings = selection.filter(file => !!file.warning);
        if (review.warnings.length)
            review.open();
        else
            chooseDestination();
    }

    function chooseDestination() {
        if (!preparing || !store || locked)
            return;
        if (filePicker.fileId) {
            filePicker.selectedFile = store.suggestedFile(filePicker.fileId);
            filePicker.open();
        } else {
            folderPicker.open();
        }
    }

    function cancel() {
        preparing = false;
        if (review.visible)
            review.reject();
        if (filePicker.visible)
            filePicker.close();
        if (folderPicker.visible)
            folderPicker.close();
        if (conflict.visible)
            conflict.reject();
        if (store?.exporting)
            store.cancelExport();
    }

    // Never apply an earlier review or picker result to replacement files.
    onCopiesChanged: if (preparing) cancel()
    onLockedChanged: if (locked && preparing) cancel()
    function restoreFocus() {
        if (!busy && !locked)
            returnFocus();
    }
    onBusyChanged: if (!busy && !locked) Qt.callLater(restoreFocus)

    Dialogs.FileDialog {
        id: filePicker
        objectName: "emailAttachmentSaveFile"
        property string fileId
        title: qsTr("Save attachment")
        fileMode: Dialogs.FileDialog.SaveFile
        // Use the same Keep both / Replace decision for single and batch saves.
        options: Dialogs.FileDialog.DontConfirmOverwrite | Dialogs.FileDialog.DontResolveSymlinks
        onRejected: root.preparing = false
        onAccepted: {
            if (root.preparing && !root.locked && root.store) {
                root.preparing = false;
                root.store.saveFile(fileId, selectedFile);
            }
        }
    }
    Dialogs.FolderDialog {
        id: folderPicker
        objectName: "emailAttachmentSaveFolder"
        title: qsTr("Save all attachments")
        acceptLabel: qsTr("Save here")
        onRejected: root.preparing = false
        onAccepted: {
            if (root.preparing && !root.locked && root.store) {
                root.preparing = false;
                root.store.saveAll(selectedFolder);
            }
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
        id: review
        objectName: "emailAttachmentWarnings"
        property var warnings: []
        readonly property string description: warnings.map(file => file.name + " · " + file.warning).join("\n")
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, parent ? parent.width - 32 : 480)
        modal: true
        focus: true
        title: qsTr("Check attachments before saving")
        closePolicy: Popup.CloseOnEscape
        onOpened: {
            const area = warningScroll.contentItem as Flickable;
            if (area)
                area.contentY = area.originY;
            cancelWarning.forceActiveFocus(Qt.TabFocusReason);
        }
        onRejected: root.preparing = false
        onAccepted: root.chooseDestination()
        onClosed: warnings = []
        contentItem: ColumnLayout {
            spacing: 12
            Keys.onPressed: event => {
                const area = warningScroll.contentItem as Flickable;
                if (!area || (event.key !== Qt.Key_PageUp && event.key !== Qt.Key_PageDown))
                    return;
                const last = area.originY + Math.max(0, area.contentHeight - area.height);
                const delta = event.key === Qt.Key_PageUp ? -area.height : area.height;
                area.contentY = Math.max(area.originY, Math.min(area.contentY + delta, last));
                event.accepted = true;
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Only open these files if you trust their source and expected to receive them.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            ShellScrollView {
                id: warningScroll
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: Math.min(190, warningRows.implicitHeight)
                clip: true
                stableGutter: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Column {
                    id: warningRows
                    width: warningScroll.availableWidth
                    spacing: 8
                    Repeater {
                        model: review.warnings
                        delegate: Column {
                            id: entry
                            required property int index
                            required property var modelData
                            width: warningRows.width
                            spacing: 3
                            Label {
                                objectName: "emailAttachmentWarningName-" + entry.index
                                width: entry.width
                                text: entry.modelData.name
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                font.weight: Font.DemiBold
                                color: ShellTheme.onSurface
                            }
                            Label {
                                objectName: "emailAttachmentWarningReason-" + entry.index
                                width: entry.width
                                text: entry.modelData.warning
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.warning
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                EmailButton {
                    id: cancelWarning
                    objectName: "emailAttachmentWarningCancel"
                    text: qsTr("Cancel")
                    Accessible.description: review.description
                    onClicked: review.reject()
                }
                Item { Layout.fillWidth: true }
                EmailButton {
                    objectName: "emailAttachmentWarningContinue"
                    text: qsTr("Choose destination…")
                    Accessible.description: review.description
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: review.accept()
                }
            }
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
