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
    readonly property bool dialogOpen: choose.visible || removeDialog.visible || viewer.visible
    readonly property bool hasImages: note.localImageCount > 0
    signal returnToEditor()
    implicitHeight: hasImages ? (compact ? 56 : 88) : 40
    objectName: "localImageStrip"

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

    NoteImageDialog {
        id: viewer
        preview: strip.images.preview
        onClosed: strip.returnToEditor()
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
            onClicked: {
                choose.noteId = strip.note.noteId;
                choose.open();
            }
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

        ListView {
            id: gallery
            objectName: "localImageList"
            visible: strip.hasImages && !strip.images.preview.busy
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            clip: true
            orientation: ListView.Horizontal
            boundsBehavior: Flickable.StopAtBounds
            model: strip.images.preview.blocks
            // The preview empties while the new thumbnails are prepared.
            // Reveal newly added pictures without scrolling on every reopen.
            property string lastNote
            property int lastCount: 0
            onCountChanged: {
                if (!count)
                    return;
                if (lastNote === strip.note.noteId && count > lastCount)
                    Qt.callLater(gallery.positionViewAtEnd);
                lastNote = strip.note.noteId;
                lastCount = count;
            }
            spacing: 6
            ScrollBar.horizontal: ShellScrollBar {}
            Accessible.name: qsTr("Images saved in this note")
            delegate: Item {
                id: tile
                required property int index
                required property var modelData
                width: strip.compact ? 84 : 117
                height: gallery.height - 6
                readonly property bool valid: modelData.kind === "image"

                function confirmRemoval() {
                    removeDialog.imageId = modelData.imageKey;
                    removeDialog.noteId = strip.note.noteId;
                    removeDialog.open();
                }

                AbstractButton {
                    id: open
                    objectName: "localImage" + tile.index
                    anchors.fill: parent
                    enabled: tile.valid && !strip.images.busy
                    Accessible.name: qsTr("Open image %1").arg(tile.index + 1)
                    onActiveFocusChanged: if (activeFocus) gallery.positionViewAtIndex(tile.index, ListView.Contain)
                    onClicked: viewer.showImage(tile.modelData.imageKey)
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    Keys.onDeletePressed: tile.confirmRemoval()
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    background: Rectangle {
                        color: ShellTheme.canvas
                        border.color: open.visualFocus || open.hovered ? ShellTheme.primary : ShellTheme.outline
                        border.width: open.visualFocus ? 2 : 1
                        radius: ControlMetrics.fieldRadius
                    }
                    NotePicture {
                        objectName: "noteThumbnail" + tile.index
                        anchors.centerIn: parent
                        visible: tile.valid
                        picture: strip.images.preview.thumbnail(tile.modelData.imageKey)
                        width: Math.max(0, Math.min(parent.width - 8, (parent.height - 8) * implicitWidth / Math.max(implicitHeight, 1)))
                        height: width * implicitHeight / Math.max(implicitWidth, 1)
                    }
                    Label {
                        visible: !tile.valid
                        anchors.centerIn: parent
                        color: ShellTheme.onSurfaceMuted
                        text: qsTr("Unavailable")
                        font.pixelSize: 11
                    }
                }

                ShellToolButton {
                    id: remove
                    objectName: "removeLocalImage" + tile.index
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 3
                    width: 25
                    height: 25
                    padding: 0
                    enabled: !strip.images.busy
                    text: "×"
                    font.pixelSize: 18
                    Accessible.name: qsTr("Remove image %1").arg(tile.index + 1)
                    onActiveFocusChanged: if (activeFocus) gallery.positionViewAtIndex(tile.index, ListView.Contain)
                    onClicked: tile.confirmRemoval()
                    background: Rectangle {
                        radius: width / 2
                        color: ShellTheme.card
                        border.color: remove.visualFocus || remove.hovered ? ShellTheme.primary : ShellTheme.outline
                    }
                }
            }
        }
    }
}
