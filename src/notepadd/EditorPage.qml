pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

ScrollView {
    id: page
    required property var tabs
    required property var note
    required property int index
    required property bool wrap
    property alias editor: field
    property string location: qsTr("Ln 1, Col 1")
    clip: true

    function focusEditor() { field.forceActiveFocus(); }

    Timer {
        id: positionTimer
        interval: 45
        onTriggered: {
            const point = page.tabs.cursorLocation(field.textDocument, field.cursorPosition);
            page.location = qsTr("Ln %1, Col %2").arg(point.y).arg(point.x);
        }
    }

    TextArea {
        id: field
        objectName: "editor" + page.index
        property bool loaded: false
        textFormat: TextEdit.PlainText
        wrapMode: page.wrap ? TextEdit.Wrap : TextEdit.NoWrap
        selectByMouse: true
        persistentSelection: true
        color: ShellTheme.onSurface
        selectedTextColor: ShellTheme.primaryForeground
        selectionColor: ShellTheme.primary
        placeholderText: qsTr("Start typing…")
        placeholderTextColor: ShellTheme.onSurfaceMuted
        font.family: "monospace"
        font.pixelSize: 16
        topPadding: 22
        bottomPadding: 24
        leftPadding: page.width > 600 ? 30 : 16
        rightPadding: leftPadding
        background: null
        Accessible.name: page.note.title
        Component.onCompleted: {
            text = page.note.text;
            cursorPosition = 0;
            loaded = true;
        }
        onTextChanged: {
            if (loaded) {
                page.tabs.updateText(page.index, textDocument);
                positionTimer.restart();
            }
        }
        onCursorPositionChanged: positionTimer.restart()
    }
}
