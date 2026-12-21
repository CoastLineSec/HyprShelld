pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

ShellAppDialog {
    id: viewer
    required property NotePreview preview
    property LocalNoteImages localImages: null
    readonly property bool browsing: visible && !saveDialog.visible && !editingCaption
    readonly property bool ready: browsing && !preview.imageLoading && photo.implicitWidth > 0
    readonly property var pictures: {
        const seen = new Set();
        return preview.blocks.filter(block => {
            if (block.kind !== "image" || seen.has(block.imageKey))
                return false;
            seen.add(block.imageKey);
            return true;
        });
    }
    readonly property int currentIndex: pictures.findIndex(block => block.imageKey === preview.imageKey)
    readonly property string caption: pictures[currentIndex]?.caption ?? ""
    property bool editingCaption: false
    readonly property bool compact: availableWidth < 570
    property string failure
    property string notice
    readonly property string metadataHint: qsTr("Copied and saved images may include location data.")

    objectName: "noteImageViewer"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent.width - 24
    height: parent.height - 24
    title: qsTr("Embedded image")
    header: null
    modal: true
    focus: true
    closePolicy: saveDialog.visible || editingCaption ? Popup.NoAutoClose : Popup.CloseOnEscape

    function showImage(key: string) {
        if (!preview.openImage(key))
            return;
        failure = "";
        notice = "";
        pan.fit();
        if (!visible)
            open();
        else
            pan.forceActiveFocus();
    }

    function step(delta: int) {
        const index = currentIndex + delta;
        if (browsing && currentIndex >= 0 && index >= 0 && index < pictures.length)
            showImage(pictures[index].imageKey);
    }

    function editCaption() {
        failure = notice = "";
        field.text = caption;
        editingCaption = true;
        field.forceActiveFocus();
        field.selectAll();
    }

    function finishCaption(commit: bool) {
        if (commit && !localImages.setCaption(localImages.tabs.current.noteId, preview.imageKey, field.text)) {
            failure = localImages.error;
            field.forceActiveFocus();
            return;
        }
        failure = "";
        editingCaption = false;
        field.clear();
        pan.forceActiveFocus();
    }

    function copy() {
        failure = preview.copyImage(preview.imageKey);
        notice = failure ? "" : qsTr("Image copied");
    }

    function save() {
        failure = "";
        notice = "";
        saveDialog.key = preview.imageKey;
        saveDialog.selectedFile = "";
        saveDialog.open();
    }

    onOpened: pan.forceActiveFocus()
    onAboutToHide: {
        editingCaption = false;
        field.clear();
        if (saveDialog.visible)
            saveDialog.close();
    }
    onClosed: preview.closeImage()

    FileDialog {
        id: saveDialog
        objectName: "saveNoteImageDialog"
        property string key
        title: qsTr("Save Original Image")
        fileMode: FileDialog.SaveFile
        defaultSuffix: viewer.preview.imageSuffix
        options: FileDialog.DontConfirmOverwrite
        nameFilters: defaultSuffix === "jpg" ? [qsTr("JPEG image (*.jpg *.jpeg)")]
            : defaultSuffix === "webp" ? [qsTr("WebP image (*.webp)")] : [qsTr("PNG image (*.png)")]
        onAccepted: {
            viewer.failure = viewer.preview.saveImage(key, selectedFile);
            viewer.notice = viewer.failure ? "" : qsTr("Original image saved");
            pan.forceActiveFocus();
        }
        onRejected: pan.forceActiveFocus()
    }

    Shortcut { enabled: viewer.ready; sequences: [StandardKey.Copy]; onActivated: viewer.copy() }
    Shortcut { enabled: viewer.ready; sequences: [StandardKey.Save]; onActivated: viewer.save() }
    Shortcut { enabled: viewer.ready; sequences: ["Ctrl++", "Ctrl+=", "+", "="]; onActivated: pan.zoom(1.25) }
    Shortcut { enabled: viewer.ready; sequences: ["Ctrl+-", "-"]; onActivated: pan.zoom(0.8) }
    Shortcut { enabled: viewer.ready; sequences: ["Ctrl+0", "0"]; onActivated: pan.fit() }
    Shortcut { enabled: viewer.ready; sequences: ["Ctrl+1", "1"]; onActivated: pan.zoomTo(1) }
    Shortcut { enabled: viewer.ready && !!viewer.localImages; sequence: "F2"; onActivated: viewer.editCaption() }
    Shortcut { enabled: viewer.editingCaption; sequence: "Escape"; onActivated: viewer.finishCaption(false) }
    Shortcut { enabled: viewer.browsing; sequence: "PgUp"; onActivated: viewer.step(-1) }
    Shortcut { enabled: viewer.browsing; sequence: "PgDown"; onActivated: viewer.step(1) }

    component ActionButton: ShellButton {
        Layout.preferredWidth: viewer.compact ? Math.max(60, implicitContentWidth + leftPadding + rightPadding) : implicitWidth
    }

    contentItem: ColumnLayout {
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                objectName: "imageDimensions"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: !photo.implicitWidth ? viewer.title : qsTr("%1  ·  %2 × %3")
                    .arg(viewer.preview.imageSuffix.toUpperCase()).arg(photo.implicitWidth).arg(photo.implicitHeight)
                font.weight: Font.DemiBold
                font.pixelSize: viewer.compact ? 13 : 16
                color: ShellTheme.onSurface
                elide: Text.ElideRight
            }
            ActionButton {
                objectName: "copyNoteImage"
                text: viewer.compact ? qsTr("Copy") : qsTr("Copy Image")
                Accessible.name: qsTr("Copy full-resolution image (Ctrl+C)")
                enabled: viewer.ready
                onClicked: viewer.copy()
            }
            ActionButton {
                objectName: "saveNoteImage"
                text: viewer.compact ? qsTr("Save…") : qsTr("Save Image…")
                Accessible.name: qsTr("Save original image (Ctrl+S)")
                enabled: viewer.ready
                onClicked: viewer.save()
            }
            ActionButton {
                objectName: "closeNoteImage"
                text: qsTr("Done")
                highlighted: true
                enabled: viewer.browsing
                onClicked: viewer.close()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: ShellTheme.canvas
            radius: ControlMetrics.fieldRadius
            clip: true

            NotePicture {
                id: photo
                objectName: "fullNoteImage"
                anchors.fill: parent
                picture: viewer.preview.fullImage
                target: Qt.rect((pan.contentWidth - pan.imageWidth) / 2 - pan.contentX,
                                (pan.contentHeight - pan.imageHeight) / 2 - pan.contentY,
                                pan.imageWidth, pan.imageHeight)
                Accessible.role: Accessible.Graphic
                Accessible.name: viewer.caption || qsTr("Full-resolution image")
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - 16
                visible: !photo.implicitWidth
                text: viewer.preview.imageLoading ? qsTr("Loading image…")
                    : qsTr("This image couldn’t be opened. You can still save the original note.")
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }

            Flickable {
                id: pan
                objectName: "imagePan"
                anchors.fill: parent
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                readonly property real fitScale: photo.implicitWidth > 0 && width > 0 && height > 0
                    ? Math.min(width / photo.implicitWidth, height / photo.implicitHeight, 8) : 1
                readonly property real minimum: Math.min(fitScale, 0.1)
                property real manual: 0
                readonly property real factor: manual || fitScale
                readonly property real imageWidth: photo.implicitWidth * factor
                readonly property real imageHeight: photo.implicitHeight * factor
                contentWidth: Math.max(width, imageWidth)
                contentHeight: Math.max(height, imageHeight)
                ScrollBar.horizontal: ShellScrollBar {}
                ScrollBar.vertical: ShellScrollBar {}

                function moveTo(px: real, py: real) {
                    cancelFlick();
                    contentX = Math.max(0, Math.min(contentWidth - width, px));
                    contentY = Math.max(0, Math.min(contentHeight - height, py));
                }

                function fit() {
                    manual = 0;
                    moveTo(0, 0);
                }

                function zoomTo(value, px = width / 2, py = height / 2) {
                    if (!viewer.ready)
                        return;
                    const x = (px - photo.target.x) / factor;
                    const y = (py - photo.target.y) / factor;
                    manual = Math.min(8, Math.max(minimum, value));
                    moveTo(x * factor - px, y * factor - py);
                }

                function zoom(multiplier: real) { zoomTo(factor * multiplier); }

                Keys.onLeftPressed: if (manual) moveTo(contentX - 60, contentY); else viewer.step(-1)
                Keys.onRightPressed: if (manual) moveTo(contentX + 60, contentY); else viewer.step(1)
                Keys.onUpPressed: moveTo(contentX, contentY - 60)
                Keys.onDownPressed: moveTo(contentX, contentY + 60)

                MouseArea {
                    width: pan.contentWidth
                    height: pan.contentHeight
                    cursorShape: pan.dragging ? Qt.ClosedHandCursor
                        : pan.imageWidth > pan.width || pan.imageHeight > pan.height ? Qt.OpenHandCursor : Qt.ArrowCursor
                    onPressed: pan.forceActiveFocus()
                    onDoubleClicked: mouse => {
                        if (pan.manual)
                            pan.fit();
                        else
                            pan.zoomTo(1, mouse.x - pan.contentX, mouse.y - pan.contentY);
                    }
                    onWheel: wheel => {
                        const delta = wheel.angleDelta.y || wheel.pixelDelta.y;
                        if (delta && viewer.ready) {
                            pan.zoomTo(pan.factor * Math.pow(1.25, delta / 120),
                                       wheel.x - pan.contentX, wheel.y - pan.contentY);
                            wheel.accepted = true;
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: !viewer.editingCaption && (viewer.pictures.length > 1 || !!viewer.localImages)
            Layout.fillWidth: true
            spacing: 5
            ShellToolButton {
                objectName: "previousNoteImage"
                visible: viewer.pictures.length > 1
                text: "‹"
                font.pixelSize: 22
                enabled: viewer.browsing && viewer.currentIndex > 0
                Accessible.name: qsTr("Previous image (Page Up)")
                onClicked: viewer.step(-1)
            }
            Label {
                objectName: "imagePosition"
                visible: viewer.pictures.length > 1
                text: qsTr("%1 of %2").arg(viewer.currentIndex + 1).arg(viewer.pictures.length)
                color: ShellTheme.onSurfaceMuted
            }
            ShellToolButton {
                objectName: "nextNoteImage"
                visible: viewer.pictures.length > 1
                text: "›"
                font.pixelSize: 22
                enabled: viewer.browsing && viewer.currentIndex + 1 < viewer.pictures.length
                Accessible.name: qsTr("Next image (Page Down)")
                onClicked: viewer.step(1)
            }
            Label {
                objectName: "viewCaption"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: viewer.caption
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                elide: Text.ElideRight
                wrapMode: Text.Wrap
                maximumLineCount: viewer.compact ? 1 : 2
            }
            ActionButton {
                objectName: "editImageCaption"
                visible: !!viewer.localImages
                text: viewer.compact ? qsTr("Caption") : viewer.caption ? qsTr("Edit Caption") : qsTr("Add Caption")
                enabled: viewer.ready
                Accessible.name: qsTr("Edit image caption (F2)")
                onClicked: viewer.editCaption()
            }
        }
        RowLayout {
            visible: viewer.editingCaption
            Layout.fillWidth: true
            ShellTextField {
                id: field
                objectName: "captionInput"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                placeholderText: qsTr("Add a caption")
                Accessible.name: qsTr("Local image caption")
                maximumLength: 240
                onAccepted: viewer.finishCaption(true)
            }
            ActionButton {
                objectName: "cancelCaption"
                text: qsTr("Cancel")
                onClicked: viewer.finishCaption(false)
            }
            ActionButton {
                objectName: "saveCaption"
                text: qsTr("Save")
                highlighted: true
                onClicked: viewer.finishCaption(true)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                visible: !viewer.compact
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: viewer.notice || viewer.metadataHint
                color: viewer.notice ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
            Item { visible: viewer.compact; Layout.fillWidth: true }
            ShellToolButton {
                objectName: "imageZoomOut"
                text: "−"
                font.pixelSize: 21
                enabled: viewer.ready && pan.factor > pan.minimum
                Accessible.name: qsTr("Zoom out")
                onClicked: pan.zoom(0.8)
            }
            Label {
                objectName: "imageZoomValue"
                Layout.preferredWidth: 54
                text: qsTr("%1%").arg(Math.round(pan.factor * 100))
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
            }
            ShellToolButton {
                objectName: "imageZoomIn"
                text: "+"
                font.pixelSize: 21
                enabled: viewer.ready && pan.factor < 8
                Accessible.name: qsTr("Zoom in")
                onClicked: pan.zoom(1.25)
            }
            ShellButton {
                objectName: "imageFit"
                text: qsTr("Fit")
                enabled: viewer.ready
                highlighted: !pan.manual
                onClicked: pan.fit()
            }
            ShellButton {
                objectName: "imageActual"
                text: "100%"
                enabled: viewer.ready
                highlighted: pan.manual === 1
                onClicked: pan.zoomTo(1)
            }
            Item { visible: viewer.compact; Layout.fillWidth: true }
        }
        Label {
            objectName: "imageStatus"
            visible: !!viewer.failure || viewer.compact
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: viewer.failure || viewer.notice || viewer.metadataHint
            wrapMode: Text.Wrap
            color: viewer.failure ? ShellTheme.error : ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
    }
}
