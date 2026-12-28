pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root

    property bool searchOpen: false
    readonly property color accent: ShellTheme.appAccent("Emaild")
    color: ShellTheme.canvas
    Rectangle { width: 1; height: parent.height; anchors.right: parent.right; color: ShellTheme.divider }

    required property var messages
    required property var mail
    property bool canSearch: false
    readonly property bool searching: mail.searching === true
    readonly property bool results: mail.searchActive === true
    readonly property var criteria: results ? mail.searchQuery : ({})
    readonly property bool smartReady: !lifecycleBlocked && !changingFlags && mail.available
        && mail.transfer?.state !== "downloading" && (!mail.busy || searching)
    readonly property bool searchReady: canSearch && smartReady
    readonly property string smartTitle: mail.activeSmartMailbox
        ? Array.from(mail.smartMailboxes || []).find(item => item.id === mail.activeSmartMailbox)?.name || "" : ""
    readonly property string searchScope: mail.available ? JSON.stringify(Array.from(mail.profiles || [])
        .filter(item => item.syncEligible && !item.unified).map(item => item.draftScope).sort()) : ""
    onSearchScopeChanged: {
        search.clear();
        filters.close();
    }
    readonly property bool filtering: filters.visible
    signal searchRequested(var query)
    signal smartSaved(string mailboxId)
    signal endSearch()
    property string selectedMessageId: ""
    property string attachmentMessageId: ""
    property string folderName: ""
    property string role: "folder"
    property bool canInclude: false
    property bool included: false
    property bool busy: false
    property bool canManage: false
    property bool canOrganize: false
    signal organizeRequested(var ids)
    property bool snoozeReady: false
    signal snoozeRequested(string messageId, bool early)
    readonly property string focusedMessageId: list.visible && list.activeFocus && list.currentIndex >= 0
        ? rows[list.currentIndex]?.messageId || "" : ""
    property bool changingFlags: false
    property bool selecting: false
    property var selection: []
    readonly property bool canSelect: canManage && !busy && !syncing && !lifecycleBlocked
        && !changingFlags && visibleMessages.length > 0
    readonly property var visibleIds: visibleMessages.map(message => message.messageId)
    readonly property string pageKey: JSON.stringify(visibleMessages.map(row =>
        [row.messageId, row.conversationId, row.conversationContext, row.conversationTruncated]))
    property var expanded: []
    readonly property var rows: conversationRows(visibleMessages)
    // A page selection never picks up replies from another folder or a collapsed conversation.
    readonly property var pageIds: rows.filter(row => row.messageId && !row.conversationContext)
        .map(row => row.messageId)
    readonly property bool allSelected: pageIds.length > 0 && pageIds.every(id => selection.includes(id))
    property bool hasNewer: false
    property bool hasOlder: false
    property bool canFetchOlder: false
    property bool syncing: false
    property double total: -1
    property string density: "comfortable"
    property bool lifecycleBlocked: false
    property alias query: search.text
    readonly property var visibleMessages: {
        if (canSearch || results)
            return messages;
        const needle = query.trim().toLocaleLowerCase();
        return needle ? messages.filter(message => [message.senderName, message.senderAddress,
            message.subject, message.accountName, message.folderName, message.recipients,
            message.metadataOnly ? "" : message.preview].join(" ")
            .toLocaleLowerCase().includes(needle)) : messages;
    }
    signal messageSelected(string messageId)
    signal inclusionRequested(bool included)
    signal flagRequested(var ids, string action)
    signal selectionEdited()
    signal newerRequested()
    signal olderRequested()
    clip: true

    function showFilters() {
        if (searchReady)
            filters.show(Object.assign({}, criteria, {text: search.text}));
    }

    function editSmartMailbox(mailbox) {
        if (smartReady)
            filters.show(mailbox.query, mailbox);
    }

    function focusSearch() {
        searchOpen = true;
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
    }

    function submit(values) {
        if (!searchReady)
            return;
        clearSelection();
        search.text = values.text || "";
        searchRequested(values);
        focusSearch();
    }

    function finishSearch() {
        if (!searchReady)
            return;
        search.clear();
        clearSelection();
        endSearch();
    }

    // Keep the format constant and escape in both modes. During a model
    // change Qt can update the text and its format in either order.
    function emphasized(value, field, excerpt = false) {
        const literal = text => text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        if (!results)
            return literal(value);
        const terms = [criteria.text, field].filter(Boolean)
            .map(word => word.replace(/[.*+?^$()|[\]\\]/g, "\\$&"));
        if (!terms.length)
            return literal(value);
        const matches = new RegExp("(" + terms.join("|") + ")", "gi");
        // A cached excerpt can carry much more context than two lines fit.
        const offset = excerpt ? value.search(matches) : -1;
        if (offset > 24) {
            let start = offset - 16;
            if (value.charCodeAt(start) >= 0xdc00 && value.charCodeAt(start) <= 0xdfff)
                ++start;
            value = "…" + value.slice(start);
        }
        return value.split(matches).map((part, index) => index % 2
            ? "<b><u><font color='" + root.accent + "'>" + literal(part) + "</font></u></b>"
            : literal(part)).join("");
    }

    onResultsChanged: {
        clearSelection();
        if (!results)
            search.clear();
    }

    EmailSearchDialog {
        id: filters
        mail: root.mail
        ready: editing ? root.smartReady : root.searchReady
        onSubmitted: query => root.submit(query)
        onSaved: mailboxId => root.smartSaved(mailboxId)
    }

    function conversationRows(messages) {
        if (results || (!canSearch && query.trim()) || !messages.some(row => row.conversationId))
            return messages;
        const groups = new Map();
        const ordered = [];
        for (const row of messages) {
            const key = row.conversationId;
            if (!key) {
                ordered.push(row);
                continue;
            }
            if (!groups.has(key)) {
                const group = {conversationId: key, history: []};
                ordered.push(group);
                groups.set(key, group);
            }
            groups.get(key).history.push(row);
        }
        const display = [];
        for (const group of ordered) {
            if (!group.history) {
                display.push(group);
                continue;
            }
            const history = group.history;
            history.sort((a, b) => b.receivedAtUtcMs - a.receivedAtUtcMs);
            const latest = history[0];
            const people = new Set(history.map(row => row.conversationSent
                ? qsTr("You") : row.senderName || row.senderAddress || qsTr("Unknown sender")));
            const names = Array.from(people).slice(0, 3).join(", ");
            const unread = history.filter(row => row.unread).length;
            const partial = history.length > 100 || history.some(row => row.conversationTruncated);
            const summary = Object.assign(group, {
                memberIds: history.map(row => row.messageId), partial, unreadCount: unread, unread: unread > 0,
                preview: history.find(row => row.conversationPreview)?.conversationPreview || "",
                senderName: people.size > 3 ? qsTr("%1 +%2").arg(names).arg(people.size - 3) : names,
                subject: latest.subject, accountName: latest.accountName,
                receivedAtUtcMs: latest.receivedAtUtcMs, receivedLabel: latest.receivedLabel,
                flagged: history.some(row => row.flagged), opened: expanded.includes(group.conversationId)
            });
            display.push(summary);
            if (summary.opened)
                display.push(...history);
        }
        return display;
    }

    function disclose(key, open) {
        if (!key || lifecycleBlocked || changingFlags)
            return;
        const index = rows.findIndex(row => row.history && row.conversationId === key);
        if (index < 0)
            return;
        const group = rows[index];
        if (open && group.opened) {
            list.currentIndex = index + 1;
        } else {
            if (!open && selection.some(id => group.memberIds.includes(id))) {
                selection = selection.filter(id => !group.memberIds.includes(id));
                selectionEdited();
            }
            expanded = open ? expanded.concat(key) : expanded.filter(id => id !== key);
            list.currentIndex = index;
        }
        list.positionViewAtIndex(list.currentIndex, ListView.Contain);
        list.forceActiveFocus(Qt.OtherFocusReason);
    }

    function toggleConversation(index) {
        const group = rows[index];
        if (!canSelect || !group?.opened || group.partial)
            return;
        const remaining = selection.filter(id => !group.memberIds.includes(id));
        const selected = group.memberIds.every(id => selection.includes(id));
        if (!selected && remaining.length + group.memberIds.length > 100)
            return;
        selection = selected ? remaining : remaining.concat(group.memberIds);
        selecting = true;
        selectionEdited();
        list.currentIndex = index;
        list.forceActiveFocus(Qt.OtherFocusReason);
    }

    function reveal(ids) {
        const hidden = rows.filter(row => row.history && !row.opened && row.memberIds.some(id => ids.includes(id)));
        if (hidden.length)
            expanded = expanded.concat(hidden.map(row => row.conversationId));
    }

    function clearSelection() {
        selecting = false;
        selection = [];
        selectionEdited();
    }

    function toggle(index) {
        if (!canSelect || index < 0 || index >= rows.length)
            return;
        const row = rows[index];
        if (row.history) {
            if (row.opened)
                toggleConversation(index);
            else
                disclose(row.conversationId, true);
            return;
        }
        const id = row.messageId;
        if (selection.includes(id))
            selection = selection.filter(value => value !== id);
        else if (selection.length < 100)
            selection = selection.concat([id]);
        selecting = true;
        selectionEdited();
        list.currentIndex = index;
        list.forceActiveFocus(Qt.OtherFocusReason);
    }

    function selectPage() {
        if (!canSelect || !pageIds.length || pageIds.length > 100)
            return;
        selecting = true;
        selection = pageIds.slice();
        selectionEdited();
    }

    function retainFailures(ids) {
        selecting = true;
        reveal(ids);
        selection = ids;
        Qt.callLater(() => {
            if (selection !== ids)
                return;
            const index = rows.findIndex(row => row.messageId === ids[0]);
            if (index >= 0) {
                list.currentIndex = index;
                list.positionViewAtIndex(index, ListView.Contain);
            }
        });
    }

    function activate(index) {
        const row = rows[index];
        if (!row || lifecycleBlocked || changingFlags)
            return;
        if (row.history)
            disclose(row.conversationId, !row.opened);
        else if (selecting)
            toggle(index);
        else
            messageSelected(row.messageId);
    }

    function restorePosition() {
        if (selectedMessageId)
            reveal([selectedMessageId]);
        const index = rows.findIndex(message => message.messageId === selectedMessageId);
        list.currentIndex = index === -1 && rows.length ? 0 : index;
        if (index >= 0)
            list.positionViewAtIndex(index, ListView.Contain);
        else
            list.positionViewAtBeginning();
    }
    onPageKeyChanged: {
        expanded = expanded.filter(key => visibleMessages.some(message => message.conversationId === key));
        clearSelection();
        Qt.callLater(restorePosition);
    }
    onQueryChanged: clearSelection()
    onSelectedMessageIdChanged: Qt.callLater(restorePosition)
    onVisibleChanged: if (visible) Qt.callLater(restorePosition)

    component BulkAction: EmailButton {
        required property string actionName
        objectName: "emailBulk-" + actionName
        enabled: root.canSelect && root.selection.length > 0
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
        implicitHeight: 36
        horizontalPadding: 6
        onClicked: root.flagRequested(root.selection, actionName)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: 32
            ShellCheckBox {
                objectName: "emailSelectPage"
                visible: root.selecting
                enabled: root.canSelect && root.pageIds.length > 0 && root.pageIds.length <= 100
                checkState: root.allSelected ? Qt.Checked : root.selection.length ? Qt.PartiallyChecked : Qt.Unchecked
                nextCheckState: () => checkState
                Accessible.name: root.allSelected ? qsTr("Clear selection") : qsTr("Select visible messages on this page")
                Accessible.description: qsTr("Ctrl+A excludes collapsed messages and replies from outside this page.")
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered
                onClicked: {
                    if (root.allSelected) {
                        root.selection = [];
                        root.selectionEdited();
                    } else {
                        root.selectPage();
                    }
                }
            }
            Label {
                objectName: "emailMessageListTitle"
                Layout.leftMargin: root.selecting ? 0 : 11
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.selecting ? qsTr("%1 selected").arg(root.selection.length)
                    : root.results ? root.smartTitle || qsTr("Search results") : root.folderName || qsTr("Messages")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: root.selecting && root.width < 350 ? 15 : ControlMetrics.precise ? 17 : 18
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
            }
            Label {
                visible: !root.selecting && !root.searching && root.width >= 410
                readonly property double count: root.visibleMessages.filter(message => !message.conversationContext).length
                text: count === 1 ? qsTr("1 message") : qsTr("%1 messages").arg(count)
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            EmailButton {
                objectName: "emailOrganizeSelection"
                visible: root.selecting && root.canOrganize
                enabled: root.canSelect && root.selection.length > 0
                text: qsTr("Organize…")
                Accessible.name: qsTr("Organize selected messages")
                Accessible.description: qsTr("Ctrl+Shift+M")
                implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
                implicitHeight: 34
                horizontalPadding: 9
                onClicked: root.organizeRequested(root.selection)
            }
            ShellAction {
                objectName: "emailSelectMessages"
                visible: root.canManage && root.visibleMessages.length > 0
                enabled: root.canSelect
                glyph: root.selecting ? "x" : "check-check"
                hint: root.selecting ? qsTr("Cancel message selection") : qsTr("Select messages")
                onClicked: {
                    if (root.selecting)
                        root.clearSelection();
                    else
                        root.selecting = true;
                    list.forceActiveFocus(Qt.TabFocusReason);
                }
            }
            ShellAction {
                objectName: "emailSearchFilters"
                visible: root.canSearch && !root.selecting
                glyph: "list-filter"
                hint: qsTr("Search filters and history")
                enabled: root.searchReady
                onClicked: root.showFilters()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            visible: root.selecting
            BulkAction {
                actionName: "read"
                text: qsTr("Read")
                Accessible.name: qsTr("Mark selected messages as read")
            }
            BulkAction {
                actionName: "unread"
                text: qsTr("Unread")
                Accessible.name: qsTr("Mark selected messages as unread")
            }
            BulkAction {
                actionName: "star"
                text: qsTr("Star")
                Accessible.name: qsTr("Star selected messages")
            }
            BulkAction {
                actionName: "unstar"
                text: qsTr("Unstar")
                Accessible.name: qsTr("Unstar selected messages")
            }
        }
        ShellCheckBox {
            objectName: "emailIncludeInInbox"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.canInclude && !root.selecting && !root.results
            text: qsTr("Include in All Inboxes")
            enabled: !root.lifecycleBlocked && !root.syncing && !root.busy
            checked: root.included
            nextCheckState: () => root.included ? Qt.Checked : Qt.Unchecked
            Accessible.description: qsTr("Show this folder with incoming mail from all enabled accounts.")
            onClicked: root.inclusionRequested(!root.included)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            visible: !root.selectedMessageId || root.searchOpen || root.results || !!search.text
            ShellSearchField {
                id: search
                objectName: "emailMessageSearch"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                maximumLength: 256
                placeholderText: root.canSearch ? qsTr("Search mail") : qsTr("Search loaded messages")
                enabled: root.canSearch ? root.searchReady
                    : (root.messages.length > 0 || hasQuery) && !root.lifecycleBlocked && !root.changingFlags
                Accessible.name: placeholderText
                Accessible.description: root.canSearch ? qsTr("Ctrl+F. Enter searches synced mail. Down moves to results.") : ""
                Keys.onDownPressed: if (list.count && !root.searching) list.forceActiveFocus(Qt.TabFocusReason)
                Keys.onEscapePressed: event => {
                    event.accepted = !inputMethodComposing && (hasQuery || root.results || root.searchOpen);
                    if (event.accepted) {
                        if (root.results)
                            root.finishSearch();
                        else if (hasQuery)
                            clearQuery();
                        else {
                            root.searchOpen = false;
                            list.forceActiveFocus();
                        }
                    }
                }
                onTextEdited: if (!text && root.results) root.finishSearch()
                onAccepted: {
                    if (root.canSearch) {
                        if (text.trim() || root.results)
                            root.submit(Object.assign({}, root.criteria, {text: text.trim()}));
                        else
                            filters.show({});
                    } else if (list.count) {
                        root.activate(Math.max(0, list.currentIndex));
                    }
                }
            }
            EmailButton {
                objectName: "emailRunSearch"
                visible: root.canSearch && !!search.text.trim() && search.text.trim() !== root.criteria.text
                enabled: root.searchReady
                implicitWidth: 44
                horizontalPadding: 4
                text: qsTr("Go")
                Accessible.name: qsTr("Search synced mail")
                onClicked: search.accepted()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.results
            Label {
                objectName: "emailSearchScope"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.searching ? qsTr("Searching synced mail…") : filters.summary(root.criteria)
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            EmailButton {
                objectName: "emailEndSearch"
                implicitWidth: contentItem.implicitWidth + 20
                horizontalPadding: 9
                implicitHeight: 32
                text: root.searching ? qsTr("Stop") : qsTr("Done")
                Accessible.name: qsTr("Close search and return to the folder")
                enabled: root.searchReady
                onClicked: root.finishSearch()
            }
        }

        ListView {
            id: list
            objectName: "emailMessageList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            activeFocusOnTab: activeFocus || (count > 0 && !root.lifecycleBlocked)
            keyNavigationEnabled: !root.lifecycleBlocked
            clip: true
            spacing: ControlMetrics.precise ? 1 : 3
            model: root.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ShellScrollBar { id: scroll }
            Accessible.role: Accessible.List
            Accessible.name: root.results ? root.smartTitle || qsTr("Search results") : root.folderName
            Keys.onPressed: event => {
                if (root.lifecycleBlocked || root.changingFlags || currentIndex < 0 || currentIndex >= count)
                    return;
                const entry = root.rows[currentIndex];
                if (entry?.history && event.key === Qt.Key_Right)
                    root.disclose(entry.conversationId, true);
                else if (entry?.conversationId && event.key === Qt.Key_Left)
                    root.disclose(entry.conversationId, false);
                else if (event.matches(StandardKey.SelectAll) && root.canSelect)
                    root.selectPage();
                else if (event.key === Qt.Key_Escape && root.selecting)
                    root.clearSelection();
                else if (event.key === Qt.Key_Escape && root.results)
                    root.finishSearch();
                else if (event.key === Qt.Key_Up && currentIndex === 0 && root.searchReady)
                    root.focusSearch();
                else if (event.key === Qt.Key_Space && (event.modifiers & Qt.ControlModifier) && root.canSelect)
                    root.toggle(currentIndex);
                else if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key))
                    root.activate(currentIndex);
                else
                    return;
                event.accepted = true;
            }

            delegate: ShellItemDelegate {
                id: row
                required property var modelData
                required property int index
                objectName: "emailMessageRow-" + index
                readonly property bool summary: !!modelData.history
                readonly property bool childMessage: !summary && !!modelData.conversationId
                readonly property bool wholeSelected: summary && modelData.memberIds.every(id => root.selection.includes(id))
                readonly property bool selected: summary
                    ? (!modelData.opened && !root.selecting && modelData.memberIds.includes(root.selectedMessageId))
                    : root.selecting ? root.selection.includes(modelData.messageId) : root.selectedMessageId === modelData.messageId
                readonly property bool showSnooze: !root.results && !root.selecting && modelData.canSnooze === true
                readonly property bool snoozed: root.role === "snoozed" && !!modelData.snoozedUntilUtcMs
                readonly property string returnLabel: snoozed
                    ? qsTr("Returns %1").arg(ShellTime.formatDateTime(new Date(modelData.snoozedUntilUtcMs), false)) : ""
                readonly property bool sent: !root.results && !summary
                    && (childMessage ? modelData.conversationSent === true : root.role === "sent")
                readonly property bool hasAttachment: modelData.hasAttachment === true || modelData.hasAttachments === true
                    || root.attachmentMessageId === modelData.messageId
                readonly property string snippet: root.results ? modelData.searchSnippet || ""
                    : summary && !modelData.opened && !modelData.partial && root.density !== "compact" ? modelData.preview : ""
                readonly property bool addressHit: root.results && [root.criteria.text, root.criteria.sender]
                    .some(term => term && modelData.senderAddress?.toLowerCase().includes(term.toLowerCase()))
                readonly property string sender: addressHit ? modelData.senderAddress
                    : sent && modelData.recipients
                    ? qsTr("To %1").arg(modelData.recipients)
                    : modelData.senderName || modelData.senderAddress || qsTr("Unknown sender")
                readonly property string context: {
                    if (summary)
                        return [modelData.partial ? qsTr("Partial · %1 shown").arg(modelData.memberIds.length)
                            : qsTr("%1 messages").arg(modelData.memberIds.length),
                            modelData.unreadCount ? qsTr("%1 unread").arg(modelData.unreadCount) : "",
                            modelData.accountName].filter(Boolean).join(" · ");
                    const origin = childMessage ? [modelData.folderName, modelData.accountName]
                                                : [modelData.accountName, modelData.folderName];
                    return origin.concat(sent ? modelData.senderAddress : modelData.recipients).filter(Boolean).join(" · ");
                }
                readonly property string subject: modelData.subject || qsTr("No subject")
                readonly property string received: {
                    if (!modelData.receivedAtUtcMs)
                        return modelData.receivedLabel || "";
                    const date = new Date(modelData.receivedAtUtcMs);
                    return date.toDateString() === new Date().toDateString()
                        ? ShellTime.formatTime(date, false) : ShellTime.formatDate(date, "short");
                }
                readonly property color detailColor: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                anchors.left: parent ? parent.left : undefined
                width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                height: Math.max(50, details.implicitHeight + 2 * verticalPadding)
                enabled: !root.lifecycleBlocked && !root.changingFlags && (!root.selecting || root.canSelect)
                activeFocusOnTab: false
                horizontalPadding: ControlMetrics.precise ? 9 : 14
                verticalPadding: root.density === "compact" ? 5 : ControlMetrics.precise ? 7 : ControlMetrics.fluid ? 13 : 11
                Accessible.name: [summary ? (modelData.opened ? qsTr("Collapse conversation") : qsTr("Expand conversation"))
                    : modelData.unread ? qsTr("Unread") : "", context, sender, subject, snippet, received, returnLabel,
                    hasAttachment ? qsTr("Has attachment") : "", modelData.flagged ? qsTr("Starred") : ""].filter(Boolean).join(" · ")
                Accessible.selected: selected
                Accessible.description: summary ? modelData.partial
                    ? qsTr("Choose individual messages in this conversation.")
                    : qsTr("Right expands, Left collapses. Ctrl+Space selects the expanded conversation.")
                    : showSnooze ? (snoozed ? qsTr("Ctrl+Alt+S to reschedule or return now.") : qsTr("Ctrl+Alt+S to snooze.")) : ""
                Keys.onSpacePressed: event => {
                    if ((event.modifiers & Qt.ControlModifier) && root.canSelect)
                        root.toggle(index);
                    else
                        root.activate(index);
                }
                onClicked: {
                    list.currentIndex = index;
                    list.forceActiveFocus(Qt.MouseFocusReason);
                    root.activate(index);
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: root.canSelect && !root.selecting
                    onPressed: mouse => mouse.accepted = !!(mouse.modifiers & Qt.ControlModifier)
                    onClicked: root.toggle(row.index)
                }
                background: EmailHighlight {
                    selected: row.selected
                    pressed: row.down
                    hovered: row.hovered
                    focused: list.activeFocus && row.ListView.isCurrentItem
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: row.horizontalPadding
                        anchors.rightMargin: row.horizontalPadding
                        color: ShellTheme.divider
                        visible: !row.selected && row.index < list.count - 1
                        height: 1
                    }
                }
                contentItem: RowLayout {
                    id: details
                    spacing: 4
                    Item {
                        visible: row.summary || row.childMessage
                        implicitWidth: 14
                        Layout.fillHeight: true
                        Rectangle {
                            visible: row.childMessage
                            width: 2
                            height: parent.height
                            radius: 1
                            anchors.centerIn: parent
                            color: row.selected || ControlMetrics.highContrast ? root.accent : ShellTheme.outline
                        }
                        Item {
                            visible: row.summary
                            width: 12
                            height: 8
                            anchors.centerIn: parent
                            rotation: row.modelData.opened ? 0 : row.mirrored ? 90 : -90
                            Repeater {
                                model: 2
                                Rectangle {
                                    required property int index
                                    width: 7
                                    height: 2
                                    radius: 1
                                    x: index * 4.5
                                    y: 3
                                    rotation: index === 0 ? 45 : -45
                                    color: root.accent
                                }
                            }
                        }
                    }
                    ShellCheckBox {
                        objectName: "emailMessageCheck-" + row.index
                        visible: root.selecting && !row.summary
                        focusPolicy: Qt.NoFocus
                        checked: row.selected
                        Accessible.name: qsTr("Select %1").arg(row.subject)
                        onClicked: root.toggle(row.index)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Rectangle {
                                implicitWidth: 6
                                implicitHeight: 6
                                radius: 3
                                Layout.leftMargin: -11
                                visible: !!row.modelData.unread
                                color: ControlMetrics.highContrast ? ShellTheme.onSurface : root.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: root.emphasized(row.sender, root.criteria.sender)
                                textFormat: Text.StyledText
                                elide: Text.ElideRight
                                font.pixelSize: 14
                                font.weight: row.modelData.unread || row.selected ? Font.DemiBold : Font.Medium
                                color: row.selected && !ControlMetrics.highContrast ? root.accent : ShellTheme.onSurface
                            }
                            EmailIcon {
                                visible: row.hasAttachment
                                name: "attachment"
                                implicitWidth: 14
                                implicitHeight: 14
                                color: row.selected ? root.accent : row.detailColor
                            }
                            Label {
                                Layout.maximumWidth: row.width * 0.34
                                text: row.received
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: row.selected && !ControlMetrics.highContrast ? root.accent : row.detailColor
                                font.pixelSize: 12
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 5
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                objectName: "emailResultSubject-" + row.index
                                text: root.emphasized(row.subject, root.criteria.subject)
                                textFormat: Text.StyledText
                                elide: Text.ElideRight
                                color: ShellTheme.onSurface
                                font.weight: row.modelData.unread ? Font.DemiBold : Font.Normal
                            }
                            EmailIcon {
                                visible: row.modelData.flagged === true
                                name: "starred"
                                implicitWidth: 15
                                implicitHeight: 15
                                color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.warning
                            }
                        }
                        Label {
                            objectName: "emailResultSnippet-" + row.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: !!row.snippet
                            text: root.emphasized(row.snippet, "", true)
                            textFormat: Text.StyledText
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.pixelSize: 13
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: !!text && (row.summary || row.childMessage || row.modelData.metadataOnly || root.density !== "compact")
                            text: root.emphasized(row.summary || row.childMessage || row.modelData.metadataOnly
                                ? row.context : row.modelData.preview || "", root.criteria.recipient)
                            textFormat: Text.StyledText
                            elide: Text.ElideRight
                            color: row.summary && row.modelData.unread ? root.accent : row.detailColor
                            font.pixelSize: 12
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 3
                            spacing: 6
                            visible: row.snoozed
                            EmailIcon {
                                name: "snoozed"
                                color: root.accent
                                implicitWidth: 15
                                implicitHeight: 15
                            }
                            Label {
                                objectName: "emailSnoozeUntil-" + row.index
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: row.returnLabel
                                textFormat: Text.PlainText
                                color: root.accent
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            visible: row.snoozed && row.showSnooze
                            spacing: 6
                            EmailButton {
                                objectName: row.snoozed ? "emailSnooze-" + row.index : ""
                                text: qsTr("Reschedule…")
                                Accessible.description: qsTr("Change return time · Ctrl+Alt+S")
                                implicitHeight: 32
                                horizontalPadding: 10
                                enabled: root.snoozeReady
                                onClicked: root.snoozeRequested(row.modelData.messageId, false)
                            }
                            EmailButton {
                                objectName: "emailReturnNow-" + row.index
                                text: qsTr("Return now")
                                implicitHeight: 32
                                horizontalPadding: 10
                                enabled: root.snoozeReady
                                onClicked: root.snoozeRequested(row.modelData.messageId, true)
                            }
                            Item { Layout.fillWidth: true }
                        }
                        RowLayout {
                            visible: row.summary && !!row.modelData.opened && root.canManage
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: row.modelData.partial ? qsTr("Select individual messages")
                                    : row.summary ? Array.from(new Set(row.modelData.history.map(item => item.folderName)))
                                        .filter(Boolean).join(" · ") : ""
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: row.detailColor
                                font.pixelSize: 12
                            }
                            EmailButton {
                                objectName: "emailSelectConversation-" + row.index
                                visible: row.summary && !row.modelData.partial
                                enabled: root.canSelect && row.summary && (row.wholeSelected ||
                                    new Set(root.selection.concat(row.modelData.memberIds)).size <= 100)
                                text: !row.summary ? "" : row.wholeSelected ? qsTr("Deselect %1").arg(row.modelData.memberIds.length)
                                    : qsTr("Select all %1").arg(row.modelData.memberIds.length)
                                Accessible.name: row.wholeSelected ? qsTr("Deselect conversation")
                                    : qsTr("Select conversation across folders")
                                Accessible.description: qsTr("Ctrl+Space")
                                focusPolicy: Qt.NoFocus
                                horizontalPadding: 10
                                implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
                                implicitHeight: 30
                                onClicked: root.toggleConversation(row.index)
                            }
                        }
                    }
                    EmailButton {
                        id: snoozeButton
                        objectName: row.snoozed ? "" : "emailSnooze-" + row.index
                        visible: row.showSnooze && !row.snoozed
                        enabled: root.snoozeReady
                        flat: true
                        implicitWidth: 32
                        implicitHeight: 32
                        horizontalPadding: 7
                        verticalPadding: 7
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Snooze %1").arg(row.subject)
                        Accessible.description: qsTr("Ctrl+Alt+S")
                        ToolTip.text: qsTr("Snooze… (Ctrl+Alt+S)")
                        ToolTip.visible: hovered
                        ToolTip.delay: 350
                        contentItem: EmailIcon {
                            name: "snoozed"
                            color: snoozeButton.enabled ? root.accent : ShellTheme.onSurfaceDisabled
                        }
                        onClicked: {
                            list.currentIndex = row.index;
                            list.forceActiveFocus(Qt.MouseFocusReason);
                            root.snoozeRequested(row.modelData.messageId, false);
                        }
                    }
                }
            }

            Label {
                objectName: "emailEmptyFolder"
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 300)
                visible: list.count === 0
                textFormat: Text.PlainText
                text: root.searching ? qsTr("Searching…")
                    : root.results && root.mail.searchError ? qsTr("Try searching again.")
                    : root.results ? qsTr("No matches in synced mail. Try fewer filters or sync more messages.")
                    : root.query.trim() ? qsTr("No messages match this search.")
                    : root.role === "snoozed" ? qsTr("No snoozed messages. Choose the clock beside an Inbox message to bring it back later.")
                    : root.syncing ? qsTr("Syncing message headers…")
                    : root.total === 0 ? qsTr("This folder is empty.")
                    : root.canFetchOlder ? qsTr("Load older messages to look further back.")
                    : qsTr("Sync to load message headers from the server.")
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.hasNewer || root.hasOlder || root.canFetchOlder
            enabled: !root.lifecycleBlocked && !root.syncing && !root.busy
            EmailButton {
                objectName: "emailNewerMessages"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: root.hasNewer
                text: qsTr("Newer")
                Accessible.description: qsTr("Return to the previous page")
                onClicked: root.newerRequested()
            }
            EmailButton {
                objectName: "emailOlderMessages"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: root.hasOlder || root.canFetchOlder
                text: root.hasOlder ? qsTr("Older") : qsTr("Load older")
                Accessible.description: root.hasOlder ? qsTr("Show older saved messages")
                    : qsTr("Fetch older message headers from the server")
                onClicked: root.olderRequested()
            }
        }
    }
}
