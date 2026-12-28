pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

Item {
    id: strip
    required property LocalNoteImages images
    required property bool compact
    readonly property var note: images.tabs.current
    readonly property bool dialogOpen: choose.visible || exportDialog.visible || removeDialog.visible || viewer.visible
    readonly property bool hasImages: note.localImageCount > 0
    signal returnToEditor()
    implicitHeight: hasImages ? (compact ? 56 : 88) : 40
    objectName: "localImageStrip"

    function chooseImages() {
        choose.noteId = note.noteId;
        choose.open();
    }

    function viewImage(key) {
        viewer.returnFocus = false;
        viewer.showImage(key);
    }

    FileDialog {
        id: choose
        property string noteId
        objectName: "chooseNoteImages"
        title: qsTr("Add Images to Note")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.PNG *.JPG *.JPEG *.WEBP)")]
        onAccepted: {
            strip.images.addFiles(noteId, selectedFiles);
            strip.returnToEditor();
        }
        onRejected: strip.returnToEditor()
    }

    FolderDialog {
        id: exportDialog
        property string noteId
        objectName: "exportImagesDialog"
        title: qsTr("Choose Where to Create the Note Images Folder")
        onAccepted: {
            strip.images.exportAll(noteId, selectedFolder);
            strip.returnToEditor();
        }
        onRejected: strip.returnToEditor()
    }

    NoteImageDialog {
        id: viewer
        property bool returnFocus
        property int returnIndex
        preview: strip.images.preview
        localImages: strip.images
        onAboutToHide: returnIndex = preview.blocks.findIndex(block => block.imageKey === preview.imageKey)
        onClosed: {
            if (returnFocus && gallery.visible && returnIndex >= 0)
                Qt.callLater(gallery.focusAt, returnIndex);
            else
                strip.returnToEditor();
        }
    }

    ShellAppDialog {
        id: removeDialog
        property string noteId
        property string imageId
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(390, parent.width - 24)
        modal: true
        focus: true
        title: qsTr("Remove image?")
        closePolicy: Popup.CloseOnEscape
        onOpened: cancel.forceActiveFocus()
        onClosed: strip.returnToEditor()
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: qsTr("This removes the image from this note. The source file stays unchanged.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    id: cancel
                    objectName: "cancelImageRemoval"
                    text: qsTr("Cancel")
                    onClicked: removeDialog.reject()
                }
                ShellButton {
                    objectName: "confirmImageRemoval"
                    text: qsTr("Remove")
                    onClicked: {
                        strip.images.removeImage(removeDialog.noteId, removeDialog.imageId);
                        removeDialog.accept();
                    }
                }
            }
        }
    }

    onNoteChanged: {
        if (viewer.visible)
            viewer.close();
        if (removeDialog.visible)
            removeDialog.reject();
        if (exportDialog.visible)
            exportDialog.close();
        if (choose.visible)
            choose.close();
    }

    Rectangle { width: parent.width; height: 1; color: ShellTheme.outline }
    RowLayout {
        anchors.fill: parent
        anchors.topMargin: 3
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        spacing: 5

        ShellToolButton {
            objectName: "addNoteImages"
            enabled: !strip.images.busy
            focusPolicy: Qt.TabFocus
            text: strip.hasImages && strip.width < 525 ? qsTr("+ Add") : qsTr("+ Add Images")
            Accessible.name: qsTr("Add images from files")
            onClicked: strip.chooseImages()
        }
        ShellToolButton {
            objectName: "pasteNoteImage"
            enabled: !strip.images.busy
            focusPolicy: Qt.TabFocus
            text: strip.hasImages ? qsTr("Paste") : qsTr("Paste Image")
            Accessible.name: qsTr("Paste an image from the clipboard")
            onClicked: {
                strip.images.paste(true);
                strip.returnToEditor();
            }
        }
        Label {
            visible: !strip.hasImages || strip.images.preview.busy
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: strip.images.busy ? qsTr("Saving images…") : strip.images.preview.busy ? qsTr("Loading…")
                : strip.width < 490 ? qsTr("or drop here") : qsTr("or drop pictures into this note")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        LocalImageGallery {
            id: gallery
            images: strip.images
            compact: strip.compact
            visible: strip.hasImages && !strip.images.preview.busy
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            onOpenRequested: (key, keyboard) => {
                viewer.returnFocus = keyboard;
                viewer.showImage(key);
            }
            onRemovalRequested: key => {
                removeDialog.imageId = key;
                removeDialog.noteId = strip.note.noteId;
                removeDialog.open();
            }
        }
        ShellToolButton {
            objectName: "exportNoteImages"
            visible: strip.hasImages
            enabled: !strip.images.busy && !strip.images.preview.busy
            focusPolicy: Qt.TabFocus
            text: strip.width < 525 ? qsTr("Export…") : qsTr("Export All…")
            Accessible.name: qsTr("Export all original images to a new folder")
            onClicked: {
                exportDialog.noteId = strip.note.noteId;
                exportDialog.open();
            }
        }
    }
}
