pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

GridLayout {
    id: bar
    required property var finder
    required property var editor
    property bool opened: false
    property bool opening: false
    readonly property color tint: Qt.alpha(ShellTheme.primary, 0.30)
    readonly property bool writable: !!editor && !editor.readOnly
    readonly property bool canReplace: writable && !finder.busy && finder.count > 0
    visible: opened
    columns: width >= 820 ? 2 : 1
    rowSpacing: 4
    columnSpacing: 8

    function present(withReplace) {
        if (!editor)
            return;
        if (!opened || (!finder.current && editor.selectionStart !== editor.selectionEnd && editor.activeFocus)) {
            const left = editor.selectionStart;
            const right = editor.selectionEnd;
            if (!finder.open(editor.textDocument, left, right, tint))
                return;
            opening = true;
            const selected = right > left && right - left <= 256 ? editor.selectedText : "";
            scope.checked = right > left && (!selected || selected.includes("\n"));
            if (!regex.checked && selected && !scope.checked)
                term.text = selected;
            opening = false;
            opened = true;
            refresh();
        }
        if (withReplace && writable)
            expand.checked = true;
        term.forceActiveFocus();
        term.selectAll();
    }

    function dismiss(focus) {
        if (!opened)
            return;
        opened = false;
        finder.close();
        if (focus && editor)
            editor.forceActiveFocus();
    }

    function refresh() {
        if (opened && !opening)
            finder.query(term.text, exact.checked, words.checked, regex.checked, scope.checked);
    }

    function navigate(backwards) {
        if (opened && editor)
            finder.navigate(backwards, editor.selectionStart, editor.selectionEnd);
    }

    function substitute(all) {
        if (opened && canReplace)
            finder.replace(replacement.text, all, editor.selectionStart, editor.selectionEnd);
    }

    onTintChanged: if (opened) finder.setColor(tint)
    Connections {
        target: bar.finder
        function onSelectRange(start, end) {
            if (bar.opened && bar.editor)
                bar.editor.select(start, end);
        }
        function onReplacedAll() {
            if (bar.opened && bar.editor)
                bar.editor.forceActiveFocus();
        }
    }
    Connections {
        target: bar.opened ? bar.editor : null
        function onSelectionStartChanged() { bar.finder.selectionChanged(bar.editor.selectionStart, bar.editor.selectionEnd); }
        function onSelectionEndChanged() { bar.finder.selectionChanged(bar.editor.selectionStart, bar.editor.selectionEnd); }
    }

    component Tool: ShellToolButton {
        required property string hint
        Accessible.name: hint
        ToolTip.text: hint
        ToolTip.visible: hovered
        ToolTip.delay: 450
        horizontalPadding: bar.width < 460 ? 6 : 10
        font.pixelSize: 14
        font.bold: checked
        Layout.preferredHeight: 34
    }

    component Option: Tool {
        checkable: true
        onToggled: bar.refresh()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 2
        ShellSearchField {
            id: term
            objectName: "searchField"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 38
            placeholderText: qsTr("Find in document")
            Accessible.name: qsTr("Find")
            onTextChanged: bar.refresh()
            onAccepted: bar.navigate(false)
        }
        Label {
            objectName: "findCount"
            visible: term.text.length > 0
            horizontalAlignment: Text.AlignHCenter
            Layout.minimumWidth: 84
            text: bar.finder.busy ? "…" : bar.finder.current
                ? qsTr("%1 of %2").arg(bar.finder.current).arg(bar.finder.count)
                : bar.finder.count === 1 ? qsTr("1 match")
                : bar.finder.count ? qsTr("%1 matches").arg(bar.finder.count)
                : bar.finder.error ? "" : qsTr("No matches")
            color: ShellTheme.onSurfaceMuted
        }
        Tool { text: "↑"; hint: qsTr("Previous match (Shift+F3)"); onClicked: bar.navigate(true) }
        Tool { text: "↓"; hint: qsTr("Next match (F3)"); onClicked: bar.navigate(false) }
        Tool { text: "×"; hint: qsTr("Close Find (Esc)"); onClicked: bar.dismiss(true) }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 3
        Option {
            id: exact
            objectName: "findCase"
            text: "Aa"
            checked: true
            hint: qsTr("Match case")
        }
        Option {
            id: words
            objectName: "findWords"
            text: qsTr("Word")
            hint: qsTr("Match whole words only")
        }
        Option {
            id: regex
            objectName: "findRegex"
            text: ".*"
            hint: qsTr("Use regular expressions")
        }
        Option {
            id: scope
            objectName: "findSelection"
            enabled: bar.finder.hasScope
            text: qsTr("Selection")
            hint: enabled ? qsTr("Search only the original selection") : qsTr("Select text before opening Find")
        }
        Item { Layout.fillWidth: true }
        Tool {
            id: expand
            objectName: "findExpand"
            checkable: true
            enabled: bar.writable
            text: qsTr("Replace…")
            hint: bar.writable ? qsTr("Show or hide Replace (Ctrl+H)") : qsTr("Read-only note")
            onToggled: if (checked) replacement.forceActiveFocus()
        }
    }

    RowLayout {
        Layout.columnSpan: bar.columns
        Layout.fillWidth: true
        visible: expand.checked && bar.writable
        ShellTextField {
            id: replacement
            objectName: "replaceField"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 36
            placeholderText: regex.checked ? qsTr("Replace with ($1, $2, \\n)") : qsTr("Replace with")
            Accessible.name: qsTr("Replace with")
            readOnly: bar.finder.replacing
            onAccepted: bar.substitute(false)
        }
        Tool {
            objectName: "findReplace"
            text: qsTr("Replace")
            enabled: bar.canReplace
            hint: qsTr("Replace this match and select the next")
            onClicked: bar.substitute(false)
        }
        Tool {
            objectName: "findReplaceAll"
            text: qsTr("Replace All")
            enabled: bar.canReplace
            hint: qsTr("Replace all matches in one undo step")
            onClicked: bar.substitute(true)
        }
    }

    Label {
        objectName: "findMessage"
        Layout.columnSpan: bar.columns
        Layout.fillWidth: true
        visible: text.length > 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: bar.finder.error || (bar.finder.replaced ? qsTr("Replaced %1").arg(bar.finder.replaced)
            : bar.finder.count > bar.finder.highlightLimit
            ? qsTr("Highlighting the first %1 matches. Replace All applies to every match.").arg(bar.finder.highlightLimit) : "")
        color: bar.finder.error ? ShellTheme.error : ShellTheme.accentText
    }
}
