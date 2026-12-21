pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

ListView {
    id: gallery
    required property LocalNoteImages images
    required property bool compact
    readonly property string noteId: images.tabs.current.noteId
    readonly property int tileWidth: compact ? 84 : 117
    signal openRequested(string key, bool keyboard)
    signal removalRequested(string key)

    objectName: "localImageList"
    clip: true
    orientation: ListView.Horizontal
    boundsBehavior: Flickable.StopAtBounds
    model: images.preview.blocks
    spacing: 6
    keyNavigationEnabled: false
    // Keep the grabbed delegate alive during edge scrolling (at most 16 pictures).
    cacheBuffer: count * (tileWidth + spacing)
    ScrollBar.horizontal: ShellScrollBar {}
    Accessible.name: qsTr("Images saved in this note")

    property string lastNote
    property int lastCount: 0
    onCountChanged: {
        cancelMove();
        if (!count)
            return;
        if (lastNote === noteId && count > lastCount)
            Qt.callLater(gallery.positionViewAtEnd);
        lastNote = noteId;
        lastCount = count;
    }

    function focusAt(index: int) {
        if (!visible || index < 0 || index >= count)
            return;
        currentIndex = index;
        positionViewAtIndex(index, ListView.Contain);
        currentItem?.focusImage();
    }

    function movePicture(note: string, key: string, to: int) {
        if (note === noteId && images.moveImage(note, key, to))
            Qt.callLater(gallery.focusAt, to);
    }

    property string draggedKey
    property int sourceIndex: -1
    property int destination: -1
    property point pointer
    readonly property bool inside: pointer.x >= 0 && pointer.x <= width && pointer.y >= 0 && pointer.y <= height
    readonly property bool reverse: effectiveLayoutDirection === Qt.RightToLeft

    function cancelMove() {
        draggedKey = "";
        sourceIndex = destination = -1;
    }

    function locate(scenePoint) {
        pointer = mapFromItem(null, scenePoint.x, scenePoint.y);
        if (!inside) {
            destination = -1;
            return;
        }
        // Include the gap between adjacent tiles in their drop targets.
        const x = pointer.x + contentX;
        const y = contentY + height / 2;
        const hit = indexAt(x, y);
        destination = hit >= 0 ? hit : indexAt(x + (reverse ? -spacing : spacing), y);
        if (destination < 0)
            destination = count - 1;
    }

    onNoteIdChanged: cancelMove()
    onVisibleChanged: if (!visible) cancelMove()
    Shortcut { sequence: "Escape"; enabled: !!gallery.draggedKey; onActivated: gallery.cancelMove() }

    Timer {
        interval: 25
        repeat: true
        running: !!gallery.draggedKey && gallery.inside && gallery.contentWidth > gallery.width
            && (gallery.pointer.x < 24 || gallery.pointer.x > gallery.width - 24)
        onTriggered: {
            const point = gallery.mapToItem(null, gallery.pointer.x, gallery.pointer.y);
            const left = gallery.originX;
            const right = left + gallery.contentWidth - gallery.width;
            gallery.contentX = Math.max(left, Math.min(right, gallery.contentX + (gallery.pointer.x < 24 ? -9 : 9)));
            gallery.locate(point);
        }
    }

    delegate: Item {
        id: tile
        required property int index
        required property var modelData
        readonly property string key: modelData.imageKey
        readonly property bool valid: modelData.kind === "image"
        readonly property bool target: gallery.destination === index && gallery.sourceIndex !== index
        width: gallery.tileWidth
        height: gallery.height - 6
        opacity: gallery.draggedKey === key ? 0.35 : 1

        function focusImage() {
            if (open.enabled)
                open.forceActiveFocus(Qt.TabFocusReason);
            else
                remove.forceActiveFocus(Qt.TabFocusReason);
        }

        function navigate(event) {
            const delta = gallery.reverse ? -1 : 1;
            let to = index;
            if (event.key === Qt.Key_Left)
                to -= delta;
            else if (event.key === Qt.Key_Right)
                to += delta;
            else if (event.key === Qt.Key_Home)
                to = 0;
            else if (event.key === Qt.Key_End)
                to = gallery.count - 1;
            else
                return;
            event.accepted = true;
            if (gallery.draggedKey || to === index || to < 0 || to >= gallery.count)
                return;
            if (event.modifiers & Qt.ControlModifier)
                Qt.callLater(gallery.movePicture, gallery.noteId, key, to);
            else
                gallery.focusAt(to);
        }

        AbstractButton {
            id: open
            objectName: "localImage" + tile.index
            anchors.fill: parent
            enabled: tile.valid && !gallery.images.busy
            Accessible.name: qsTr("Open image %1").arg(tile.index + 1)
            Accessible.description: tile.modelData.caption || qsTr("Drag or use Ctrl and the arrow keys to reorder")
            onActiveFocusChanged: if (activeFocus) gallery.positionViewAtIndex(tile.index, ListView.Contain)
            onClicked: gallery.openRequested(tile.key, false)
            Keys.onPressed: event => tile.navigate(event)
            Keys.onReturnPressed: gallery.openRequested(tile.key, true)
            Keys.onEnterPressed: gallery.openRequested(tile.key, true)
            Keys.onDeletePressed: gallery.removalRequested(tile.key)
            HoverHandler { cursorShape: gallery.draggedKey ? Qt.ClosedHandCursor : Qt.PointingHandCursor }
            background: Rectangle {
                color: ShellTheme.canvas
                border.color: open.visualFocus || open.hovered || tile.target ? ShellTheme.primary : ShellTheme.outline
                border.width: open.visualFocus || tile.target ? 2 : 1
                radius: ControlMetrics.fieldRadius
            }
            NotePicture {
                objectName: "noteThumbnail" + tile.index
                anchors.centerIn: parent
                readonly property real reserved: caption.visible ? caption.implicitHeight : 0
                anchors.verticalCenterOffset: -reserved / 2
                visible: tile.valid
                picture: gallery.images.preview.thumbnail(tile.key)
                width: Math.max(0, Math.min(parent.width - 8, (parent.height - 8 - reserved) * implicitWidth / Math.max(implicitHeight, 1)))
                height: width * implicitHeight / Math.max(implicitWidth, 1)
            }
            Label {
                id: caption
                objectName: "imageCaption" + tile.index
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 3
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 10
                visible: !gallery.compact && !!text
                text: tile.modelData.caption
                textFormat: Text.PlainText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                font.pixelSize: 12
            }
            Label {
                visible: !tile.valid
                anchors.centerIn: parent
                color: ShellTheme.onSurfaceMuted
                text: qsTr("Unavailable")
                font.pixelSize: 11
            }
            DragHandler {
                enabled: gallery.count > 1
                acceptedButtons: Qt.LeftButton
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                target: null
                onGrabChanged: (transition, point) => {
                    if (transition === PointerDevice.GrabExclusive) {
                        gallery.cancelFlick();
                        gallery.draggedKey = tile.key;
                        gallery.sourceIndex = tile.index;
                        gallery.locate(point.scenePosition);
                    } else if (transition === PointerDevice.UngrabExclusive || transition === PointerDevice.CancelGrabExclusive) {
                        if (gallery.draggedKey !== tile.key)
                            return;
                        gallery.locate(point.scenePosition);
                        if (transition === PointerDevice.UngrabExclusive && gallery.destination >= 0 && gallery.destination !== tile.index)
                            Qt.callLater(gallery.movePicture, gallery.noteId, tile.key, gallery.destination);
                        gallery.cancelMove();
                    }
                }
                onActiveTranslationChanged: if (gallery.draggedKey === tile.key) gallery.locate(centroid.scenePosition)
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
            enabled: !gallery.images.busy
            text: "×"
            font.pixelSize: 18
            Accessible.name: qsTr("Remove image %1").arg(tile.index + 1)
            onActiveFocusChanged: if (activeFocus) gallery.positionViewAtIndex(tile.index, ListView.Contain)
            onClicked: gallery.removalRequested(tile.key)
            Keys.onPressed: event => tile.navigate(event)
            background: Rectangle {
                radius: width / 2
                color: ShellTheme.card
                border.color: remove.visualFocus || remove.hovered ? ShellTheme.primary : ShellTheme.outline
            }
        }

        Rectangle {
            visible: tile.target
            x: (tile.index > gallery.sourceIndex) !== gallery.reverse ? parent.width - 3 : 0
            width: 3
            radius: 2
            height: parent.height
            color: ShellTheme.primary
        }
    }

    Rectangle {
        parent: gallery
        visible: !!gallery.draggedKey && gallery.inside
        x: gallery.pointer.x - width / 2
        y: 3
        z: 5
        width: gallery.tileWidth * 0.8
        height: gallery.height - 10
        radius: ControlMetrics.fieldRadius
        color: ShellTheme.card
        border.color: ShellTheme.primary
        opacity: 0.88
        NotePicture {
            anchors.centerIn: parent
            picture: gallery.images.preview.thumbnail(gallery.draggedKey)
            width: Math.max(0, Math.min(parent.width - 6, (parent.height - 6) * implicitWidth / Math.max(implicitHeight, 1)))
            height: width * implicitHeight / Math.max(implicitWidth, 1)
        }
    }
}
