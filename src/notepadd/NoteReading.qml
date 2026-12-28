pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

Flickable {
    id: reader
    required property var tabs
    required property var editor
    required property var metadata
    required property var images
    required property real zoom
    readonly property var note: tabs.current
    onNoteChanged: {
        contentY = originY;
        error = "";
    }
    readonly property bool dialogOpen: linkDialog.visible
    readonly property color accent: ShellTheme.appAccent("Notepadd")
    readonly property color marker: ShellTheme.standardAccent ? "#ffc325" : accent
    readonly property string family: tabs.regularAppearance.family || ShellTheme.fontFamily
    readonly property int textSize: Math.round(tabs.regularAppearance.size * zoom / 100)
    property string error: ""
    signal edit()
    signal enlarge(string key)
    signal zoomRequested(int step)

    objectName: "noteReading"
    contentWidth: width
    contentHeight: body.implicitHeight + 60
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    activeFocusOnTab: true
    ScrollBar.vertical: ShellScrollBar {
        opacity: active || engaged || ControlMetrics.highContrast ? 1 : 0
    }
    Keys.onEscapePressed: edit()
    Keys.onReturnPressed: edit()
    Keys.onDownPressed: contentY = Math.min(Math.max(0, contentHeight - height), contentY + 36)
    Keys.onUpPressed: contentY = Math.max(0, contentY - 36)
    WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            reader.zoomRequested(event.angleDelta.y > 0 ? 1 : -1);
            event.accepted = true;
        }
    }

    MarkdownLinkDialog {
        id: linkDialog
        onClosed: reader.forceActiveFocus()
        onFailed: reason => reader.error = reason
    }

    Column {
        id: body
        y: 27
        width: Math.max(1, Math.min(760, reader.width - (reader.width < 470 ? 42 : 86)))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 7
        Label {
            visible: !!reader.metadata.updated
            text: visible ? Qt.formatDate(new Date(reader.metadata.updated), qsTr("dddd, MMMM d")) : ""
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 13
        }
        Label {
            width: parent.width
            text: reader.note.title
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.family: reader.family
            font.pixelSize: Math.round(30 * reader.zoom / 100)
            font.weight: Font.Bold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
            TapHandler { onTapped: reader.edit() }
        }
        Label {
            visible: !!text
            width: parent.width
            text: reader.error
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }

        Repeater {
            model: reader.note.text ? reader.tabs.readingPreview(!ShellTheme.isLight) : []
            delegate: RowLayout {
                id: block
                required property int index
                required property var modelData
                readonly property bool task: modelData.task !== undefined
                readonly property bool location: modelData.html.startsWith("<p>📍")
                readonly property bool done: task && modelData.checked
                width: body.width
                spacing: 10
                ShellGlyph {
                    visible: block.location
                    name: "map-pin"
                    size: 16
                    color: reader.accent
                }
                AbstractButton {
                    id: check
                    objectName: "readingTask" + block.index
                    visible: block.task
                    Layout.preferredWidth: 17
                    Layout.preferredHeight: 17
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: paragraph.getText(0, paragraph.length)
                    Accessible.checked: block.done
                    onClicked: {
                        const position = block.modelData.task;
                        const mark = reader.note.text[position];
                        if (block.done ? mark === "x" || mark === "X" : mark === " ")
                            reader.tabs.replaceNoteRange(reader.editor.textDocument, position, position + 1, block.done ? " " : "x");
                    }
                    background: Rectangle {
                        radius: 5
                        color: block.done ? reader.marker : "transparent"
                        border.color: check.visualFocus ? ShellTheme.primary : block.done ? reader.marker : ShellTheme.onSurfaceMuted
                        border.width: check.visualFocus ? 2 : 1
                        ShellGlyph {
                            visible: block.done
                            name: "check"
                            size: 13
                            color: ShellTheme.standardAccent ? "#352200" : ShellTheme.primaryForeground
                            anchors.centerIn: parent
                        }
                    }
                }
                TextEdit {
                    id: paragraph
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.topMargin: block.task || block.location ? 2 : 13
                    Layout.bottomMargin: block.task || block.location ? 2 : 5
                    text: block.location ? block.modelData.html.replace(/^<p>📍\s*/, "<p>") : block.modelData.html
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.RichText
                    wrapMode: TextEdit.Wrap
                    font.family: reader.family
                    font.pixelSize: block.modelData.html.startsWith("<h2>") ? Math.round(reader.textSize * 0.85) : reader.textSize
                    font.strikeout: block.done
                    color: block.done ? ShellTheme.onSurfaceMuted : block.location ? reader.accent : ShellTheme.onSurface
                    selectionColor: ShellTheme.primary
                    selectedTextColor: ShellTheme.primaryForeground
                    onLinkActivated: link => {
                        if (/^https?:\/\//i.test(link)) {
                            linkDialog.destination = link;
                            linkDialog.open();
                        }
                    }
                    TapHandler { onDoubleTapped: reader.edit() }
                }
            }
        }

        Repeater {
            model: reader.images.preview.blocks
            delegate: AbstractButton {
                id: picture
                required property var modelData
                readonly property string key: modelData.imageKey ?? ""
                visible: !!key && photo.implicitWidth > 0
                width: body.width
                height: Math.min(110, width * photo.implicitHeight / Math.max(1, photo.implicitWidth))
                Accessible.name: qsTr("Enlarge image")
                onClicked: reader.enlarge(key)
                NotePicture {
                    id: photo
                    anchors.fill: parent
                    picture: reader.images.preview.thumbnail(picture.key)
                    readonly property real scaledHeight: width * implicitHeight / Math.max(1, implicitWidth)
                    target: Qt.rect(0, (height - scaledHeight) / 2, width, scaledHeight)
                }
            }
        }
    }
}
