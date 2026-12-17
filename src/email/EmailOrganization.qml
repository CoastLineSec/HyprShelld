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
    title: choosingFolder ? qsTr("Move to folder")
        : targets.length === 1 ? qsTr("Organize message") : qsTr("Organize %1 messages").arg(targets.length)
    standardButtons: Dialog.Cancel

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
            {action: "trash", role: "trash", name: qsTr("Move to Trash")}
        ].filter(row => actions.includes(row.action));
        open();
    }

    function choose(row) {
        if (!visible || !ready || !row)
            return;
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

    function submit(ids, action, destination, reader) {
        // A refresh can change membership, rights or the destination list
        // while the dialog is open. Never substitute another folder.
        if (!ready || pending || !ids.length || !ids.every(id => visibleIds.includes(id))
                || !Array.from(mail.organizationActions(ids)).includes(action)
                || (action === "move" && !Array.from(mail.moveDestinations(ids)).some(row => row.folderId === destination))) {
            failed = {error: qsTr("The selection or folder changed. Sync the mailbox and try again.")};
            return;
        }
        failed = null;
        notice = "";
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
        else
            submit(failed.ids, failed.action, failed.destination, failed.reader);
    }

    function resetSelection() {
        if (visible)
            close();
        failed = null;
    }

    onScopeChanged: resetSelection()
    onAvailableChanged: if (!available) {
        resetSelection();
        notice = "";
    }
    onCanUndoChanged: if (!canUndo) notice = ""
    onVisibleIdsChanged: if (visible && !targets.every(id => visibleIds.includes(id))) close()
    onOpened: options.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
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
            if (completed && action !== "undo")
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
            visible: !options.count
            text: root.choosingFolder ? qsTr("No matching folders.")
                : qsTr("No actions are available for this selection. Try one account or folder at a time.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        ListView {
            id: options
            objectName: "emailOrganizationOptions"
            visible: count > 0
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
                        color: name === "trash" ? ShellTheme.error : ShellTheme.accentText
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
