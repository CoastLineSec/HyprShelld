pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

// Paint outside the text document so markers never affect undo, autosave or MIME.
Item {
    id: root

    required property var editor
    required property var issues
    signal requested(var issue)
    parent: editor
    anchors.fill: parent
    clip: true
    z: 1

    function segments(fieldWidth, fieldHeight, font, caret) {
        if (!fieldWidth || !fieldHeight)
            return [];
        const lines = [];
        for (const issue of issues) {
            let first = editor.positionToRectangle(issue.start);
            const end = issue.start + issue.length;
            const last = caret && end === editor.cursorPosition
                ? Qt.rect(caret.x - editor.leftPadding, caret.y - editor.topPadding, caret.width, caret.height)
                : editor.positionToRectangle(end);
            if (last.y !== first.y) {
                // A word can wrap inside a narrow editor. Use the last glyph on
                // each line instead of spanning the space between the margins.
                for (let i = issue.start + 1; i <= end; ++i) {
                    const next = editor.positionToRectangle(i);
                    if (next.y !== first.y) {
                        const prior = editor.positionToRectangle(i - 1);
                        const direction = prior.x < first.x ? -1 : 1;
                        lines.push({issue, first, x: prior.x + direction * font.pixelSize * 0.5});
                        first = next;
                    }
                }
            }
            if (last.x !== first.x)
                lines.push({issue, first, x: last.x});
        }
        return lines;
    }

    Repeater {
        // A single-line editor scrolls its text horizontally as the caret moves.
        model: root.segments(root.width, root.height, root.editor.font,
            root.editor instanceof TextInput ? root.editor.cursorRectangle : null)

        delegate: MouseArea {
            id: mark
            required property var modelData
            x: Math.min(modelData.first.x, modelData.x)
            y: modelData.first.y
            width: Math.abs(modelData.x - modelData.first.x)
            height: modelData.first.height
            acceptedButtons: Qt.RightButton
            onClicked: root.requested(modelData.issue)

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1.5
                radius: 1
                color: ShellTheme.error
            }
        }
    }
}
