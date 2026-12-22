pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Item {
    id: page
    required property var tabs
    required property var note
    required property int index
    required property var families
    required property int zoom
    readonly property var appearance: codeMode ? tabs.codeAppearance : tabs.regularAppearance
    readonly property int spacing: appearance.spacing
    required property var images
    property alias editor: field
    readonly property alias viewport: scroll.contentItem
    property bool markdown: false
    property bool codeMode: false
    property string choice: ""
    property string language: ""
    property int total: 1
    property int line: 1
    property string location: qsTr("Ln 1, Col 1")
    readonly property bool dark: !ShellTheme.isLight
    clip: true

    signal baselineReplaced()
    signal spellingRequested(point position)
    signal zoomRequested(int step)

    function focusEditor() { field.forceActiveFocus(); }

    function configure() {
        if (!field.loaded)
            return;
        language = tabs.setSyntax(field.textDocument, codeMode, note.fileUrl, choice, dark);
        updatePosition();
    }

    function updatePosition() {
        const point = tabs.cursorLocation(field.textDocument, field.cursorPosition);
        location = qsTr("Ln %1, Col %2").arg(point.y).arg(point.x);
        line = point.y;
        if (codeMode) {
            tabs.matchBrackets(field.textDocument, field.cursorPosition);
            Qt.callLater(gutter.refresh);
        }
    }

    function goTo(number: int): bool {
        const offset = tabs.lineStart(field.textDocument, number);
        if (offset < 0)
            return false;
        field.cursorPosition = offset;
        focusEditor();
        return true;
    }

    onSpacingChanged: {
        if (field.loaded) {
            field.loaded = false;
            tabs.setLineSpacing(field.textDocument, spacing);
            field.loaded = true;
            field.contentUpdated();
        }
    }
    onCodeModeChanged: configure()
    onChoiceChanged: if (codeMode) configure()
    onDarkChanged: if (codeMode) configure()
    onVisibleChanged: if (visible && codeMode) Qt.callLater(gutter.refresh)

    Connections {
        target: page.note
        function onFileUrlChanged() {
            if (page.codeMode && !page.choice)
                page.configure();
        }
        // Remote edits replace the baseline so Undo cannot restore a cleared pad.
        function onTextChanged() {
            if ((!page.note.pad && !page.note.noteId) || !field.loaded)
                return;
            const cursor = field.cursorPosition;
            // Clearing highlights may notify TextArea while it still contains
            // the old text. Suppress that echo along with the baseline change.
            field.loaded = false;
            page.baselineReplaced();
            field.text = page.note.text;
            field.cursorPosition = Math.min(cursor, field.length);
            field.loaded = true;
            field.contentUpdated();
        }
    }

    Timer {
        id: positionTimer
        interval: 35
        onTriggered: page.updatePosition()
    }

    FontMetrics {
        id: metrics
        font: field.font
    }

    // The gutter stays fixed during horizontal scrolling. Measure just the
    // visible logical lines in the editor, including wrapped and empty lines.
    Item {
        id: gutter
        objectName: "lineNumbers"
        visible: page.codeMode
        width: visible ? Math.ceil(metrics.advanceWidth("0") * Math.max(2, String(page.total).length)) + 28 : 0
        height: parent.height
        property int first: 1
        property var offsets: []

        function refresh() {
            if (!visible || !field.loaded || height <= 0)
                return;
            const top = field.mapFromItem(gutter, 0, 0).y;
            const at = Math.max(0, field.positionAt(field.leftPadding, Math.max(field.topPadding, top)));
            first = page.tabs.cursorLocation(field.textDocument, at).y;
            const positions = [];
            for (let i = first; i <= page.total; ++i) {
                const start = page.tabs.lineStart(field.textDocument, i);
                if (start < 0)
                    break;
                const rect = field.positionToRectangle(start);
                if (rect.y - top > height)
                    break;
                positions.push(rect.y - top);
            }
            offsets = positions;
        }

        onHeightChanged: if (visible) Qt.callLater(refresh)
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: ShellTheme.outline
            opacity: 0.6
        }
        Repeater {
            model: gutter.offsets.length
            Text {
                required property int index
                readonly property int number: gutter.first + index
                objectName: "lineNumber" + number
                y: gutter.offsets[index] ?? 0
                width: gutter.width - 13
                horizontalAlignment: Text.AlignRight
                text: number
                font: field.font
                color: page.line === number ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                opacity: page.line === number ? 1 : 0.7
                Accessible.ignored: true
            }
        }
    }

    Rectangle {
        objectName: "currentLine"
        visible: page.codeMode
        color: Qt.alpha(ShellTheme.primary, ShellTheme.isLight ? 0.10 : 0.09)
        width: parent.width
        y: field.cursorRectangle.y - ((scroll.contentItem as Flickable)?.contentY ?? 0)
        height: field.cursorRectangle.height
    }

    ScrollView {
        id: scroll
        objectName: "editorScroll"
        anchors.left: gutter.right
        anchors.right: parent.right
        height: parent.height
        clip: true
        onWidthChanged: if (page.codeMode) Qt.callLater(gutter.refresh)
        Connections {
            target: scroll.contentItem
            function onContentYChanged() { if (page.codeMode) Qt.callLater(gutter.refresh); }
        }
        TextArea {
            id: field
            objectName: "editor" + page.index
            readOnly: page.note.lockedNote
            property bool loaded: false
            textFormat: TextEdit.PlainText
            wrapMode: page.appearance.wrap ? TextEdit.Wrap : TextEdit.NoWrap
            selectByMouse: true
            persistentSelection: true
            color: ShellTheme.onSurface
            selectedTextColor: ShellTheme.primaryForeground
            selectionColor: ShellTheme.primary
            placeholderText: qsTr("Start typing…")
            placeholderTextColor: ShellTheme.onSurfaceMuted
            font.family: page.appearance.family && page.families.includes(page.appearance.family)
                ? page.appearance.family : page.codeMode ? "monospace" : ShellTheme.fontFamily
            font.pixelSize: Math.round(page.appearance.size * page.zoom / 100)
            topPadding: page.height < 132 ? 6 : 22
            bottomPadding: page.height < 132 ? 6 : 24
            leftPadding: page.codeMode ? 14 : page.width > 600 ? 30 : 16
            rightPadding: leftPadding
            background: null
            Accessible.name: page.note.title
            // A long line may have widened the flickable while wrapping was
            // off. Reflow against the viewport, not that previous line width.
            Binding on width {
                when: field.wrapMode !== TextEdit.NoWrap
                value: scroll.availableWidth
            }
            Binding on tabStopDistance {
                when: page.codeMode
                value: metrics.advanceWidth(" ") * page.tabs.tabWidth
            }
            Component.onCompleted: {
                text = page.note.text;
                page.tabs.setLineSpacing(textDocument, page.spacing);
                cursorPosition = 0;
                loaded = true;
                contentUpdated();
            }
            function contentUpdated() {
                page.total = page.tabs.lineCount(textDocument);
                positionTimer.restart();
                if (page.codeMode)
                    Qt.callLater(gutter.refresh);
            }
            onTextChanged: {
                if (loaded) {
                    loaded = false;
                    page.tabs.updateText(page.index, textDocument);
                    loaded = true;
                    contentUpdated();
                }
            }
            onCursorPositionChanged: positionTimer.restart()
            onContentHeightChanged: if (page.codeMode) Qt.callLater(gutter.refresh)
            onWrapModeChanged: if (loaded && page.codeMode) Qt.callLater(gutter.refresh)
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                target: null
                property real remainder: 0
                onActiveChanged: if (!active) remainder = 0
                onWheel: event => {
                    const delta = event.angleDelta.y || event.pixelDelta.y * 2;
                    if (!delta)
                        return;
                    remainder += delta;
                    const steps = Math.trunc(remainder / 120);
                    if (steps) {
                        page.zoomRequested(steps);
                        remainder -= steps * 120;
                    }
                    event.accepted = true;
                }
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onPressed: mouse => {
                    let pos = field.positionAt(mouse.x, mouse.y);
                    const rect = field.positionToRectangle(pos);
                    // positionAt returns the nearest caret, which can be just past
                    // the word when the click lands on its last letter.
                    if (pos > 0) {
                        const previous = field.positionToRectangle(pos - 1);
                        if (previous.y === rect.y && ((previous.x <= mouse.x && mouse.x < rect.x)
                                || (previous.x >= mouse.x && mouse.x > rect.x)))
                            --pos;
                    }
                    if (field.inputMethodComposing || mouse.y < rect.y || mouse.y > rect.y + rect.height
                            || mouse.x < field.leftPadding || !page.tabs.spelling.inspect(pos)) {
                        mouse.accepted = false;
                        return;
                    }
                    page.spellingRequested(Qt.point(mouse.x, rect.y + rect.height + 2));
                }
            }
            Keys.onPressed: event => {
                if (!inputMethodComposing && (event.key === Qt.Key_Menu ||
                       (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier))) {
                    if (page.tabs.spelling.inspect(cursorPosition) || (cursorPosition > 0 && page.tabs.spelling.inspect(cursorPosition - 1))) {
                        event.accepted = true;
                        page.spellingRequested(Qt.point(cursorRectangle.x, cursorRectangle.y + cursorRectangle.height));
                    }
                    return;
                }
                if (!readOnly && activeFocus && !inputMethodComposing && event.matches(StandardKey.Paste)
                        && page.images.available && page.images.paste()) {
                    event.accepted = true;
                    return;
                }
                if (readOnly || !page.codeMode || inputMethodComposing || event.modifiers & (Qt.AltModifier | Qt.ControlModifier | Qt.MetaModifier))
                    return;
                let key = event.key;
                if (key === Qt.Key_Tab && event.modifiers & Qt.ShiftModifier)
                    key = Qt.Key_Backtab;
                if (key !== Qt.Key_Tab && key !== Qt.Key_Backtab
                        && !(page.tabs.autoIndent && (key === Qt.Key_Return || key === Qt.Key_Enter)))
                    return;
                event.accepted = true;
                const anchor = cursorPosition === selectionStart ? selectionEnd : selectionStart;
                const result = page.tabs.indent(textDocument, anchor, cursorPosition, key, page.language === "Python");
                select(result.x, result.y);
            }
        }
    }
}
