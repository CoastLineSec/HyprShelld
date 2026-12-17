pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: root

    required property var messages
    required property var mail
    property bool canSearch: false
    readonly property bool searching: mail.searching === true
    readonly property bool results: mail.searchActive === true
    readonly property var criteria: results ? mail.searchQuery : ({})
    readonly property bool searchReady: canSearch && !lifecycleBlocked && !changingFlags && mail.available
        && mail.transfer?.state !== "downloading" && (!mail.busy || searching)
    readonly property string searchScope: mail.available ? JSON.stringify(Array.from(mail.profiles || [])
        .filter(item => item.syncEligible && !item.unified).map(item => item.draftScope).sort()) : ""
    onSearchScopeChanged: {
        search.clear();
        filters.close();
    }
    readonly property bool filtering: filters.visible
    signal searchRequested(var query)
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
    property bool changingFlags: false
    property bool selecting: false
    property var selection: []
    readonly property bool canSelect: canManage && !busy && !syncing && !lifecycleBlocked
        && !changingFlags && visibleMessages.length > 0
    readonly property var visibleIds: visibleMessages.map(message => message.messageId)
    readonly property string pageKey: JSON.stringify(visibleIds)
    readonly property bool allSelected: selection.length > 0 && selection.length === visibleIds.length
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

    function focusSearch() {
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
            ? "<b><u><font color='" + ShellTheme.accentText + "'>" + literal(part) + "</font></u></b>"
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
        ready: root.searchReady
        onSubmitted: query => root.submit(query)
    }

    function clearSelection() {
        selecting = false;
        selection = [];
        selectionEdited();
    }

    function toggle(index) {
        if (!canSelect || index < 0 || index >= visibleIds.length)
            return;
        const id = visibleIds[index];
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
        if (!canSelect || visibleIds.length > 100)
            return;
        selecting = true;
        selection = visibleIds.slice();
        selectionEdited();
    }

    function retainFailures(ids) {
        selecting = true;
        selection = ids;
        Qt.callLater(() => {
            if (selection !== ids)
                return;
            const index = visibleIds.indexOf(ids[0]);
            if (index >= 0) {
                list.currentIndex = index;
                list.positionViewAtIndex(index, ListView.Contain);
            }
        });
    }

    function activate(index) {
        if (root.selecting)
            root.toggle(index);
        else if (!root.lifecycleBlocked && !root.changingFlags)
            root.messageSelected(visibleIds[index]);
    }

    function restorePosition() {
        const index = visibleMessages.findIndex(message => message.messageId === selectedMessageId);
        list.currentIndex = Math.max(-1, index === -1 && visibleMessages.length ? 0 : index);
        if (index >= 0)
            list.positionViewAtIndex(index, ListView.Contain);
        else
            list.positionViewAtBeginning();
    }
    onPageKeyChanged: {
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
        anchors.margins: ControlMetrics.precise ? 9 : 13
        spacing: ControlMetrics.panelGap

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: 32
            ShellCheckBox {
                objectName: "emailSelectPage"
                visible: root.selecting
                enabled: root.canSelect && root.visibleIds.length <= 100
                checkState: root.allSelected ? Qt.Checked : root.selection.length ? Qt.PartiallyChecked : Qt.Unchecked
                nextCheckState: () => checkState
                Accessible.name: root.allSelected ? qsTr("Clear selection") : qsTr("Select all visible messages")
                Accessible.description: qsTr("Ctrl+A selects this page")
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
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.selecting ? qsTr("%1 selected").arg(root.selection.length)
                    : root.results ? qsTr("Search results") : root.folderName || qsTr("Messages")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: root.selecting && root.width < 350 ? 15 : ControlMetrics.precise ? 17 : 20
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
            }
            Label {
                visible: !root.selecting && !root.searching
                readonly property double count: root.visibleMessages.length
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
            EmailButton {
                objectName: "emailSelectMessages"
                visible: root.canManage && root.visibleMessages.length > 0
                enabled: root.canSelect
                text: root.selecting ? qsTr("Cancel") : qsTr("Select")
                Accessible.name: root.selecting ? qsTr("Cancel message selection") : qsTr("Select messages")
                implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
                implicitHeight: 34
                horizontalPadding: 10
                onClicked: {
                    if (root.selecting)
                        root.clearSelection();
                    else
                        root.selecting = true;
                    list.forceActiveFocus(Qt.TabFocusReason);
                }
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
                    event.accepted = !inputMethodComposing && (hasQuery || root.results);
                    if (event.accepted) {
                        if (root.results)
                            root.finishSearch();
                        else
                            clearQuery();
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
            EmailButton {
                objectName: "emailSearchFilters"
                visible: root.canSearch
                enabled: root.searchReady
                implicitWidth: contentItem.implicitWidth + 20
                horizontalPadding: 9
                text: qsTr("Filters…")
                Accessible.name: qsTr("Search filters and history")
                onClicked: root.showFilters()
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
            model: root.visibleMessages
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ShellScrollBar { id: scroll }
            Accessible.role: Accessible.List
            Accessible.name: root.results ? qsTr("Search results") : root.folderName
            Keys.onPressed: event => {
                if (root.lifecycleBlocked || root.changingFlags || currentIndex < 0 || currentIndex >= count)
                    return;
                if (event.matches(StandardKey.SelectAll) && root.canSelect)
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
                readonly property bool selected: root.selecting ? root.selection.includes(modelData.messageId)
                    : root.selectedMessageId === modelData.messageId
                readonly property bool hasAttachment: modelData.hasAttachment === true || modelData.hasAttachments === true
                    || root.attachmentMessageId === modelData.messageId
                readonly property string snippet: root.results ? modelData.searchSnippet || "" : ""
                readonly property bool addressHit: root.results && [root.criteria.text, root.criteria.sender]
                    .some(term => term && modelData.senderAddress?.toLowerCase().includes(term.toLowerCase()))
                readonly property string sender: addressHit ? modelData.senderAddress
                    : !root.results && root.role === "sent" && modelData.recipients
                    ? qsTr("To %1").arg(modelData.recipients)
                    : modelData.senderName || modelData.senderAddress || qsTr("Unknown sender")
                readonly property string context: [modelData.accountName, modelData.folderName,
                    !root.results && root.role === "sent" ? modelData.senderAddress : modelData.recipients].filter(Boolean).join(" · ")
                readonly property string subject: modelData.subject || qsTr("No subject")
                readonly property string received: {
                    if (!modelData.receivedAtUtcMs)
                        return modelData.receivedLabel || "";
                    const date = new Date(modelData.receivedAtUtcMs);
                    return date.toDateString() === new Date().toDateString()
                        ? ShellTime.formatTime(date, false) : ShellTime.formatDate(date, "short");
                }
                readonly property color detailColor: selected || ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                anchors.left: parent ? parent.left : undefined
                width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                height: Math.max(50, details.implicitHeight + 2 * verticalPadding)
                enabled: !root.lifecycleBlocked && !root.changingFlags && (!root.selecting || root.canSelect)
                activeFocusOnTab: false
                horizontalPadding: ControlMetrics.precise ? 8 : 10
                verticalPadding: root.density === "compact" ? 5 : ControlMetrics.precise ? 7 : ControlMetrics.fluid ? 11 : 9
                Accessible.name: [modelData.unread ? qsTr("Unread") : "", context, sender, subject, snippet, received,
                    hasAttachment ? qsTr("Has attachment") : "", modelData.flagged ? qsTr("Starred") : ""].filter(Boolean).join(" · ")
                Accessible.selected: selected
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
                }
                contentItem: RowLayout {
                    id: details
                    spacing: 4
                    ShellCheckBox {
                        objectName: "emailMessageCheck-" + row.index
                        visible: root.selecting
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
                                implicitWidth: 8
                                implicitHeight: 8
                                radius: 4
                                visible: !!row.modelData.unread
                                color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.accentText
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: root.emphasized(row.sender, root.criteria.sender)
                                textFormat: Text.StyledText
                                elide: Text.ElideRight
                                font.pixelSize: 14
                                font.weight: row.modelData.unread ? Font.Bold : Font.Medium
                                color: ShellTheme.onSurface
                            }
                            Label {
                                Layout.maximumWidth: row.width * 0.34
                                text: row.received
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: row.detailColor
                                font.pixelSize: 11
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
                                visible: row.hasAttachment
                                name: "attachment"
                                implicitWidth: 14
                                implicitHeight: 14
                                color: row.detailColor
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
                            visible: !!text && (row.modelData.metadataOnly || root.density !== "compact")
                            text: root.emphasized(row.modelData.metadataOnly ? row.context : row.modelData.preview || "", root.criteria.recipient)
                            textFormat: Text.StyledText
                            elide: Text.ElideRight
                            color: row.detailColor
                            font.pixelSize: 12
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
