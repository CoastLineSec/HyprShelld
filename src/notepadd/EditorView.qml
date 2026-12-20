pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: root

    required property var tabs
    readonly property var note: tabs.current
    readonly property var page: pages.count > tabs.currentIndex ? pages.itemAt(tabs.currentIndex) : null
    readonly property var editor: page?.editor ?? null
    readonly property bool dialogOpen: ask.visible || replace.visible || openDialog.visible || saveDialog.visible || preferences.visible
    readonly property bool ready: enabled && !dialogOpen
    readonly property string message: tabs.error || note.error
    property bool wordWrap: true
    property bool finding: false
    property bool notFound: false
    property url destination
    enum CloseMode { None, Tab, Window }
    property int closeMode: EditorView.None
    signal closeRequested()

    function focusEditor() {
        if (ready && page)
            page.focusEditor();
    }

    function openFile(url: url): bool {
        if (!ready)
            return false;
        const result = tabs.openFile(url);
        Qt.callLater(focusEditor);
        return result;
    }

    function selectTab(i) {
        tabs.currentIndex = i;
        Qt.callLater(focusEditor);
    }

    function requestClose(): bool {
        if (dialogOpen)
            return false;
        if (!tabs.modified)
            return tabs.discardRecovery();
        closeMode = EditorView.Window;
        reviewNext(0);
        return false;
    }

    function requestTabClose(index) {
        if (!ready)
            return;
        if (!tabs.count || tabs.count === 1) {
            if (requestClose())
                closeRequested();
        } else if (tabs.nextModified(index) === index) {
            selectTab(index);
            closeMode = EditorView.Tab;
            ask.open();
        } else {
            tabs.closeTab(index);
        }
    }

    // Review the whole window before discarding any tabs. Cancel leaves all
    // previously reviewed documents available, including unsaved drafts.
    function reviewNext(start) {
        const i = tabs.nextModified(start);
        if (i === -1) {
            closeMode = EditorView.None;
            if (tabs.discardRecovery())
                closeRequested();
            else
                Qt.callLater(focusEditor);
        } else {
            selectTab(i);
            ask.open();
        }
    }

    function cancelClose() {
        closeMode = EditorView.None;
        Qt.callLater(focusEditor);
    }

    function finishSave(ok) {
        if (ok && closeMode === EditorView.Window) {
            reviewNext(tabs.currentIndex + 1);
            return;
        }
        if (ok && closeMode === EditorView.Tab)
            tabs.closeTab(tabs.currentIndex);
        cancelClose();
    }

    function save(copy) {
        tabs.clearError();
        if (copy || note.originalChanged || !note.fileUrl.toString()) {
            saveDialog.selectedFile = note.originalChanged ? "" : note.fileUrl;
            saveDialog.open();
        } else {
            finishSave(note.save());
        }
    }

    function chooseDestination(url: url) {
        destination = url;
        if (tabs.exists(url) && url.toString() !== note.fileUrl.toString())
            replace.open();
        else
            finishSave(tabs.saveAs(url, false));
    }

    function showFind() {
        finding = true;
        if (editor.selectedText.length && !editor.selectedText.includes("\n"))
            query.text = editor.selectedText;
        query.forceActiveFocus();
        query.selectAll();
    }

    function find(backwards) {
        if (!editor || !query.text.length)
            return;
        const s = note.text;
        const term = query.text;
        let hit = backwards ? (editor.selectionStart > 0 ? s.lastIndexOf(term, editor.selectionStart - 1) : -1)
                            : s.indexOf(term, editor.selectionEnd);
        if (hit < 0)
            hit = backwards ? s.lastIndexOf(term) : s.indexOf(term);
        notFound = hit < 0;
        if (hit >= 0)
            editor.select(hit, hit + term.length);
    }

    Component.onCompleted: Qt.callLater(focusEditor)
    Connections {
        target: root.tabs
        function onCurrentChanged() {
            root.notFound = false;
            tabList.positionViewAtIndex(root.tabs.currentIndex, ListView.Contain);
            Qt.callLater(root.focusEditor);
        }
    }

    Shortcut { sequences: [StandardKey.New]; enabled: root.ready; onActivated: root.tabs.newTab() }
    Shortcut { sequence: "Ctrl+T"; enabled: root.ready; onActivated: root.tabs.newTab() }
    Shortcut { sequences: [StandardKey.Open]; enabled: root.ready; onActivated: openDialog.open() }
    Shortcut { sequences: [StandardKey.Save]; enabled: root.ready; onActivated: root.save(false) }
    Shortcut { sequences: [StandardKey.SaveAs]; enabled: root.ready; onActivated: root.save(true) }
    Shortcut { sequences: [StandardKey.Close]; enabled: root.ready; onActivated: root.requestTabClose(root.tabs.currentIndex) }
    Shortcut { sequence: "Ctrl+Q"; enabled: root.ready; onActivated: { if (root.requestClose()) root.closeRequested(); } }
    Shortcut { sequence: "Ctrl+Tab"; enabled: root.ready; onActivated: root.selectTab((root.tabs.currentIndex + 1) % root.tabs.count) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: root.ready; onActivated: root.selectTab((root.tabs.currentIndex + root.tabs.count - 1) % root.tabs.count) }
    Shortcut { sequences: [StandardKey.Find]; enabled: root.ready; onActivated: root.showFind() }
    Shortcut { sequence: "Ctrl+,"; enabled: root.ready; onActivated: preferences.open() }
    Shortcut { sequence: "F3"; enabled: root.ready && root.finding; onActivated: root.find(false) }
    Shortcut { sequence: "Shift+F3"; enabled: root.ready && root.finding; onActivated: root.find(true) }
    Shortcut { sequence: "Escape"; enabled: root.ready && root.finding; onActivated: { root.finding = false; root.focusEditor(); } }

    FileDialog {
        id: openDialog
        objectName: "openDialog"
        title: qsTr("Open a text file")
        nameFilters: [qsTr("Text files (*.txt *.md *.log *.csv)"), qsTr("All files (*)")]
        onAccepted: {
            const file = selectedFile;
            Qt.callLater(() => root.openFile(file));
        }
        onRejected: root.focusEditor()
    }

    FileDialog {
        id: saveDialog
        objectName: "saveDialog"
        title: qsTr("Save As")
        fileMode: FileDialog.SaveFile
        options: FileDialog.DontConfirmOverwrite
        onAccepted: root.chooseDestination(selectedFile)
        onRejected: root.cancelClose()
    }

    ShellAppDialog {
        id: preferences
        objectName: "preferencesDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(416, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Preferences")
        readonly property bool changed: recovery.checked !== root.tabs.recoveryEnabled
        property bool failed: false
        onAboutToShow: {
            failed = false;
            recovery.checked = root.tabs.recoveryEnabled;
        }
        onClosed: Qt.callLater(root.focusEditor)
        contentItem: ColumnLayout {
            spacing: 12
            ShellSwitch {
                id: recovery
                objectName: "recoverDrafts"
                Layout.fillWidth: true
                text: qsTr("Recover unsaved drafts")
                onToggled: preferences.failed = false
            }
            Label {
                Layout.fillWidth: true
                text: recovery.checked
                    ? qsTr("Keep a local copy of unsaved edits and reopen them after an interruption. Your files change only when you save.")
                    : preferences.changed
                        ? qsTr("Turning off recovery deletes local draft copies. Open edits stay in the editor until you save or discard them.")
                        : qsTr("Unsaved edits are kept in memory and will be lost if Notepadd closes unexpectedly.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                visible: preferences.failed
                text: root.tabs.recoveryError || qsTr("Could not change draft recovery. Try again.")
                color: ShellTheme.error
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    objectName: "cancelPreferences"
                    visible: preferences.changed
                    text: qsTr("Cancel")
                    onClicked: preferences.reject()
                }
                ShellButton {
                    objectName: "applyPreferences"
                    text: !preferences.changed ? qsTr("Done") : recovery.checked ? qsTr("Turn On") : qsTr("Turn Off")
                    highlighted: true
                    onClicked: {
                        if (!preferences.changed || root.tabs.setRecoveryEnabled(recovery.checked))
                            preferences.close();
                        else
                            preferences.failed = true;
                    }
                }
            }
        }
    }

    ShellAppDialog {
        id: ask
        objectName: "unsavedPrompt"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(428, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Save changes to “%1”?").arg(root.note.title)
        onRejected: root.cancelClose()
        contentItem: ColumnLayout {
            spacing: 20
            Label {
                Layout.fillWidth: true
                text: qsTr("If you discard your changes, they will be lost.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                ShellButton {
                    objectName: "discardChanges"
                    text: qsTr("Discard")
                    flat: true
                    onClicked: { ask.close(); root.finishSave(true); }
                }
                Item { Layout.fillWidth: true }
                ShellButton { objectName: "cancelClose"; text: qsTr("Cancel"); onClicked: ask.reject() }
                ShellButton {
                    objectName: "saveChanges"
                    text: qsTr("Save")
                    highlighted: true
                    onClicked: { ask.close(); root.save(false); }
                }
            }
        }
    }

    ShellAppDialog {
        id: replace
        objectName: "replacePrompt"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Replace the existing file?")
        onRejected: root.cancelClose()
        contentItem: ColumnLayout {
            spacing: 16
            Label {
                Layout.fillWidth: true
                text: root.destination.toString()
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: ShellTheme.onSurfaceMuted
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { objectName: "cancelReplace"; text: qsTr("Cancel"); onClicked: replace.reject() }
                ShellButton {
                    objectName: "confirmReplace"
                    text: qsTr("Replace")
                    highlighted: true
                    onClicked: { replace.close(); root.finishSave(root.tabs.saveAs(root.destination, true)); }
                }
            }
        }
    }

    component Tool: ShellToolButton {
        required property string hint
        Accessible.name: hint
        ToolTip.text: hint
        ToolTip.visible: hovered
        ToolTip.delay: 500
        font.pixelSize: 14
        horizontalPadding: root.width < 480 ? 6 : 10
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ControlMetrics.precise ? 8 : 12
        spacing: ControlMetrics.panelGap

        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Tool { objectName: "open"; text: qsTr("Open"); hint: qsTr("Open file (Ctrl+O)"); onClicked: openDialog.open() }
            ShellButton {
                objectName: "save"
                text: qsTr("Save")
                highlighted: true
                Layout.preferredWidth: 76
                Accessible.name: qsTr("Save (Ctrl+S)")
                onClicked: root.save(false)
            }
            Tool { objectName: "saveAs"; text: qsTr("Save As…"); hint: qsTr("Save As (Ctrl+Shift+S)"); onClicked: root.save(true) }
            Item { Layout.fillWidth: true }
            Tool {
                visible: root.width >= 540
                text: "↶"
                font.pixelSize: 22
                hint: qsTr("Undo (Ctrl+Z)")
                enabled: root.editor?.canUndo ?? false
                onClicked: { root.editor.undo(); root.focusEditor(); }
            }
            Tool {
                visible: root.width >= 540
                text: "↷"
                font.pixelSize: 22
                hint: qsTr("Redo (Ctrl+Shift+Z)")
                enabled: root.editor?.canRedo ?? false
                onClicked: { root.editor.redo(); root.focusEditor(); }
            }
            Tool {
                objectName: "wrap"
                text: qsTr("Wrap")
                hint: qsTr("Wrap long lines")
                checked: root.wordWrap
                onClicked: { root.wordWrap = !root.wordWrap; root.focusEditor(); }
            }
            Tool {
                objectName: "find"
                text: qsTr("Find")
                hint: qsTr("Find (Ctrl+F)")
                checked: root.finding
                onClicked: { if (root.finding) { root.finding = false; root.focusEditor(); } else root.showFind(); }
            }
            Tool {
                objectName: "preferences"
                text: "⚙"
                font.pixelSize: 19
                hint: qsTr("Preferences (Ctrl+,)")
                onClicked: preferences.open()
            }
        }

        RowLayout {
            spacing: 4
            ListView {
                id: tabList
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                orientation: ListView.Horizontal
                clip: true
                model: root.tabs
                currentIndex: root.tabs.currentIndex
                highlightMoveDuration: ControlMetrics.feedbackDuration
                delegate: Item {
                    id: tab
                    required property var note
                    required property int index
                    width: Math.min(216, Math.max(136, tabList.width / root.tabs.count))
                    height: 44
                    ShellTabButton {
                        objectName: "tab" + tab.index
                        anchors.fill: parent
                        checked: tab.index === root.tabs.currentIndex
                        autoExclusive: false
                        checkable: false
                        onClicked: root.selectTab(tab.index)
                        Accessible.name: tab.note.title
                        ToolTip.visible: hovered && tab.note.fileUrl.toString().length > 0
                        ToolTip.text: tab.note.fileUrl.toString()
                        ToolTip.delay: 500
                        contentItem: RowLayout {
                            spacing: 8
                            Item { Layout.preferredWidth: 4 }
                            Rectangle {
                                visible: tab.note.modified
                                implicitWidth: 8
                                implicitHeight: 8
                                radius: 4
                                color: ShellTheme.primary
                                Accessible.name: qsTr("Unsaved changes")
                            }
                            Label {
                                Layout.fillWidth: true
                                text: tab.note.title
                                textFormat: Text.PlainText
                                color: tab.index === root.tabs.currentIndex ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                                elide: Text.ElideMiddle
                            }
                            Item { Layout.preferredWidth: 30 }
                        }
                    }
                    Tool {
                        objectName: "closeTab" + tab.index
                        text: "×"
                        font.pixelSize: 18
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        hint: qsTr("Close %1").arg(tab.note.title)
                        onClicked: root.requestTabClose(tab.index)
                    }
                }
            }
            Tool { objectName: "newTab"; text: "+"; font.pixelSize: 22; hint: qsTr("New tab (Ctrl+N)"); onClicked: root.tabs.newTab() }
        }

        RowLayout {
            visible: root.finding
            ShellSearchField {
                id: query
                objectName: "searchField"
                Layout.fillWidth: true
                placeholderText: qsTr("Find in this document")
                onAccepted: root.find(false)
                onTextChanged: root.notFound = false
            }
            Label { visible: root.notFound && root.width > 550; text: qsTr("No matches"); color: ShellTheme.onSurfaceMuted }
            Tool { text: "↑"; hint: qsTr("Previous match (Shift+F3)"); onClicked: root.find(true) }
            Tool { text: "↓"; hint: qsTr("Next match (F3)"); onClicked: root.find(false) }
            Tool { text: "×"; hint: qsTr("Close Find (Esc)"); onClicked: { root.finding = false; root.focusEditor(); } }
        }

        RowLayout {
            id: feedback
            readonly property bool recoveryFailed: !root.message && root.tabs.recoveryError.length > 0
            visible: root.message.length > 0 || recoveryFailed || root.note.originalChanged
            Label {
                objectName: "documentMessage"
                Layout.fillWidth: true
                text: root.message || root.tabs.recoveryError || qsTr("The original changed, is unavailable or has another draft. Choose Save As to keep this version.")
                textFormat: Text.PlainText
                color: root.message || root.tabs.recoveryError ? ShellTheme.error : ShellTheme.accentText
                wrapMode: Text.Wrap
            }
            Tool { visible: root.message.length > 0; text: "×"; hint: qsTr("Dismiss"); onClicked: root.tabs.clearError() }
            Tool {
                objectName: "retryRecovery"
                visible: feedback.recoveryFailed
                text: qsTr("Retry")
                hint: qsTr("Retry draft recovery")
                onClicked: { root.tabs.flushRecovery(); root.focusEditor(); }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: ShellTheme.card
            radius: ControlMetrics.fieldRadius
            border.width: Math.max(1, ControlMetrics.borderWidth)
            border.color: ShellTheme.outline
            StackLayout {
                anchors.fill: parent
                anchors.margins: 3
                currentIndex: root.tabs.currentIndex
                Repeater {
                    id: pages
                    model: root.tabs
                    EditorPage {
                        tabs: root.tabs
                        wrap: root.wordWrap
                    }
                }
            }
        }

        RowLayout {
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            spacing: root.width < 540 ? 8 : 15
            component Status: Label { color: ShellTheme.onSurfaceMuted; font.pixelSize: 12 }
            Status { text: root.page?.location ?? "" }
            Status { visible: root.width > 560; text: root.note.text.length === 1 ? qsTr("1 character") : qsTr("%1 characters").arg(root.note.text.length) }
            Item { Layout.fillWidth: true }
            Status {
                objectName: "draftStatus"
                visible: root.note.modified
                color: ShellTheme.accentText
                text: {
                    if (!root.tabs.recoveryEnabled || root.tabs.recoveryError)
                        return qsTr("Unsaved");
                    if (root.tabs.recoveryPending)
                        return qsTr("Saving draft…");
                    return root.note.recovered ? qsTr("Recovered draft") : qsTr("Draft saved locally");
                }
            }
            Status { text: "UTF-8" }
            Status { text: root.note.lineEnding }
        }
    }
}
