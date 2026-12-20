pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Layouts
import HyprShelld.UI

EmailButton {
    id: root

    required property var engine
    required property T.TextField subject
    required property T.TextArea body
    required property bool locked
    readonly property bool busy: dialog.visible || menu.visible
    readonly property bool composing: subject.inputMethodComposing || body.inputMethodComposing
    readonly property string language: engine?.ready ? engine.language : ""
    readonly property var languages: engine?.languages ?? []
    readonly property int count: subjectIssues.length + bodyIssues.length
    readonly property var focusedEditor: subject.activeFocus ? subject : body.activeFocus ? body : null
    readonly property var atCaret: {
        if (!focusedEditor)
            return null;
        const cursor = focusedEditor.cursorPosition;
        const issues = focusedEditor === subject ? subjectIssues : bodyIssues;
        return issues.find(row => row.start <= cursor && row.start + row.length >= cursor) ?? null;
    }
    readonly property bool checking: delay.running || checkRequest !== 0
    property var subjectIssues: []
    property var bodyIssues: []
    property var ignored: []
    property bool partial: false
    property bool failed: false
    property bool reviewPending: false
    property int checkRequest: 0
    property int suggestionRequest: 0
    property int addRequest: 0
    property var suggestions: []
    property var targetIssue: null
    property var targetEditor: null
    property string notice: ""

    objectName: "emailSpellingButton"
    visible: !!engine
    enabled: !locked && !composing
    text: count ? qsTr("Spelling · %1").arg(count) : qsTr("Spelling")
    Accessible.description: qsTr("Choose a dictionary or press F7 to check spelling")
    onClicked: dialog.open()
    onLockedChanged: {
        if (locked) {
            menu.close();
            dialog.close();
        }
        schedule();
    }
    onComposingChanged: schedule()
    onLanguageChanged: {
        ignored = [];
        notice = "";
        schedule();
    }
    Component.onCompleted: schedule()

    function schedule() {
        delay.stop();
        checkRequest = 0;
        reviewPending = false;
        subjectIssues = [];
        bodyIssues = [];
        partial = false;
        failed = false;
        if (menu.visible)
            menu.close();
        if (!locked && !composing && language && (subject.length || body.length))
            delay.restart();
    }

    function current() {
        return !locked && !composing && targetEditor && targetIssue
            && targetEditor.text.slice(targetIssue.start, targetIssue.start + targetIssue.length) === targetIssue.word;
    }

    function showIssue(editor, issue) {
        if (!enabled || !language || busy || !issue)
            return;
        targetEditor = editor;
        targetIssue = issue;
        if (!current())
            return;
        editor.forceActiveFocus();
        editor.select(issue.start, issue.start + issue.length);
        suggestions = [];
        suggestionRequest = engine.suggest(issue.word);
        const rect = editor.positionToRectangle(issue.start);
        const offsetX = editor === subject ? subject.leftPadding : 0;
        const offsetY = editor === subject ? subject.topPadding : 0;
        menu.popup(editor, rect.x + offsetX, rect.y + rect.height + offsetY);
    }

    function nextIssue() {
        if (checking || addRequest) {
            reviewPending = true;
            return;
        }
        if (!count) {
            dialog.open();
            return;
        }
        const first = focusedEditor ?? subject;
        const second = first === body ? subject : body;
        const issues = first === body ? bodyIssues : subjectIssues;
        const other = second === body ? bodyIssues : subjectIssues;
        const position = focusedEditor ? first.cursorPosition : 0;
        const next = issues.find(row => row.start + row.length > position);
        if (next || !other.length)
            showIssue(first, next || issues[0]);
        else
            showIssue(second, other[0]);
    }

    function replaceWith(replacement) {
        if (!current() || !suggestions.includes(replacement))
            return;
        const editor = targetEditor;
        const issue = targetIssue;
        editor.forceActiveFocus();
        editor.select(issue.start, issue.start + issue.length);
        if (editor === body) {
            body.cursorSelection.text = replacement;
        } else {
            subject.remove(issue.start, issue.start + issue.length);
            subject.insert(issue.start, replacement);
        }
        editor.cursorPosition = issue.start + replacement.length;
    }

    function languageLabel(tag) {
        const locale = Qt.locale(tag);
        const name = locale.nativeLanguageName;
        return name && name !== "C" ? name + " · " + tag : tag;
    }

    Timer {
        id: delay
        interval: 300
        onTriggered: root.checkRequest = root.engine.check(root.subject.text, root.body.text)
    }
    Connections {
        target: root.subject
        function onTextChanged() { root.schedule(); }
    }
    Connections {
        target: root.body
        function onTextChanged() { root.schedule(); }
    }
    Connections {
        target: root.engine
        function onChecked(request, titles, messages, partial, failed) {
            if (!request || request !== root.checkRequest)
                return;
            root.checkRequest = 0;
            root.partial = partial;
            root.failed = failed;
            const include = issue => !root.ignored.includes(issue.word);
            root.subjectIssues = titles.filter(include);
            root.bodyIssues = messages.filter(include);
            if (root.reviewPending) {
                root.reviewPending = false;
                root.nextIssue();
            }
        }
        function onSuggested(request, choices) {
            if (request !== root.suggestionRequest || !menu.visible || !root.current())
                return;
            root.suggestionRequest = 0;
            root.suggestions = choices;
            if (choices.length) {
                menu.currentIndex = 1;
                menu.itemAt(1).forceActiveFocus(Qt.TabFocusReason);
            }
        }
        function onAdded(request, ok) {
            if (request !== root.addRequest)
                return;
            root.addRequest = 0;
            root.notice = ok ? "" : qsTr("Couldn’t save the word to your personal dictionary.");
            const review = root.reviewPending;
            root.schedule();
            root.reviewPending = review;
            if (!ok && !root.locked)
                dialog.open();
        }
    }

    EmailSpellingMarks {
        // TextInput reports positions relative to its content, TextEdit to the control.
        editor: root.subject
        anchors.leftMargin: root.subject.leftPadding
        anchors.topMargin: root.subject.topPadding
        anchors.rightMargin: root.subject.rightPadding
        issues: root.subjectIssues
        onRequested: issue => root.showIssue(root.subject, issue)
    }
    EmailSpellingMarks {
        editor: root.body
        issues: root.bodyIssues
        onRequested: issue => root.showIssue(root.body, issue)
    }

    Shortcut {
        sequence: "F7"
        enabled: root.visible && root.enabled && !root.busy
        onActivated: root.nextIssue()
    }
    Shortcut {
        sequences: ["Shift+F10", "Menu"]
        enabled: root.visible && root.enabled && !root.busy && !!root.atCaret
        onActivated: root.showIssue(root.focusedEditor, root.atCaret)
    }

    component Choice: MenuItem {
        id: choice
        implicitHeight: 38
        horizontalPadding: 12
        Accessible.name: text
        contentItem: Label {
            text: choice.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: choice.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
            verticalAlignment: Text.AlignVCenter
        }
        background: EmailHighlight {
            selected: choice.highlighted
            hovered: choice.hovered
            pressed: choice.down
            focused: choice.visualFocus
        }
    }

    Menu {
        id: menu
        objectName: "emailSpellingMenu"
        popupType: Popup.Item
        modal: true
        margins: 8
        width: 272
        padding: 6
        background: ShellSectionBackground {}
        onClosed: root.suggestionRequest = 0
        Choice {
            enabled: false
            text: root.suggestionRequest ? qsTr("Finding suggestions…")
                : !root.suggestions.length ? qsTr("No suggestions") : root.targetIssue?.word ?? ""
        }
        Instantiator {
            model: root.suggestions
            onObjectAdded: (index, item) => menu.insertItem(index + 1, item)
            onObjectRemoved: (index, item) => menu.removeItem(item)
            delegate: Choice {
                required property string modelData
                required property int index
                objectName: "emailSpellingSuggestion" + index
                text: modelData
                onTriggered: root.replaceWith(modelData)
            }
        }
        MenuSeparator {}
        Choice {
            objectName: "emailSpellingIgnore"
            text: qsTr("Ignore in this draft")
            enabled: !root.suggestionRequest
            onTriggered: {
                if (!root.current())
                    return;
                const word = root.targetIssue.word;
                root.ignored = root.ignored.concat([word]);
                root.subjectIssues = root.subjectIssues.filter(issue => issue.word !== word);
                root.bodyIssues = root.bodyIssues.filter(issue => issue.word !== word);
            }
        }
        Choice {
            objectName: "emailSpellingAdd"
            text: qsTr("Add to personal dictionary")
            enabled: !root.addRequest && !root.suggestionRequest
            onTriggered: {
                if (root.current())
                    root.addRequest = root.engine.add(root.targetIssue.word);
            }
        }
    }

    ShellAppDialog {
        id: dialog
        objectName: "emailSpellingDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(410, parent ? parent.width - 24 : 410)
        title: qsTr("Spelling")
        modal: true
        focus: true
        standardButtons: Dialog.Close
        onOpened: if (picker.enabled) picker.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                text: qsTr("Dictionary")
                font.weight: Font.Medium
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                id: picker
                objectName: "emailSpellingLanguage"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: qsTr("Spelling dictionary")
                enabled: !!root.engine?.ready && root.languages.length > 0
                model: [qsTr("Off")].concat(Array.from(root.languages).map(root.languageLabel))
                currentIndex: root.languages.indexOf(root.language) + 1
                onActivated: index => root.engine.choose(index ? root.languages[index - 1] : "")
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
                color: root.notice || root.failed || root.engine?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
                textFormat: Text.PlainText
                text: root.notice || root.engine?.error || (!root.engine?.ready ? qsTr("Loading dictionaries…")
                    : !root.languages.length ? qsTr("Install a local spelling dictionary and reopen Emaild to check your writing.")
                    : !root.language ? qsTr("Choose a language to check the subject and message on this device.")
                    : root.failed ? qsTr("Spelling is unavailable. Try another dictionary.")
                    : root.checking ? qsTr("Checking spelling…")
                    : root.partial ? qsTr("Only part of this long message was checked.")
                    : !root.count ? qsTr("No spelling issues found.")
                    : qsTr("Right-click an underlined word or press F7 to review suggestions."))
            }
            EmailButton {
                Layout.fillWidth: true
                visible: root.count > 0
                text: qsTr("Review spelling · %1").arg(root.count)
                highlighted: true
                onClicked: {
                    dialog.close();
                    Qt.callLater(root.nextIssue);
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.WordWrap
                font.pixelSize: 13
                text: qsTr("Checking stays on this device. Words you add are saved in your personal Enchant dictionary for this language.")
            }
        }
    }
}
