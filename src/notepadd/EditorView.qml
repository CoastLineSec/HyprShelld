pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

FocusScope {
    id: root

    required property var tabs
    readonly property var note: tabs.current
    readonly property var pad: note.pad
    readonly property bool savedNote: !!note.noteId
    readonly property bool localNote: savedNote && !note.collection && !note.lockedNote
    readonly property bool imageOperationPending: localImages.busy
    readonly property var noteAccount: savedNote && note.collection
        ? tabs.noteSync.collections.find(c => c.id === note.collection) : null
    readonly property bool fastmail: noteAccount?.provider === "fastmail"
    readonly property bool canSaveToNotes: pad ? pad.hasText && !pad.conflict
        : savedNote ? !!note.noteError || tabs.noteSync.collections.length > 1 : !!note.text.length
    readonly property color accent: ShellTheme.appAccent("Notepadd")
    property bool readRequested: false
    readonly property bool reading: readRequested && localNote && !writing && !coding && !markdown && !finding
    readonly property var metadata: reading ? tabs.library.metadata(note.noteId, note.noteRevision) : ({})
    property bool notesVisible: false
    property bool writing: false
    readonly property bool showingNotes: notesVisible && !writing
    readonly property bool compactNotes: showingNotes && width < 724 && !readRequested
    property string saveRevision: ""
    property var saveSource: null
    property string saveWarning: ""
    property bool pendingPadSave: false
    readonly property var page: pages.count > tabs.currentIndex ? pages.itemAt(tabs.currentIndex) : null
    readonly property var editor: page?.editor ?? null
    readonly property bool coding: page?.codeMode ?? false
    readonly property bool markdown: page?.markdown ?? false
    readonly property bool spellingOpen: spellingMenu.visible || spellingOptions.visible
    readonly property bool dialogOpen: ask.visible || replace.visible || openDialog.visible || saveDialog.visible
        || preferences.visible || confirmPad.visible || padUnsaved.visible || jump.visible || options.visible || noteDialog.visible
        || detachDialog.visible || originalDialog.visible || originalPreview.visible || imageStrip.dialogOpen || sidebar.dialogOpen
        || historyDialog.visible || historyOptions.visible || statistics.dialogOpen || spellingOpen || appearance.visible || printDialog.visible
        || (preview.item?.dialogOpen ?? false) || (reader.item?.dialogOpen ?? false) || moreMenu.visible
    readonly property bool ready: enabled && !dialogOpen && !compactNotes
    readonly property string message: saveWarning || tabs.error || note.error || localImages.error || tabs.spelling.error || appearanceError
    readonly property var families: Array.from(Qt.fontFamilies())
    readonly property bool wordWrap: tabs.regularAppearance.wrap
    property int zoom: 100
    property string appearanceError: ""
    readonly property bool finding: findBar.opened
    readonly property bool compactFind: finding && height < 420
    property url destination
    enum CloseMode { None, Tab, Window }
    property int closeMode: EditorView.None
    signal closeRequested()

    function zoomBy(step: int) {
        zoom = step ? Math.max(50, Math.min(200, zoom + step * 10)) : 100;
    }

    function toggleWrap() {
        const regular = Object.assign({}, tabs.regularAppearance);
        const code = Object.assign({}, tabs.codeAppearance);
        const target = coding ? code : regular;
        target.wrap = !target.wrap;
        appearanceError = tabs.setAppearancePreferences(regular, code)
            ? "" : qsTr("Could not save wrapping. Check local storage and try again.");
        focusEditor();
    }

    function viewNote(read: bool) {
        readRequested = read;
        if (width < 724)
            notesVisible = false;
        Qt.callLater(focusEditor);
    }

    function formatNote(prefix, suffix = "", line = false) {
        if (!ready || !localNote || !editor)
            return;
        const from = line && editor.selectionStart > 0 ? editor.text.lastIndexOf("\n", editor.selectionStart - 1) + 1 : editor.selectionStart;
        const to = editor.selectionEnd;
        const selected = editor.getText(from, to);
        if (tabs.replaceNoteRange(editor.textDocument, from, to, prefix + selected + suffix)) {
            viewNote(false);
            editor.select(from + prefix.length, to + prefix.length);
        }
    }

    function more(button) {
        const point = button.mapToItem(root, button.width - moreMenu.width, button.height + 6);
        moreMenu.x = Math.max(8, Math.min(width - moreMenu.width - 8, point.x));
        moreMenu.y = Math.max(8, point.y);
        moreMenu.open();
    }

    function toggleMarkdown() {
        if (page)
            page.markdown = !page.markdown;
        Qt.callLater(focusEditor);
    }

    function toggleWriting() {
        writing = !writing;
        Qt.callLater(focusEditor);
    }

    function focusEditor() {
        if (ready && reading)
            reader.item?.forceActiveFocus();
        else if (ready && page)
            page.focusEditor();
    }

    function showNotes(search: bool) {
        readRequested = false;
        writing = false;
        notesVisible = true;
        if (!tabs.library.available)
            tabs.library.open();
        if (search || compactNotes)
            Qt.callLater(() => { if (!root.dialogOpen && root.notesVisible) sidebar.focusSearch(); });
    }

    function hideNotes() {
        notesVisible = false;
        Qt.callLater(focusEditor);
    }

    function newNote(copy: bool) {
        if (copy && !canSaveToNotes)
            return;
        if (copy && pad && !pad.flush()) {
            hideNotes();
            return;
        }
        tabs.clearError();
        showNotes(false);
        if (!tabs.library.available)
            return;
        const name = !copy ? qsTr("Untitled")
            : savedNote ? qsTr("Copy of %1").arg(note.title)
            : note.fileUrl.toString() ? note.title.replace(/\.[^.]+$/, "") || note.title
            : note.text.slice(0, 100).replace(/[\uD800-\uDBFF]$/, "").split("\n")[0].trim().replace(/\s+/g, " ") || qsTr("Untitled");
        noteDialog.present(copy ? NoteDialog.Save : NoteDialog.Create, name, "", copy && pad ? pad.revision : "");
    }

    function manageNote(action: int, id: string, title: string, revision: string) {
        const version = tabs.prepareNote(id, revision);
        if (version)
            noteDialog.present(action, title, id, version);
        else if (compactNotes)
            hideNotes();
    }

    function openFile(url: url): bool {
        if (!enabled || dialogOpen)
            return false;
        notesVisible = notesVisible && !compactNotes;
        const result = tabs.openFile(url);
        Qt.callLater(focusEditor);
        return result;
    }

    function openScratchPad(saveAs: bool): bool {
        if (!enabled || dialogOpen)
            return false;
        notesVisible = notesVisible && !compactNotes;
        tabs.openScratchPad();
        pendingPadSave = saveAs && pad.hasText;
        if (pendingPadSave)
            Qt.callLater(showPadPicker);
        else
            Qt.callLater(focusEditor);
        return true;
    }

    // A bar launch can arrive before the editor has a focused Wayland
    // surface. Let it become the parent before presenting a modal picker.
    Window.onActiveChanged: {
        if (pendingPadSave)
            Qt.callLater(showPadPicker);
        // A suspended computer can pass a deadline while Qt timers are paused.
        if (Window.active && tabs.library.available) {
            const deleted = tabs.library.recentlyDeleted;
            if (deleted.length && deleted[deleted.length - 1].expiresAt <= Date.now())
                tabs.library.refreshDeleted();
        }
    }
    function showPadPicker() {
        if (!pendingPadSave || !Window.active)
            return;
        pendingPadSave = false;
        if (ready && pad?.hasText)
            save(true);
    }

    function selectTab(i) {
        tabs.currentIndex = i;
        Qt.callLater(focusEditor);
    }

    function toggleCode() {
        if (!ready || !page)
            return;
        page.codeMode = !coding;
        focusEditor();
    }

    function requestClose(): bool {
        if (dialogOpen || localImages.busy)
            return false;
        if (compactNotes)
            hideNotes();
        tabs.flushNotes();
        if (!tabs.flushScratchPad()) {
            padUnsaved.open();
            return false;
        }
        if (!tabs.modified)
            return tabs.discardRecovery();
        closeMode = EditorView.Window;
        reviewNext(0);
        return false;
    }

    function requestTabClose(index) {
        if (!ready || localImages.busy)
            return;
        if (!tabs.count || tabs.count === 1) {
            if (requestClose())
                closeRequested();
        } else if (!tabs.flushNotes(index) || tabs.nextModified(index) === index) {
            selectTab(index);
            closeMode = EditorView.Tab;
            ask.open();
        } else if (!tabs.closeTab(index) && pad?.pending) {
            padUnsaved.open();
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
        saveSource?.document?.cancelReplacement();
        saveSource = null;
        closeMode = EditorView.None;
        Qt.callLater(focusEditor);
    }

    function finishSave(ok, discard = false) {
        if (ok && closeMode === EditorView.Window) {
            reviewNext(tabs.currentIndex + 1);
            return;
        }
        if (ok && closeMode === EditorView.Tab)
            tabs.closeTab(tabs.currentIndex, discard);
        cancelClose();
    }

    function captureFileSource() {
        // A remote deletion can close the source tab while a picker is open.
        saveSource = { document: note, text: note.text };
        saveRevision = pad && pad.flush() ? pad.revision : "";
    }

    function save(copy) {
        saveWarning = "";
        tabs.clearError();
        if (pad && !pad.hasText && !pad.pending)
            return;
        if (!copy && savedNote) {
            finishSave(tabs.flushNotes(tabs.currentIndex));
        } else if (copy || note.originalChanged || !note.fileUrl.toString()) {
            captureFileSource();
            saveDialog.selectedFile = note.originalChanged ? "" : note.fileUrl;
            saveDialog.open();
        } else {
            finishSave(note.save());
        }
    }

    function chooseDestination(url: url) {
        destination = url;
        if (note.prepareReplacement(url))
            replace.open();
        else
            saveFile(false);
    }

    function saveFile(overwrite: bool) {
        const source = saveSource;
        saveSource = null;
        if (!source || note !== source.document || (!pad && note.text !== source.text)) {
            source?.document?.cancelReplacement();
            saveWarning = qsTr("The source changed. Review the note and choose Save As again.");
            cancelClose();
            return;
        }
        finishSave(tabs.saveAs(destination, overwrite, saveRevision));
    }

    function showFind() { findBar.present(false); }
    function find(backwards) { findBar.navigate(backwards); }

    readonly property color spellingColor: ShellTheme.error
    function attachSpelling() {
        tabs.spelling.attach(editor?.textDocument ?? null, coding, spellingColor);
    }
    onEditorChanged: Qt.callLater(attachSpelling)
    onCodingChanged: Qt.callLater(attachSpelling)
    onSpellingColorChanged: Qt.callLater(attachSpelling)
    onDialogOpenChanged: if (dialogOpen && finding && !spellingMenu.visible) findBar.dismiss(false)
    onCompactNotesChanged: if (compactNotes && finding) findBar.dismiss(false)

    Connections {
        target: root.page
        function onBaselineReplaced() { findBar.dismiss(false); }
    }

    Component.onCompleted: Qt.callLater(focusEditor)
    Connections {
        target: root.tabs
        function onCurrentChanged() {
            if (!root.localNote)
                root.readRequested = false;
            Qt.callLater(root.attachSpelling);
            findBar.dismiss(false);
            tabList.positionViewAtIndex(root.tabs.currentIndex, ListView.Contain);
            Qt.callLater(root.focusEditor);
        }
    }

    Shortcut {
        sequence: "Ctrl+Shift+L"
        enabled: root.enabled && !root.dialogOpen
        onActivated: sidebar.visible ? root.hideNotes() : root.showNotes(false)
    }
    Shortcut { sequences: [StandardKey.Undo]; enabled: root.ready && root.reading; onActivated: root.editor.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: root.ready && root.reading; onActivated: root.editor.redo() }
    Shortcut { sequence: "Ctrl+Shift+F"; enabled: root.enabled && !root.dialogOpen; onActivated: root.showNotes(true) }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: root.enabled && !root.dialogOpen; onActivated: root.newNote(false) }
    Shortcut { sequence: "Ctrl+Alt+S"; enabled: root.enabled && !root.dialogOpen && root.canSaveToNotes; onActivated: root.newNote(true) }
    Shortcut { sequences: [StandardKey.New]; enabled: root.ready; onActivated: root.tabs.newTab() }
    Shortcut { sequence: "Ctrl+T"; enabled: root.ready; onActivated: root.tabs.newTab() }
    Shortcut { sequence: "Ctrl+Shift+P"; enabled: root.ready; onActivated: root.openScratchPad(false) }
    Shortcut { sequences: [StandardKey.Open]; enabled: root.ready; onActivated: openDialog.open() }
    Shortcut { sequences: [StandardKey.Save]; enabled: root.ready; onActivated: root.save(false) }
    Shortcut { sequences: [StandardKey.SaveAs]; enabled: root.ready && !root.imageOperationPending; onActivated: root.save(true) }
    Shortcut { sequences: [StandardKey.Close]; enabled: root.ready; onActivated: root.requestTabClose(root.tabs.currentIndex) }
    Shortcut { sequence: "Ctrl+Q"; enabled: root.enabled && !root.dialogOpen; onActivated: { if (root.requestClose()) root.closeRequested(); } }
    Shortcut { sequence: "Ctrl+Tab"; enabled: root.ready; onActivated: root.selectTab((root.tabs.currentIndex + 1) % root.tabs.count) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: root.ready; onActivated: root.selectTab((root.tabs.currentIndex + root.tabs.count - 1) % root.tabs.count) }
    Shortcut { sequence: "Ctrl+H"; enabled: root.ready; onActivated: findBar.present(true) }
    Shortcut { sequences: [StandardKey.Find]; enabled: root.ready; onActivated: root.showFind() }
    Shortcut { sequence: "Ctrl+Shift+I"; enabled: root.ready; onActivated: statistics.open() }
    Shortcut { sequences: [StandardKey.Print]; enabled: root.ready; autoRepeat: false; onActivated: printDialog.open() }
    Shortcut { sequence: "Ctrl+,"; enabled: root.ready; onActivated: preferences.open() }
    Shortcut {
        sequence: "Ctrl+Alt+H"
        enabled: root.ready && root.localNote && !localImages.busy
        onActivated: historyDialog.open()
    }
    Shortcut { sequence: "F11"; enabled: root.ready; autoRepeat: false; onActivated: root.toggleWriting() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; enabled: root.ready; onActivated: root.zoomBy(1) }
    Shortcut { sequence: "Ctrl+-"; enabled: root.ready; onActivated: root.zoomBy(-1) }
    Shortcut { sequence: "Ctrl+0"; enabled: root.ready; onActivated: root.zoomBy(0) }
    Shortcut { sequence: "F7"; enabled: root.ready; autoRepeat: false; onActivated: spellingOptions.open() }
    Shortcut { sequence: "F8"; enabled: root.ready; autoRepeat: false; onActivated: root.toggleMarkdown() }
    Shortcut { sequence: "F9"; enabled: root.ready; autoRepeat: false; onActivated: root.toggleCode() }
    Shortcut { sequence: "Ctrl+G"; enabled: root.ready && root.coding; onActivated: jump.open() }
    Shortcut { sequence: "F3"; enabled: root.ready && root.finding; onActivated: root.find(false) }
    Shortcut { sequence: "Shift+F3"; enabled: root.ready && root.finding; onActivated: root.find(true) }
    Shortcut {
        sequence: "Escape"
        enabled: root.ready && (root.writing || (root.finding && !sidebar.activeFocus))
        onActivated: root.finding ? findBar.dismiss(true) : root.toggleWriting()
    }

    OriginalDialog {
        id: originalPreview
        tabs: root.tabs
        onClosed: {
            if (root.compactNotes)
                root.hideNotes();
            else
                Qt.callLater(root.focusEditor);
        }
    }

    NoteDialog {
        id: noteDialog
        tabs: root.tabs
        onAccepted: {
            if (creating || saving) {
                sidebar.resetSearch();
                if (tabs.library.picturesOnly)
                    tabs.library.setView(tabs.library.folderFilter, tabs.library.tagFilter, false, tabs.library.sortOrder);
                if (root.compactNotes)
                    root.hideNotes();
            }
        }
        onClosed: if (root.compactNotes) Qt.callLater(sidebar.focusSearch); else Qt.callLater(root.focusEditor)
    }

    ShellAppDialog {
        id: detachDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(414, root.width - 24)
        property string key: ""
        property string label: ""
        property bool remove: false
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: remove ? qsTr("Remove local copies?") : qsTr("Keep notes locally?")
        onOpened: cancelDetach.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 14
            Label {
                Layout.fillWidth: true
                text: detachDialog.label
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                text: detachDialog.remove
                    ? qsTr("All cached notes for this connection, including originals and unsent changes, will be removed permanently. Server copies stay unchanged.")
                    : qsTr("Move the cached notes and pending edits to On This Computer. Pending deletions will be canceled.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { id: cancelDetach; text: qsTr("Cancel"); onClicked: detachDialog.reject() }
                ShellButton {
                    objectName: "confirmDetach"
                    text: detachDialog.remove ? qsTr("Remove Copies") : qsTr("Keep Locally")
                    onClicked: {
                        if (root.tabs.noteSync.detach(detachDialog.key, detachDialog.remove))
                            sidebar.resetSearch();
                        detachDialog.close();
                    }
                }
            }
        }
    }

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
        id: originalDialog
        objectName: "originalDialog"
        title: qsTr("Save Original Note")
        property string noteId: ""
        property string revision: ""
        fileMode: FileDialog.SaveFile
        defaultSuffix: "eml"
        options: FileDialog.DontConfirmOverwrite
        nameFilters: [qsTr("Original message (*.eml)")]
        onAccepted: {
            if (!root.tabs.library.exportOriginal(noteId, revision, selectedFile))
                root.showNotes(false);
            else
                root.focusEditor();
        }
    }

    FileDialog {
        id: saveDialog
        objectName: "saveDialog"
        title: root.note.localImageCount ? qsTr("Save Text Only — Images Stay in Notes") : qsTr("Save As")
        fileMode: FileDialog.SaveFile
        options: FileDialog.DontConfirmOverwrite
        onAccepted: root.chooseDestination(selectedFile)
        onRejected: root.cancelClose()
    }

    ShellAppDialog {
        id: confirmPad
        objectName: "padConfirmation"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(412, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        property bool reload: false
        property string revision: ""
        title: reload ? qsTr("Reload Scratch Pad?") : qsTr("Clear Scratch Pad?")
        onClosed: Qt.callLater(root.focusEditor)
        contentItem: ColumnLayout {
            spacing: 18
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                text: confirmPad.reload
                    ? qsTr("Discard edits in this window and load the latest note from the bar.")
                    : qsTr("This removes the note from Notepadd and every monitor. This cannot be undone.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { objectName: "cancelPadAction"; text: qsTr("Cancel"); onClicked: confirmPad.reject() }
                ShellButton {
                    objectName: "confirmPadAction"
                    text: confirmPad.reload ? qsTr("Reload") : qsTr("Clear")
                    onClicked: {
                        if (confirmPad.reload)
                            root.pad.reload();
                        else
                            root.pad.clear(confirmPad.revision);
                        confirmPad.close();
                    }
                }
            }
        }
    }

    ShellAppDialog {
        id: padUnsaved
        objectName: "padUnsaved"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(412, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Scratch Pad could not save")
        onClosed: Qt.callLater(root.focusEditor)
        contentItem: ColumnLayout {
            spacing: 18
            Label {
                Layout.fillWidth: true
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
                text: qsTr("Keep the tab open to resolve the problem or save this version to a separate file.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { objectName: "keepPad"; text: qsTr("Keep Open"); onClicked: padUnsaved.reject() }
                ShellButton {
                    objectName: "rescuePad"
                    text: qsTr("Save As…")
                    highlighted: true
                    onClicked: { padUnsaved.close(); root.save(true); }
                }
            }
        }
    }

    CodeOptions {
        id: options
        tabs: root.tabs
        page: root.page
        onClosed: Qt.callLater(root.focusEditor)
    }

    ShellAppDialog {
        id: jump
        objectName: "goToLine"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(352, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: qsTr("Go to Line")
        onOpened: {
            lineInput.text = String(root.page.line);
            lineInput.forceActiveFocus();
            lineInput.selectAll();
        }
        onClosed: Qt.callLater(root.focusEditor)

        function submit() {
            if (lineInput.acceptableInput && root.page.goTo(Number(lineInput.text)))
                accept();
        }

        contentItem: ColumnLayout {
            spacing: 12
            Label {
                text: qsTr("Line number (1–%1)").arg(root.page?.total ?? 1)
                color: ShellTheme.onSurfaceMuted
            }
            ShellTextField {
                id: lineInput
                objectName: "lineInput"
                Layout.fillWidth: true
                Accessible.name: qsTr("Line number")
                inputMethodHints: Qt.ImhDigitsOnly
                validator: RegularExpressionValidator { regularExpression: /[0-9]{1,8}/ }
                onAccepted: jump.submit()
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { text: qsTr("Cancel"); onClicked: jump.reject() }
                ShellButton {
                    objectName: "jumpToLine"
                    text: qsTr("Go")
                    highlighted: true
                    enabled: lineInput.acceptableInput && Number(lineInput.text) >= 1
                        && Number(lineInput.text) <= (root.page?.total ?? 1)
                    onClicked: jump.submit()
                }
            }
        }
    }

    NoteHistoryDialog {
        id: historyDialog
        history: root.tabs.history
        onClosed: Qt.callLater(root.focusEditor)
    }
    PrintDialog {
        id: printDialog
        job: root.tabs.printing
        page: root.page
        onClosed: Qt.callLater(root.focusEditor)
    }

    AppearanceOptions {
        id: appearance
        tabs: root.tabs
        coding: root.coding
        families: root.families
        onAccepted: root.appearanceError = ""
        onClosed: Qt.callLater(root.focusEditor)
    }

    SpellingOptions {
        id: spellingOptions
        spelling: root.tabs.spelling
        onClosed: Qt.callLater(root.focusEditor)
    }

    SpellingMenu {
        id: spellingMenu
        editor: root.editor
        spelling: root.tabs.spelling
        onOptionsRequested: spellingOptions.open()
    }

    Connections {
        target: root.tabs.spelling
        function onCorrected(position) {
            if (root.editor) {
                root.editor.cursorPosition = position;
                root.focusEditor();
            }
        }
    }

    HistoryOptions {
        id: historyOptions
        history: root.tabs.history
        onClosed: Qt.callLater(root.focusEditor)
    }

    ShellAppDialog {
        id: preferences
        objectName: "preferencesDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(432, root.width - 24)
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
            spacing: 8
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
                    ? qsTr("Reopen unsaved edits after an interruption. Notes and Scratch Pad save separately.")
                    : preferences.changed
                        ? qsTr("Turning off recovery deletes local draft copies. Open edits, notes and Scratch Pad remain available.")
                        : qsTr("Unsaved file edits can be lost after an interruption. Notes and Scratch Pad still save locally.")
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
            GridLayout {
                Layout.fillWidth: true
                columns: preferences.changed ? 3 : 2
                ShellToolButton {
                    objectName: "codePreferences"
                    Layout.fillWidth: true
                    visible: !preferences.changed
                    text: qsTr("Code Mode…")
                    onClicked: { preferences.close(); options.open(); }
                }
                ShellToolButton {
                    objectName: "historyPreferences"
                    Layout.fillWidth: true
                    visible: !preferences.changed
                    text: qsTr("Note History…")
                    onClicked: { preferences.close(); historyOptions.open(); }
                }
                ShellToolButton {
                    objectName: "statisticsPreferences"
                    Layout.fillWidth: true
                    visible: !preferences.changed
                    text: qsTr("Statistics…")
                    onClicked: { preferences.close(); statistics.open(); }
                }
                ShellToolButton {
                    objectName: "spellingPreferences"
                    Layout.fillWidth: true
                    visible: !preferences.changed
                    text: qsTr("Spelling…")
                    onClicked: { preferences.close(); spellingOptions.open(); }
                }
                ShellToolButton {
                    objectName: "appearancePreferences"
                    Layout.fillWidth: true
                    visible: !preferences.changed
                    text: qsTr("Appearance…")
                    onClicked: { preferences.close(); appearance.open(); }
                }
                Item { visible: preferences.changed; Layout.fillWidth: true }
                ShellButton {
                    objectName: "cancelPreferences"
                    visible: preferences.changed
                    text: qsTr("Cancel")
                    onClicked: preferences.reject()
                }
                ShellButton {
                    objectName: "applyPreferences"
                    Layout.fillWidth: false
                    Layout.alignment: Qt.AlignRight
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
                    onClicked: { ask.close(); root.finishSave(true, true); }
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
        onClosed: Qt.callLater(root.focusEditor)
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
                    onClicked: { replace.close(); root.saveFile(true); }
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
        horizontalPadding: content.width < 480 ? 6 : 10
    }

    component ZoomReset: Tool {
        text: root.zoom + "%"
        font.pixelSize: 12
        Layout.preferredHeight: 30
        hint: qsTr("Reset zoom (Ctrl+0)")
        onClicked: { root.zoomBy(0); root.focusEditor(); }
    }

    component Command: MenuItem {
        id: command
        enabled: visible
        implicitHeight: 36
        horizontalPadding: 12
        background: Rectangle {
            radius: ControlMetrics.fieldRadius
            color: command.highlighted || command.hovered ? ShellTheme.selection(root.accent) : "transparent"
            border.width: command.visualFocus ? 2 : 0
            border.color: ShellTheme.primary
        }
        contentItem: Label {
            text: command.text
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    Menu {
        id: moreMenu
        objectName: "noteActions"
        popupType: Popup.Item
        width: Math.min(240, root.width - 16)
        padding: 6
        margins: 8
        modal: true
        background: ShellSectionBackground { radius: ControlMetrics.menuRadius; border.width: 1 }
        Command { objectName: "searchNotesAction"; text: qsTr("Search notes"); onTriggered: root.showNotes(true) }
        Command {
            visible: root.localNote && !root.coding && !root.markdown && !root.writing && !root.finding
            height: visible ? implicitHeight : 0
            text: root.reading ? qsTr("Edit note") : qsTr("Read note")
            onTriggered: root.viewNote(!root.reading)
        }
        Command {
            text: sidebar.visible ? qsTr("Hide all notes") : qsTr("Show all notes")
            onTriggered: sidebar.visible ? root.hideNotes() : root.showNotes(false)
        }
        Command { text: qsTr("Open file…"); onTriggered: openDialog.open() }
        Command { text: qsTr("New tab"); onTriggered: root.tabs.newTab() }
        Command { text: qsTr("Scratch Pad"); onTriggered: Qt.callLater(root.openScratchPad, false) }
        Command { text: qsTr("Preferences…"); onTriggered: preferences.open() }
    }

    NotesSidebar {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: root.compactNotes ? parent.width : implicitWidth
        reading: root.reading
        visible: root.showingNotes && (root.compactNotes || root.width >= 724)
        library: root.tabs.library
        sync: root.tabs.noteSync
        backup: root.tabs.backup
        imagesBusy: localImages.busy
        onDisconnectRequested: (key, label, remove) => {
            detachDialog.key = key;
            detachDialog.label = label;
            detachDialog.remove = remove;
            detachDialog.open();
        }
        currentId: root.note.noteId
        canSave: root.canSaveToNotes
        onDismissRequested: root.hideNotes()
        onNewRequested: root.newNote(false)
        onSaveRequested: root.newNote(true)
        onOpenRequested: id => {
            if (root.tabs.openNote(id)) {
                if (root.compactNotes)
                    root.hideNotes();
                Qt.callLater(root.focusEditor);
            } else if (root.compactNotes && root.tabs.error) {
                root.hideNotes();
            }
        }
        onRenameRequested: (id, name, revision) => root.manageNote(NoteDialog.Rename, id, name, revision)
        onDeleteRequested: (id, name, revision) => root.manageNote(NoteDialog.Delete, id, name, revision)
        onPinRequested: (id, pinned, revision) => root.tabs.pinNote(id, revision, pinned)
    }

    ColumnLayout {
        id: content
        visible: !root.compactNotes
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: sidebar.visible && !root.compactNotes ? sidebar.right : parent.left
        anchors.right: parent.right
        anchors.margins: root.reading ? 0 : ControlMetrics.precise ? 8 : 12
        spacing: root.reading ? 0 : ControlMetrics.panelGap

        RowLayout {
            visible: root.writing
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Label {
                objectName: "writingTitle"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textFormat: Text.PlainText
                text: (root.note.modified ? "●  " : "") + root.note.title
                color: ShellTheme.onSurfaceMuted
                elide: Text.ElideMiddle
            }
            ZoomReset { visible: root.zoom !== 100 }
            Tool {
                objectName: "exitWriting"
                text: qsTr("Exit Focus")
                hint: qsTr("Leave distraction-free writing (F11)")
                onClicked: root.toggleWriting()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !root.compactFind && !root.writing && !root.reading
            spacing: 3
            ShellAction { objectName: "open"; glyph: "folder-open"; hint: qsTr("Open file (Ctrl+O)"); onClicked: openDialog.open() }
            ShellAction {
                objectName: "save"
                text: root.pad ? qsTr("Save As…") : qsTr("Save")
                accent: root.accent
                enabled: !root.pad || root.pad.hasText || root.pad.pending
                hint: root.pad ? qsTr("Save Scratch Pad as a file (Ctrl+S)") : qsTr("Save (Ctrl+S)")
                onClicked: root.save(false)
            }
            ShellAction {
                visible: !root.pad
                enabled: !root.imageOperationPending
                objectName: "saveAs"
                text: root.note.localImageCount ? qsTr("Save Text…") : qsTr("Save As…")
                hint: root.note.localImageCount ? qsTr("Save text only (Ctrl+Shift+S)") : qsTr("Save As (Ctrl+Shift+S)")
                onClicked: root.save(true)
            }
            Tool {
                objectName: "clearPad"
                visible: !!root.pad
                enabled: !!root.pad?.hasText && !root.pad?.conflict
                text: qsTr("Clear")
                hint: qsTr("Clear Scratch Pad on all monitors")
                onClicked: {
                    root.tabs.clearError();
                    if (root.pad.flush()) {
                        confirmPad.revision = root.pad.revision;
                        confirmPad.reload = false;
                        confirmPad.open();
                    }
                }
            }
            ShellAction {
                objectName: "printDocument"
                glyph: "printer"
                hint: qsTr("Print or export PDF (Ctrl+P)")
                visible: content.width >= 500
                onClicked: printDialog.open()
            }
            Item { Layout.fillWidth: true }
            ShellAction {
                visible: content.width >= 480
                glyph: "undo-2"
                hint: qsTr("Undo (Ctrl+Z)")
                enabled: root.editor?.canUndo ?? false
                onClicked: { root.editor.undo(); root.focusEditor(); }
            }
            ShellAction {
                visible: content.width >= 480
                glyph: "redo-2"
                hint: qsTr("Redo (Ctrl+Shift+Z)")
                enabled: root.editor?.canRedo ?? false
                onClicked: { root.editor.redo(); root.focusEditor(); }
            }
            ShellAction {
                objectName: "wrap"
                glyph: "wrap-text"
                hint: qsTr("Wrap long lines")
                checked: root.coding ? root.tabs.codeAppearance.wrap : root.wordWrap
                onClicked: root.toggleWrap()
            }
            ShellAction {
                objectName: "find"
                glyph: "search"
                hint: qsTr("Find (Ctrl+F)")
                checked: root.finding
                onClicked: { if (root.finding) findBar.dismiss(true); else root.showFind(); }
            }
            ShellAction {
                objectName: "enterWriting"
                glyph: "expand"
                hint: qsTr("Distraction-free writing (F11)")
                onClicked: root.toggleWriting()
            }
            ShellAction {
                objectName: "preferences"
                glyph: "settings"
                hint: qsTr("Preferences (Ctrl+,)")
                onClicked: preferences.open()
            }
        }

        RowLayout {
            visible: !root.writing && !root.reading
            spacing: 4
            ShellAction {
                objectName: "toggleNotes"
                glyph: "panel-left"
                text: content.width >= 600 ? qsTr("Notes") : ""
                hint: qsTr("Show or hide notes (Ctrl+Shift+L)")
                checked: root.notesVisible
                onClicked: root.notesVisible ? root.hideNotes() : root.showNotes(false)
            }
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
                        ToolTip.visible: hovered && (!!tab.note.noteId || !!tab.note.fileUrl.toString())
                        ToolTip.text: tab.note.noteId
                            ? qsTr("Notes · %1").arg(root.tabs.noteSync.collections.find(c => c.id === tab.note.collection)?.label ?? "")
                            : tab.note.fileUrl.toString()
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
            ShellAction {
                objectName: "compactPrintDocument"
                glyph: "printer"
                hint: qsTr("Print or export PDF (Ctrl+P)")
                visible: content.width < 500
                onClicked: printDialog.open()
            }
            ShellAction {
                objectName: "readNote"
                glyph: "book-open"
                hint: qsTr("Read note")
                visible: root.localNote && !root.coding && !root.markdown && !root.finding
                onClicked: root.viewNote(true)
            }
            Tool {
                objectName: "toggleMarkdown"
                text: content.width < 690 ? "MD" : qsTr("Markdown")
                checked: root.markdown
                hint: qsTr("Toggle Markdown preview (F8)")
                onClicked: root.toggleMarkdown()
            }
            ShellAction {
                objectName: "toggleCode"
                glyph: "code"
                checked: root.coding
                text: content.width >= 740 ? qsTr("Code Mode") : ""
                hint: qsTr("Toggle Code Mode (F9)")
                onClicked: root.toggleCode()
            }
            ShellAction {
                objectName: "openScratchPad"
                glyph: "square-pen"
                checked: !!root.pad
                text: content.width >= 610 ? qsTr("Scratch Pad") : ""
                hint: qsTr("Open Scratch Pad (Ctrl+Shift+P)")
                onClicked: root.openScratchPad(false)
            }
            ShellAction { objectName: "newTab"; glyph: "plus"; hint: qsTr("New tab (Ctrl+N)"); onClicked: root.tabs.newTab() }
        }

        RowLayout {
            visible: root.reading
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.preferredHeight: 51
            spacing: 6
            component Divider: Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 19
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                color: ShellTheme.divider
            }
            ShellAction {
                glyph: "undo-2"
                hint: qsTr("Undo (Ctrl+Z)")
                enabled: root.editor?.canUndo ?? false
                onClicked: root.editor.undo()
            }
            ShellAction {
                glyph: "redo-2"
                hint: qsTr("Redo (Ctrl+Shift+Z)")
                enabled: root.editor?.canRedo ?? false
                onClicked: root.editor.redo()
            }
            Divider {}
            ShellAction { glyph: "heading"; hint: qsTr("Heading"); onClicked: root.formatNote("## ", "", true) }
            ShellAction { objectName: "formatBold"; glyph: "bold"; hint: qsTr("Bold"); onClicked: root.formatNote("**", "**") }
            ShellAction { glyph: "italic"; hint: qsTr("Italic"); onClicked: root.formatNote("*", "*") }
            Divider {}
            ShellAction { glyph: "list-checks"; hint: qsTr("Checklist"); onClicked: root.formatNote("- [ ] ", "", true) }
            ShellAction { glyph: "link"; hint: qsTr("Link"); onClicked: root.formatNote("[", "](https://)") }
            ShellAction {
                glyph: "image"
                hint: qsTr("Add images")
                enabled: !localImages.busy
                onClicked: imageStrip.chooseImages()
            }
            Item { Layout.fillWidth: true }
            ShellAction {
                objectName: "readingPin"
                glyph: "star"
                hint: root.metadata.pinned ? qsTr("Unpin") : qsTr("Pin")
                enabled: root.metadata.pinned !== undefined
                accent: root.metadata.pinned ? root.accent : "transparent"
                onClicked: root.tabs.pinNote(root.note.noteId, root.note.noteRevision, !root.metadata.pinned)
            }
        }
        Rectangle {
            visible: root.reading
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: ShellTheme.divider
        }
        FindBar {
            id: findBar
            Layout.fillWidth: true
            editor: root.editor
            finder: root.tabs.finder
        }

        RowLayout {
            objectName: "fastmailNoteActions"
            visible: !root.writing && !root.compactFind && root.savedNote && (root.fastmail || root.note.originalImages >= 0)
            Layout.fillWidth: true
            spacing: 4
            Label {
                visible: root.note.originalImages < 0 || content.width >= (publish.visible ? 550 : 395)
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                text: root.note.originalImages >= 0 ? qsTr("Text edits keep the original intact.")
                    : qsTr("Edits stay local until you publish a new text note.")
            }
            Tool {
                objectName: "viewOriginal"
                focusPolicy: Qt.TabFocus
                visible: root.note.originalImages >= 0
                text: qsTr("View Original")
                hint: qsTr("Preview the downloaded note with formatting and embedded images")
                onClicked: originalPreview.open()
            }
            Tool {
                objectName: "saveOriginal"
                visible: root.note.originalImages >= 0
                text: qsTr("Save Original")
                hint: qsTr("Save the untouched message with formatting and images as a new .eml file")
                onClicked: {
                    originalDialog.noteId = root.note.noteId;
                    originalDialog.revision = root.tabs.prepareNote(root.note.noteId, root.note.noteRevision);
                    if (originalDialog.revision) {
                        originalDialog.selectedFile = "";
                        originalDialog.open();
                    }
                }
            }
            ShellButton {
                id: publish
                objectName: "publishFastmail"
                visible: root.fastmail && !root.noteAccount?.disconnected
                    && root.note.syncState !== "uncertain" && (root.note.syncState === "queued" || root.note.modified)
                enabled: !root.tabs.noteSync.busy && !root.note.noteError
                text: root.note.originalImages >= 0 ? qsTr("Publish Text Copy") : qsTr("Publish to Fastmail")
                onClicked: root.tabs.noteSync.publish(root.note.noteId, root.note.noteRevision)
            }
        }

        RowLayout {
            visible: !!root.tabs.noteSync.notice
            Label {
                Layout.fillWidth: true
                text: root.tabs.noteSync.notice
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.accentText
            }
            Tool { text: "×"; hint: qsTr("Dismiss"); onClicked: root.tabs.noteSync.dismiss() }
        }

        RowLayout {
            visible: !!localImages.exportedFolder
            Label {
                objectName: "exportImagesNotice"
                Layout.fillWidth: true
                text: qsTr("Originals exported to “%1”.").arg(localImages.exportedFolder)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.accentText
            }
            Tool { text: "×"; hint: qsTr("Dismiss"); onClicked: localImages.dismissExport() }
        }

        RowLayout {
            id: feedback
            readonly property string storageError: root.pad ? root.pad.error
                : root.savedNote ? root.note.noteError : root.tabs.recoveryError
            readonly property bool recoveryFailed: !root.message && storageError.length > 0
            visible: root.message.length > 0 || recoveryFailed || root.note.originalChanged
            Label {
                objectName: "documentMessage"
                Layout.fillWidth: true
                text: root.message || feedback.storageError || qsTr("The original changed, is unavailable or has another draft. Choose Save As to keep this version.")
                textFormat: Text.PlainText
                color: root.message || feedback.storageError ? ShellTheme.error : ShellTheme.accentText
                wrapMode: Text.Wrap
            }
            Tool {
                visible: root.message.length > 0
                text: "×"
                hint: qsTr("Dismiss")
                onClicked: { root.saveWarning = ""; root.tabs.clearError(); localImages.clearError(); root.tabs.spelling.clearError(); root.appearanceError = ""; }
            }
            Tool {
                objectName: "retryRecovery"
                visible: feedback.recoveryFailed
                text: root.pad?.conflict ? qsTr("Reload") : qsTr("Retry")
                hint: root.pad?.conflict ? qsTr("Reload Scratch Pad") : qsTr("Retry saving locally")
                onClicked: {
                    if (root.pad?.conflict) {
                        confirmPad.reload = true;
                        confirmPad.open();
                    } else if (root.pad) {
                        root.pad.flush();
                    } else if (root.savedNote) {
                        root.tabs.flushNotes(root.tabs.currentIndex);
                    } else {
                        root.tabs.flushRecovery();
                    }
                    root.focusEditor();
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: root.writing && !root.coding && !root.markdown ? Math.max(0, (content.width - 780) / 2) : 0
            Layout.rightMargin: Layout.leftMargin
            color: ShellTheme.canvas
            radius: root.reading ? 0 : ControlMetrics.fieldRadius
            border.width: root.writing || root.reading ? 0 : Math.max(1, ControlMetrics.borderWidth)
            border.color: ShellTheme.outline
            Loader {
                id: preview
                readonly property bool stacked: parent.width < 670
                active: root.markdown && !root.compactNotes
                anchors.right: parent.right
                anchors.bottom: imageStrip.visible ? imageStrip.top : parent.bottom
                anchors.margins: 3
                width: stacked ? parent.width - 6 : Math.floor(parent.width / 2)
                readonly property real usable: Math.max(0, (imageStrip.visible ? imageStrip.y : parent.height) - 6)
                height: stacked ? Math.floor(usable / 2) : usable
                sourceComponent: MarkdownPreview {
                    page: root.page
                    tabs: root.tabs
                    below: preview.stacked
                    onDismiss: root.toggleMarkdown()
                    onRestoreFocus: Qt.callLater(root.focusEditor)
                    onZoomRequested: step => root.zoomBy(step)
                }
            }
            Loader {
                id: reader
                anchors.fill: parent
                active: root.reading
                sourceComponent: NoteReading {
                    tabs: root.tabs
                    editor: root.editor
                    metadata: root.metadata
                    images: localImages
                    zoom: root.zoom
                    onEdit: root.viewNote(false)
                    onEnlarge: key => imageStrip.viewImage(key)
                    onZoomRequested: step => root.zoomBy(step)
                }
            }
            StackLayout {
                visible: !root.reading
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: preview.active && !preview.stacked ? preview.left : parent.right
                anchors.bottom: preview.active && preview.stacked ? preview.top
                    : imageStrip.visible ? imageStrip.top : parent.bottom
                anchors.margins: 3
                currentIndex: root.tabs.currentIndex
                Repeater {
                    id: pages
                    model: root.tabs
                    EditorPage {
                        tabs: root.tabs
                        families: root.families
                        zoom: root.zoom
                        onZoomRequested: step => root.zoomBy(step)
                        images: localImages
                        onSpellingRequested: position => spellingMenu.present(position)
                    }
                }
            }
            LocalNoteImages {
                id: localImages
                objectName: "localNoteImages"
                anchors.fill: parent
                tabs: root.tabs
                visible: available && root.ready
                Rectangle {
                    anchors.fill: parent
                    visible: localImages.dragging
                    color: Qt.alpha(ShellTheme.card, 0.94)
                    border.color: ShellTheme.primary
                    border.width: 2
                    radius: ControlMetrics.fieldRadius
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("Drop images to add them to this note")
                        color: ShellTheme.accentText
                    }
                }
            }
            LocalImageStrip {
                id: imageStrip
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 4
                visible: !root.reading && !root.writing && localImages.available && !localImages.dragging && (!root.finding || parent.height >= 140)
                compact: parent.height < 210
                images: localImages
                onReturnToEditor: Qt.callLater(root.focusEditor)
            }
        }

        Rectangle {
            visible: root.reading
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: ShellTheme.divider
        }
        RowLayout {
            visible: root.reading
            Layout.leftMargin: 22
            Layout.rightMargin: 14
            Layout.preferredHeight: 36
            ShellGlyph { name: "check-check"; size: 15; color: ShellTheme.onSurfaceMuted }
            Label {
                Layout.fillWidth: true
                text: root.note.modified || root.note.noteError || localImages.busy ? status.text : qsTr("Saved")
                textFormat: Text.PlainText
                font.pixelSize: 12
                color: root.note.noteError ? ShellTheme.error : ShellTheme.onSurfaceMuted
                elide: Text.ElideRight
            }
            Tool {
                objectName: "editMarkdown"
                text: qsTr("Markdown")
                hint: qsTr("Edit Markdown source")
                font.pixelSize: 12
                onClicked: root.viewNote(false)
            }
        }
        RowLayout {
            visible: !root.writing && !root.reading
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            spacing: content.width < 620 ? 6 : 12
            component Status: Label { color: ShellTheme.onSurfaceMuted; font.pixelSize: 12 }
            Status { visible: !root.coding; text: root.page?.location ?? "" }
            Tool {
                objectName: "linePosition"
                visible: root.coding
                text: root.page?.location ?? ""
                hint: qsTr("Go to Line (Ctrl+G)")
                font.pixelSize: 12
                Layout.preferredHeight: 30
                onClicked: jump.open()
            }
            StatisticsBar {
                id: statistics
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                tabs: root.tabs
                editor: root.editor
                onDismissed: Qt.callLater(root.focusEditor)
            }
            Status {
                objectName: "padStatus"
                visible: !!root.pad
                color: ShellTheme.accentText
                text: root.pad?.error ? qsTr("Check storage")
                    : root.pad?.pending ? qsTr("Saving…") : qsTr("Saved locally")
            }
            Tool {
                objectName: "openNoteHistory"
                visible: root.localNote
                enabled: !localImages.busy
                Layout.preferredHeight: 30
                font.pixelSize: 12
                text: qsTr("History")
                hint: qsTr("Note version history (Ctrl+Alt+H)")
                onClicked: historyDialog.open()
            }
            Status {
                id: status
                objectName: "noteStatus"
                visible: root.savedNote
                color: root.note.noteError ? ShellTheme.error : ShellTheme.accentText
                text: localImages.exporting ? qsTr("Exporting images…")
                    : localImages.busy ? qsTr("Saving images…")
                    : root.note.modified ? (root.note.noteError ? qsTr("Unsaved") : qsTr("Saving…"))
                    : !root.note.collection ? qsTr("Saved locally")
                    : root.tabs.noteSync.collections.some(c => c.id === root.note.collection && c.disconnected) ? qsTr("Disconnected")
                    : root.note.lockedNote ? qsTr("Read-only")
                    : root.note.syncState === "uncertain" ? qsTr("Unconfirmed")
                    : root.fastmail ? (root.note.syncState === "queued" ? qsTr("Local draft") : qsTr("Fastmail"))
                    : root.note.syncState === "queued" ? qsTr("Pending sync") : qsTr("Nextcloud")
            }
            Status {
                objectName: "draftStatus"
                visible: root.note.modified && !root.savedNote
                color: ShellTheme.accentText
                text: {
                    if (!root.tabs.recoveryEnabled || root.tabs.recoveryError)
                        return qsTr("Unsaved");
                    if (root.tabs.recoveryPending)
                        return qsTr("Saving draft…");
                    return root.note.recovered ? qsTr("Recovered draft") : qsTr("Draft saved locally");
                }
            }
            Tool {
                objectName: "codeSettings"
                visible: root.coding
                Layout.preferredHeight: 30
                Layout.maximumWidth: Math.max(95, content.width * 0.3)
                font.pixelSize: 12
                text: (root.page?.language ?? "") + (content.width >= 690
                    ? (root.tabs.indentSpaces ? qsTr("  ·  Spaces %1") : qsTr("  ·  Tabs %1")).arg(root.tabs.tabWidth) : "") + "  ⌄"
                hint: qsTr("Language and indentation")
                onClicked: options.open()
            }
            ZoomReset {
                objectName: "resetZoom"
                visible: root.zoom !== 100 && content.width >= 600
            }
            Status { visible: content.width > (root.coding || root.savedNote ? 700 : 555); text: "UTF-8" }
            Status { visible: content.width > (root.coding || root.savedNote ? 700 : 555); text: root.note.lineEnding }
        }
    }
}
