pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "emailOrganization"
    required property var mail
    required property string scope
    required property var visibleIds
    required property bool ready
    required property bool available

    property bool fromReader: false
    property var targets: []
    property var choices: []
    property var destinations: []
    property bool choosingFolder: false
    property string context: ""
    property string classification: ""
    property var methods: []
    readonly property bool confirming: classification !== ""
    readonly property bool marking: classification === "junk"
    readonly property bool showingResult: resultTimer.running
    property var request: null
    property var failed: null
    property string notice: ""
    readonly property bool pending: !!request || mail.organizing === true
    readonly property bool canUndo: available && mail.canUndoOrganization === true
    readonly property bool canRetry: !!failed?.retryable && (failed.action === "undo" ? canUndo
        : failed.ids.length > 0 && failed.ids.every(id => visibleIds.includes(id)))
    readonly property var matches: {
        const query = search.text.trim().toLocaleLowerCase();
        return !choosingFolder ? choices : !query ? destinations
            : destinations.filter(folder => folder.name.toLocaleLowerCase().includes(query));
    }
    signal settled(var remaining, bool fromReader, int completed)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(430, parent ? parent.width - 28 : 430)
    height: Math.min(parent ? parent.height - 28 : 480,
        implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding + contentItem.implicitHeight)
    focus: true
    modal: true
    title: marking ? (targets.length === 1 ? qsTr("Move message to Junk?") : qsTr("Move %1 messages to Junk?").arg(targets.length))
        : confirming ? (targets.length === 1 ? qsTr("Restore message to Inbox?") : qsTr("Restore %1 messages to Inbox?").arg(targets.length))
        : choosingFolder ? qsTr("Move to folder")
        : targets.length === 1 ? qsTr("Organize message") : qsTr("Organize %1 messages").arg(targets.length)
    Timer {
        id: resultTimer
        interval: 8000
        onTriggered: root.notice = ""
    }

    function review(action, ids, reader) {
        const providers = Array.from(mail.junkMethods(ids)).sort();
        if (!providers.length || !providers.every(key => ["gmail", "fastmail", "microsoft", "move"].includes(key))) {
            close();
            failed = {error: qsTr("The account changed. Sync the mailbox and try again.")};
            return;
        }
        targets = ids.slice();
        fromReader = reader;
        classification = action;
        methods = providers;
        if (!visible)
            open();
        cancel.forceActiveFocus(Qt.TabFocusReason);
    }

    function describeMethods() {
        const lines = [];
        if (methods.includes("gmail"))
            lines.push(marking ? qsTr("Gmail applies the Spam label and removes the Inbox label.")
                : qsTr("Gmail removes the Spam label and applies the Inbox label."));
        if (methods.includes("fastmail"))
            lines.push(marking ? qsTr("Fastmail marks the mail as junk and moves it to Spam.")
                : qsTr("Fastmail marks the mail as not junk and returns it to Inbox."));
        if (methods.includes("microsoft"))
            lines.push(marking ? qsTr("Emaild reports the mail as junk to Microsoft and requests a move to Junk.")
                : qsTr("Emaild reports the mail as not junk to Microsoft and requests a move to Inbox."));
        if (methods.includes("move"))
            lines.push(marking ? qsTr("IMAP accounts only move the mail to Junk.")
                : qsTr("IMAP accounts only move the mail to Inbox."));
        return lines.join("\n\n");
    }

    function show(ids, reader, description) {
        if (!ready || visible || pending || !ids.length || !ids.every(id => visibleIds.includes(id)))
            return;
        targets = ids.slice();
        fromReader = reader;
        context = description;
        choosingFolder = false;
        const actions = Array.from(mail.organizationActions(targets));
        choices = [
            {action: "archive", role: "archive", name: qsTr("Archive")},
            {action: "restore", role: "inbox", name: qsTr("Restore to Inbox")},
            {action: "move", role: "folder", name: qsTr("Move to folder…")},
            {action: "junk", role: "junk", name: qsTr("Mark as junk…")},
            {action: "not-junk", role: "inbox", name: qsTr("Not junk — restore to Inbox…")},
            {action: "trash", role: "trash", name: qsTr("Move to Trash")}
        ].filter(row => actions.includes(row.action));
        open();
    }

    function choose(row) {
        if (!visible || !ready || !row)
            return;
        if (row.action === "junk" || row.action === "not-junk") {
            review(row.action, targets, fromReader);
            return;
        }
        if (row.action === "move") {
            destinations = Array.from(mail.moveDestinations(targets));
            search.clear();
            choosingFolder = true;
            options.currentIndex = options.count ? 0 : -1;
            search.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        const ids = targets;
        const reader = fromReader;
        close();
        submit(ids, row.action || "move", row.folderId || "", reader);
    }

    function submit(ids, action, destination, reader, reviewed = []) {
        // A refresh can change membership, rights or the destination list
        // while the dialog is open. Never substitute another folder.
        if (!ready || pending || !ids.length || !ids.every(id => visibleIds.includes(id))
                || !Array.from(mail.organizationActions(ids)).includes(action)
                || ((action === "junk" || action === "not-junk") && (!reviewed.length
                    || reviewed.join() !== Array.from(mail.junkMethods(ids)).sort().join()))
                || (action === "move" && !Array.from(mail.moveDestinations(ids)).some(row => row.folderId === destination))) {
            failed = {error: qsTr("The selection or folder changed. Sync the mailbox and try again.")};
            return;
        }
        failed = null;
        notice = "";
        resultTimer.stop();
        request = {ids, action, destination, reader, scope};
        mail.organizeMessages(ids, action, destination);
    }

    function undo() {
        if (!ready || !canUndo || pending || visible)
            return;
        failed = null;
        notice = "";
        request = {ids: [], action: "undo", reader: false, scope};
        mail.undoOrganization();
    }

    function retry() {
        if (!canRetry || !ready)
            return;
        if (failed.action === "undo")
            undo();
        else if (failed.action === "junk" || failed.action === "not-junk")
            review(failed.action, failed.ids, failed.reader);
        else
            submit(failed.ids, failed.action, failed.destination, failed.reader);
    }

    function resetSelection() {
        if (visible)
            close();
        failed = null;
    }

    onScopeChanged: {
        resetSelection();
        if (showingResult) {
            resultTimer.stop();
            notice = "";
        }
    }
    onAvailableChanged: if (!available) {
        resetSelection();
        notice = "";
    }
    onCanUndoChanged: if (!canUndo && !showingResult) notice = ""
    onVisibleIdsChanged: if (visible && !targets.every(id => visibleIds.includes(id))) close()
    onOpened: {
        if (confirming)
            cancel.forceActiveFocus(Qt.TabFocusReason);
        else
            options.forceActiveFocus(Qt.TabFocusReason);
    }
    onClosed: {
        choosingFolder = false;
        classification = "";
        methods = [];
        targets = [];
        choices = [];
        destinations = [];
        context = "";
        search.clear();
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onOrganizationFinished(action, failedIds, error, retryable, completed) {
            const job = root.request;
            if (!job || job.action !== action)
                return;
            root.request = null;
            if (!root.available || job.scope !== root.scope)
                return;
            const remaining = job.ids.filter(id => failedIds.includes(id) && root.visibleIds.includes(id));
            root.settled(remaining, job.reader, completed);
            if (completed && (action === "junk" || action === "not-junk")) {
                root.notice = action === "junk"
                    ? (completed === 1 ? qsTr("1 message moved to Junk.") : qsTr("%1 messages moved to Junk.").arg(completed))
                    : (completed === 1 ? qsTr("1 message restored to Inbox.") : qsTr("%1 messages restored to Inbox.").arg(completed));
                if (!error && !failedIds.length)
                    resultTimer.restart();
            } else if (completed && action !== "undo")
                root.notice = action === "archive"
                    ? (completed === 1 ? qsTr("1 message archived.") : qsTr("%1 messages archived.").arg(completed))
                    : action === "trash"
                    ? (completed === 1 ? qsTr("1 message moved to Trash.") : qsTr("%1 messages moved to Trash.").arg(completed))
                    : action === "restore"
                    ? (completed === 1 ? qsTr("1 message restored.") : qsTr("%1 messages restored.").arg(completed))
                    : (completed === 1 ? qsTr("1 message moved.") : qsTr("%1 messages moved.").arg(completed));
            if (error || failedIds.length)
                root.failed = {action, ids: remaining, reader: job.reader, destination: job.destination,
                    retryable, error: error || qsTr("Some changes are unconfirmed. Sync the mailbox.")};
        }
    }

    footer: RowLayout {
        spacing: ControlMetrics.panelGap
        Item { Layout.fillWidth: true }
        EmailButton {
            id: cancel
            objectName: "emailOrganizeCancel"
            Layout.topMargin: root.padding
            Layout.bottomMargin: root.padding
            Layout.rightMargin: root.confirming ? 0 : root.padding
            text: qsTr("Cancel")
            onClicked: root.reject()
        }
        EmailButton {
            objectName: "emailJunkConfirm"
            Layout.topMargin: root.padding
            Layout.bottomMargin: root.padding
            Layout.rightMargin: root.padding
            visible: root.confirming
            enabled: root.ready && root.confirming && !root.pending
            text: root.marking ? qsTr("Move to Junk") : qsTr("Restore to Inbox")
            highlighted: true
            Accessible.description: disclosure.text
            onClicked: {
                const {targets, classification, fromReader, methods} = root;
                root.close();
                root.submit(targets, classification, "", fromReader, methods);
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: ControlMetrics.panelGap
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.context
            visible: !!text
            elide: Text.ElideRight
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
        }
        ShellScrollView {
            id: details
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: disclosure.implicitHeight
            visible: root.confirming
            clip: true
            stableGutter: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                id: disclosure
                objectName: "emailJunkDisclosure"
                width: details.availableWidth
                text: root.describeMethods()
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
        }
        ShellSearchField {
            id: search
            objectName: "emailDestinationSearch"
            Layout.fillWidth: true
            visible: root.choosingFolder
            placeholderText: qsTr("Search folders")
            Accessible.name: placeholderText
            Keys.onDownPressed: if (options.count) options.forceActiveFocus(Qt.TabFocusReason)
            onAccepted: if (options.count) root.choose(root.matches[0])
        }
        Label {
            Layout.fillWidth: true
            visible: !root.confirming && !options.count
            text: root.choosingFolder ? qsTr("No matching folders.")
                : qsTr("No actions are available for this selection. Try one account or folder at a time.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        ListView {
            id: options
            objectName: "emailOrganizationOptions"
            visible: !root.confirming && count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(6, count) * 46
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.matches
            ScrollBar.vertical: ShellScrollBar { id: scroll }
            Accessible.role: Accessible.List
            Accessible.name: root.title
            Keys.onReturnPressed: root.choose(root.matches[currentIndex])
            Keys.onEnterPressed: root.choose(root.matches[currentIndex])
            Keys.onSpacePressed: root.choose(root.matches[currentIndex])
            delegate: ItemDelegate {
                id: entry
                required property int index
                required property var modelData
                width: options.width - (scroll.visible ? scroll.width : 0)
                height: 46
                objectName: "emailOrganize-" + (modelData.action || index)
                focusPolicy: Qt.NoFocus
                text: modelData.name
                Accessible.name: text
                onClicked: root.choose(modelData)
                contentItem: RowLayout {
                    spacing: 12
                    EmailIcon {
                        name: entry.modelData.role
                        color: name === "trash" || name === "junk" ? ShellTheme.error : ShellTheme.accentText
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: entry.text
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: ShellTheme.onSurface
                        font.weight: Font.Medium
                        ToolTip.visible: truncated && (entry.hovered || options.activeFocus && entry.ListView.isCurrentItem)
                        ToolTip.text: "<span>" + text.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</span>"
                    }
                }
                background: EmailHighlight {
                    selected: entry.ListView.isCurrentItem && options.activeFocus
                    hovered: entry.hovered
                    pressed: entry.down
                    focused: selected
                }
            }
        }
    }
}
