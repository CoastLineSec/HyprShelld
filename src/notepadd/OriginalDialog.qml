pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var tabs
    readonly property var note: tabs.current
    readonly property bool draft: note.modified || note.syncState === "queued"
    readonly property string originalVersion: note.originalVersion
    objectName: "originalPreview"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 24)
    height: Math.min(610, parent.height - 24)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Original note")

    function refresh() {
        viewer.close();
        if (note.originalImages < 0 || !note.noteId) {
            close();
            return;
        }
        scroll.contentY = 0;
        preview.load(tabs.library, note.noteId, note.noteRevision);
    }

    onAboutToShow: refresh()
    onOpened: back.forceActiveFocus()
    onAboutToHide: viewer.close()
    onClosed: preview.clear()
    onNoteChanged: if (visible) close()
    onOriginalVersionChanged: if (visible) refresh()

    NotePreview { id: preview }
    NoteImageDialog {
        id: viewer
        preview: preview
    }

    contentItem: ColumnLayout {
        spacing: 12

        Flickable {
            id: scroll
            objectName: "previewScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: body.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ShellScrollBar {}

            function moveBy(step: real) {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + step));
            }

            Column {
                id: body
                width: scroll.width - 18
                spacing: 14

                Label {
                    objectName: "previewTitle"
                    visible: !!text
                    width: parent.width
                    text: preview.title
                    textFormat: Text.PlainText
                    font.pixelSize: 24
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "previewNotice"
                    visible: preview.busy || !preview.title || !preview.blocks.length
                    width: parent.width
                    text: preview.busy ? qsTr("Preparing preview…")
                        : !preview.title ? qsTr("This original can’t be previewed. Return to the text or use Save Original to keep the complete message.")
                        : qsTr("This note has no body.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }

                Repeater {
                    model: preview.blocks
                    delegate: Loader {
                        id: block
                        required property var modelData
                        width: body.width
                        sourceComponent: modelData.kind === "text" ? words
                            : modelData.kind === "image" ? picture : placeholder

                        Component {
                            id: words
                            TextEdit {
                                objectName: "previewText"
                                readOnly: true
                                selectByMouse: true
                                activeFocusOnTab: true
                                textFormat: TextEdit.RichText
                                text: block.modelData.html
                                color: ShellTheme.onSurface
                                selectedTextColor: ShellTheme.primaryForeground
                                selectionColor: ShellTheme.primary
                                font.pixelSize: 16
                                wrapMode: TextEdit.Wrap
                            }
                        }
                        Component {
                            id: picture
                            Item {
                                implicitHeight: enlarge.height
                                AbstractButton {
                                    id: enlarge
                                    objectName: "enlargeImage"
                                    width: Math.min(parent.width, Math.max(40, photo.implicitWidth))
                                    height: Math.max(40, photo.height)
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    Accessible.name: qsTr("Open embedded image")
                                    onClicked: viewer.showImage(block.modelData.imageKey)
                                    Keys.onReturnPressed: click()
                                    Keys.onEnterPressed: click()
                                    onActiveFocusChanged: {
                                        if (!activeFocus)
                                            return;
                                        const y = mapToItem(body, 0, 0).y;
                                        if (y < scroll.contentY || y + height > scroll.contentY + scroll.height)
                                            scroll.moveBy(y - scroll.contentY);
                                    }
                                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                                    NotePicture {
                                        id: photo
                                        objectName: "previewPicture"
                                        anchors.centerIn: parent
                                        picture: preview.thumbnail(block.modelData.imageKey)
                                        width: Math.min(parent.width, implicitWidth)
                                        height: width * implicitHeight / Math.max(implicitWidth, 1)
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        visible: enlarge.visualFocus || enlarge.hovered
                                        color: "transparent"
                                        border.color: ShellTheme.primary
                                        border.width: 2
                                        Label {
                                            visible: parent.width >= implicitWidth + 16 && parent.height >= implicitHeight + 16
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            anchors.margins: 8
                                            padding: 6
                                            text: qsTr("Enlarge")
                                            color: ShellTheme.onSurface
                                            background: Rectangle { color: ShellTheme.card; radius: ControlMetrics.fieldRadius }
                                        }
                                    }
                                }
                            }
                        }
                        Component {
                            id: placeholder
                            Label {
                                objectName: "previewPlaceholder"
                                color: ShellTheme.onSurfaceMuted
                                text: block.modelData.kind === "embedded" ? qsTr("Additional embedded images")
                                    : block.modelData.kind === "omitted"
                                    ? qsTr("Some attachments are only available in the saved original.")
                                    : qsTr("Image unavailable. Only supported embedded images are shown.")
                                wrapMode: Text.Wrap
                                font.italic: block.modelData.kind !== "embedded"
                            }
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        RowLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: dialog.draft ? qsTr("Read-only preview. Your draft is separate.")
                    : qsTr("Read-only preview. Edits keep the original intact.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
            ShellButton {
                id: back
                objectName: "backToText"
                highlighted: true
                text: dialog.draft ? qsTr("Back to Draft") : qsTr("Back to Text")
                onClicked: dialog.close()
                Keys.onUpPressed: scroll.moveBy(-36)
                Keys.onDownPressed: scroll.moveBy(36)
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                        scroll.moveBy((event.key === Qt.Key_PageUp ? -1 : 1) * scroll.height * 0.9);
                        event.accepted = true;
                    }
                }
            }
        }
    }
}
