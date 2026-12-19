pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    required property var mail
    property var contactBook: null
    required property var profile
    required property bool lifecycleBlocked
    property bool previewOpen: false
    required property bool compactRows
    readonly property string scope: profile.draftScope || ""
    readonly property bool available: !!scope && mail.available && !lifecycleBlocked
    readonly property bool editing: editor.active
    readonly property EmailComposer composer: editor.item as EmailComposer
    readonly property bool templatesOpen: templates.visible
    readonly property bool sortOpen: order.popup.visible
    readonly property bool unsavedChanges: templates.dirty || !!templates.pending || (!!composer && composer.unsavedChanges)
    property var rows: []
    property bool more: false
    property int offset: 0
    property string pending: ""
    property string error: ""
    property bool refreshQueued: false
    property var session: null
    readonly property bool querying: available && !previewOpen && !templatesOpen && !editing && (!pending || pending === "list")
    readonly property bool ready: querying && !pending && !debounce.running
    readonly property bool filtered: !!search.text.trim() || recoveredFilter.checked || attachmentFilter.checked
    readonly property bool confirmingDiscard: confirm.visible
    readonly property bool discarding: pending === "discardMany"
    readonly property bool small: height < 445
    property bool initialized: false
    property bool selecting: false
    property var selected: ({})
    readonly property int selectedCount: Object.keys(selected).length
    property string returnId: ""
    property int returnIndex: -1
    signal closeRequested()
    signal outboxRequested()

    function finishAndClose() {
        if (composer)
            composer.finish(true);
    }

    function clearSelection() {
        selecting = false;
        selected = {};
    }

    function toggle(index) {
        if (!ready || index < 0 || index >= rows.length)
            return;
        list.currentIndex = index;
        selecting = true;
        const row = rows[index];
        const next = Object.assign({}, selected);
        if (next[row.draftId])
            delete next[row.draftId];
        else
            next[row.draftId] = row.revision;
        selected = next;
    }

    function pressSpace(index, modifiers) {
        if (selecting || modifiers & Qt.ControlModifier)
            toggle(index);
        else
            openDraft(index);
    }

    function selectPage() {
        if (!ready || !rows.length)
            return;
        selecting = true;
        const next = {};
        for (const row of rows)
            next[row.draftId] = row.revision;
        selected = next;
    }

    function askDiscard() {
        if (!ready || !selectedCount || confirm.visible)
            return;
        confirm.scope = scope;
        confirm.revisions = selected;
        confirm.open();
    }

    function changeQuery(delayed) {
        if (!initialized)
            return;
        clearSelection();
        returnId = "";
        returnIndex = -1;
        offset = 0;
        rows = [];
        more = false;
        error = "";
        // Invalidate an earlier request even if it finishes before the debounce.
        refreshQueued = !!pending;
        if (delayed)
            debounce.restart();
        else {
            debounce.stop();
            reload();
        }
    }

    function loadPage(start) {
        if (!ready)
            return;
        clearSelection();
        offset = start;
        reload();
    }

    function reload() {
        if (!visible || editing || previewOpen || templatesOpen || !available || debounce.running || confirm.visible)
            return;
        if (pending) {
            refreshQueued = true;
            return;
        }
        error = "";
        pending = "list";
        mail.requestDraft("list", scope, {offset, search: search.text.trim(),
            recovered: recoveredFilter.checked, attachments: attachmentFilter.checked,
            created: order.currentIndex === 1});
    }

    function showPage(result) {
        if (!result.drafts.length && offset > 0) {
            loadPage(Math.max(0, offset - 50));
            return;
        }
        rows = result.drafts;
        more = result.hasMore;
        // Only a visible, unchanged revision can stay checked after a reload.
        const retained = {};
        for (const row of rows) {
            if (selected[row.draftId] === row.revision)
                retained[row.draftId] = row.revision;
        }
        selected = retained;
        const index = rows.findIndex(row => row.draftId === returnId);
        list.currentIndex = index >= 0 ? index : Math.min(Math.max(0, returnIndex), rows.length - 1);
        if (returnIndex >= 0 && rows.length) {
            list.positionViewAtIndex(list.currentIndex, ListView.Contain);
            list.forceActiveFocus(Qt.TabFocusReason);
        } else {
            list.positionViewAtBeginning();
            if (returnIndex >= 0)
                search.forceActiveFocus(Qt.TabFocusReason);
        }
        returnId = "";
        returnIndex = -1;
    }

    function openDraft(index) {
        if (!ready || index < 0 || index >= rows.length)
            return;
        error = "";
        list.currentIndex = index;
        pending = "get";
        mail.requestDraft("get", scope, {draftId: rows[index].draftId});
    }

    function newDraft() {
        return {draftId: mail.newDraftId(), revision: "0"};
    }

    function begin(draft) {
        if (editing || !available || pending)
            return;
        if (draft.revision === "0" && mail.attachmentStore)
            mail.attachmentStore.begin(scope, draft.draftId);
        if (draft.contact) {
            if (!mail.attachmentStore?.attachContact(scope, draft.draftId, draft.contact)) {
                error = qsTr("Could not attach this contact. Review it in Contacts and try again.");
                return;
            }
            delete draft.contact;
        }
        session = {scope, account: profile.accountName, draft};
        editor.active = true;
    }

    Timer {
        id: debounce
        interval: 200
        onTriggered: root.reload()
    }

    Shortcut {
        sequences: [StandardKey.Find]
        enabled: root.visible && root.querying && !confirm.visible
        onActivated: {
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        }
    }

    function resetQuery() {
        if (!initialized)
            return;
        initialized = false;
        confirm.close();
        search.text = "";
        recoveredFilter.checked = false;
        attachmentFilter.checked = false;
        order.currentIndex = 0;
        initialized = true;
        changeQuery(false);
    }
    onScopeChanged: resetQuery()
    onAvailableChanged: {
        if (available)
            Qt.callLater(reload);
        else
            resetQuery();
    }
    onVisibleChanged: {
        if (visible)
            Qt.callLater(reload);
        else if (initialized)
            confirm.close();
    }
    Component.onCompleted: {
        initialized = true;
        Qt.callLater(reload);
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onDraftFinished(operation, scope, result, error) {
            if (operation !== root.pending)
                return;
            root.pending = "";
            const stale = root.refreshQueued && operation !== "discardMany";
            root.refreshQueued = false;
            if (stale || scope !== root.scope || !root.available || !root.visible) {
                if (operation === "get" && root.mail.attachmentStore)
                    root.mail.attachmentStore.clear();
                root.reload();
                return;
            }
            if (operation === "discardMany") {
                root.clearSelection();
                root.rows = [];
                root.more = false;
                if (!error) {
                    Qt.callLater(root.reload);
                    return;
                }
            }
            root.error = error;
            if (error) {
                if (operation === "list") {
                    root.clearSelection();
                    root.rows = [];
                    root.more = false;
                }
                return;
            }
            if (operation === "get")
                root.begin(result);
            else
                root.showPage(result);
        }
    }

    component DraftButton: EmailButton {
        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
        implicitHeight: root.small ? 36 : 42
        horizontalPadding: root.width < 540 ? 10 : 14
    }

    ShellSectionBackground {
        anchors.fill: parent
        visible: !root.editing
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: root.small ? 10 : ControlMetrics.precise ? 13 : 18
            spacing: root.small ? 6 : ControlMetrics.panelGap + 3

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        elide: Text.ElideRight
                        text: qsTr("Local drafts")
                        color: ShellTheme.onSurface
                        font.pixelSize: ControlMetrics.precise ? 19 : 23
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.profile.accountName || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.onSurfaceMuted
                    }
                }
                DraftButton {
                    objectName: "emailDraftSelect"
                    text: root.selecting ? qsTr("Cancel") : qsTr("Select")
                    enabled: root.ready && (root.selecting || root.rows.length > 0)
                    onClicked: {
                        if (root.selecting)
                            root.clearSelection();
                        else
                            root.selecting = true;
                    }
                }
                DraftButton {
                    id: discardSelected
                    objectName: "emailDraftDiscardSelected"
                    visible: root.selecting
                    enabled: root.ready && root.selectedCount > 0
                    text: root.discarding ? qsTr("Discarding…") : qsTr("Discard (%1)").arg(root.selectedCount)
                    onClicked: root.askDiscard()
                }
                DraftButton {
                    id: templateButton
                    objectName: "emailDraftTemplates"
                    visible: !root.selecting
                    enabled: root.ready
                    text: qsTr("Templates")
                    onClicked: templates.browse()
                }
                DraftButton {
                    id: compose
                    objectName: "emailCompose"
                    visible: !root.selecting
                    highlighted: true
                    text: qsTr("New draft")
                    Accessible.description: qsTr("New message · Ctrl+N")
                    enabled: root.ready
                    onClicked: root.begin(root.newDraft())
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 760 ? 2 : 1
                rowSpacing: root.small ? 4 : 8
                columnSpacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ShellSearchField {
                        id: search
                        objectName: "emailDraftSearch"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 100
                        placeholderText: width < 340 ? qsTr("Search drafts") : qsTr("Subject, recipient or filename")
                        Accessible.name: qsTr("Search drafts by subject, recipient or attachment name")
                        maximumLength: 256
                        enabled: root.querying
                        onTextChanged: root.changeQuery(true)
                        Keys.onDownPressed: if (list.count) list.forceActiveFocus(Qt.TabFocusReason)
                        onAccepted: {
                            if (debounce.running) {
                                debounce.stop();
                                root.reload();
                            } else if (list.count) {
                                list.forceActiveFocus(Qt.TabFocusReason);
                            }
                        }
                    }
                    ShellComboBox {
                        id: order
                        objectName: "emailDraftSort"
                        implicitHeight: 44
                        Layout.preferredWidth: 158
                        model: [qsTr("Last modified"), qsTr("Date created")]
                        Accessible.name: qsTr("Order drafts, newest first")
                        enabled: root.querying
                        onActivated: root.changeQuery(false)
                    }
                }
                RowLayout {
                    spacing: 6
                    DraftButton {
                        id: recoveredFilter
                        objectName: "emailDraftRecovered"
                        text: qsTr("Recovered")
                        enabled: root.querying
                        checkable: true
                        onClicked: root.changeQuery(false)
                    }
                    DraftButton {
                        id: attachmentFilter
                        objectName: "emailDraftAttachments"
                        text: qsTr("Attachments")
                        enabled: root.querying
                        checkable: true
                        onClicked: root.changeQuery(false)
                    }
                    DraftButton {
                        objectName: "emailDraftSelectPage"
                        visible: root.selecting
                        enabled: root.ready && root.rows.length > 0
                        text: root.selectedCount === root.rows.length ? qsTr("Clear page") : qsTr("Select page")
                        onClicked: {
                            if (root.selectedCount === root.rows.length)
                                root.selected = {};
                            else
                                root.selectPage();
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !!root.error || !root.available
                Label {
                    objectName: "emailDraftError"
                    Layout.fillWidth: true
                    text: root.error || qsTr("Local drafts are unavailable. Check the account and reload its status.")
                    textFormat: Text.PlainText
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                }
                EmailButton {
                    text: qsTr("Retry")
                    visible: root.available
                    enabled: !root.pending
                    onClicked: root.reload()
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width
                    visible: !root.rows.length && !root.error && root.available && parent.height >= 24
                    spacing: 12
                    EmailIcon {
                        Layout.alignment: Qt.AlignHCenter
                        visible: !root.small
                        name: "drafts"
                        color: ShellTheme.accentText
                        implicitWidth: 36
                        implicitHeight: 36
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.pending || debounce.running ? qsTr("Loading drafts…")
                            : root.filtered ? qsTr("No matching drafts") : qsTr("No local drafts")
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                }
                ListView {
                    id: list
                    objectName: "emailDraftList"
                    anchors.fill: parent
                    clip: true
                    spacing: ControlMetrics.panelGap
                    model: root.rows
                    enabled: root.ready
                    activeFocusOnTab: count > 0 || activeFocus
                    keyNavigationEnabled: true
                    boundsBehavior: Flickable.StopAtBounds
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Local drafts")
                    ScrollBar.vertical: ShellScrollBar { id: scroll }
                    Keys.onPressed: event => {
                        if (event.matches(StandardKey.SelectAll))
                            root.selectPage();
                        else if (event.key === Qt.Key_Escape && root.selecting)
                            root.clearSelection();
                        else if (event.key === Qt.Key_Delete && root.selectedCount)
                            root.askDiscard();
                        else if (event.key === Qt.Key_Space)
                            root.pressSpace(currentIndex, event.modifiers);
                        else if ([Qt.Key_Return, Qt.Key_Enter].includes(event.key))
                            root.openDraft(currentIndex);
                        else
                            return;
                        event.accepted = true;
                    }
                    delegate: ShellItemDelegate {
                        id: row
                        required property var modelData
                        required property int index
                        objectName: "emailDraftRow-" + index
                        anchors.left: parent ? parent.left : undefined
                        width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                        height: details.implicitHeight + 2 * verticalPadding
                        activeFocusOnTab: false
                        verticalPadding: root.compactRows ? 6 : 12
                        horizontalPadding: 10
                        Accessible.name: [subject.text, recipient.text, stamp.text,
                            modelData.attachmentCount ? qsTr("Attachments: %1").arg(modelData.attachmentCount) : "",
                            modelData.interrupted ? recovered.text : ""].filter(Boolean).join(" · ")
                        readonly property bool marked: root.selected[modelData.draftId] === modelData.revision
                        Accessible.selected: marked
                        onClicked: root.openDraft(index)
                        Keys.onSpacePressed: event => root.pressSpace(index, event.modifiers)
                        background: EmailHighlight {
                            selected: row.marked
                            hovered: row.hovered
                            pressed: row.down
                            focused: list.activeFocus && row.ListView.isCurrentItem
                        }
                        contentItem: RowLayout {
                            id: details
                            spacing: root.width < 550 ? 6 : 14
                            ShellCheckBox {
                                objectName: "emailDraftCheck-" + row.index
                                visible: root.selecting
                                checked: row.marked
                                focusPolicy: Qt.NoFocus
                                Accessible.name: qsTr("Select %1").arg(subject.text)
                                onClicked: {
                                    root.toggle(row.index);
                                    list.forceActiveFocus(Qt.MouseFocusReason);
                                }
                            }
                            EmailIcon {
                                name: "drafts"
                                visible: !root.selecting && !root.compactRows
                                color: row.modelData.interrupted ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 4
                                Label {
                                    id: subject
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: row.modelData.subject || qsTr("No subject")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    id: recipient
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: row.modelData.to || qsTr("No recipient")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: ShellTheme.onSurfaceMuted
                                }
                            }
                            RowLayout {
                                visible: !!row.modelData.attachmentCount
                                spacing: 4
                                EmailIcon { name: "attachment" }
                                Label {
                                    id: attachmentLabel
                                    text: row.modelData.attachmentCount ? String(row.modelData.attachmentCount) : ""
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 13
                                }
                            }
                            ColumnLayout {
                                spacing: 4
                                Label {
                                    id: stamp
                                    Layout.alignment: Qt.AlignRight
                                    text: ShellTime.formatDateTime(new Date(order.currentIndex === 1
                                        ? row.modelData.createdUtcMs : row.modelData.updatedUtcMs), false)
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 12
                                }
                                Label {
                                    id: recovered
                                    Layout.alignment: Qt.AlignRight
                                    visible: !!row.modelData.interrupted
                                    text: qsTr("Recovered")
                                    color: ShellTheme.accentText
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: root.offset > 0 || root.more
                Layout.fillWidth: true
                EmailButton {
                    objectName: "emailDraftPrevious"
                    text: qsTr("Previous")
                    enabled: root.ready && root.offset > 0
                    onClicked: root.loadPage(Math.max(0, root.offset - 50))
                }
                Item { Layout.fillWidth: true }
                EmailButton {
                    objectName: "emailDraftNext"
                    text: qsTr("Next")
                    enabled: root.ready && root.more
                    onClicked: root.loadPage(root.offset + root.rows.length)
                }
            }
            Label {
                Layout.fillWidth: true
                visible: !root.small
                text: root.profile.sendingProvider
                    ? qsTr("Drafts stay on this device. Review and send from the Outbox.")
                    : qsTr("Drafts stay on this device. Sending is unavailable for this account.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailDraftDiscardConfirm"
        property string scope
        property var revisions: ({})
        readonly property int count: Object.keys(revisions).length
        anchors.centerIn: parent
        width: Math.max(300, Math.min(420, root.width - 20))
        title: !visible ? "" : count === 1 ? qsTr("Discard this draft?")
            : qsTr("Discard %1 drafts?").arg(count)
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        contentItem: Label {
            text: confirm.visible
                ? qsTr("This permanently removes the selected drafts from %1, including their autosaves and attached copies. Original files stay on your device.").arg(root.profile.accountName || "")
                : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
        }
        onOpened: standardButton(Dialog.Cancel).forceActiveFocus(Qt.TabFocusReason)
        onDiscarded: {
            if (root.visible && root.ready && scope === root.scope && count > 0) {
                root.pending = "discardMany";
                root.mail.requestDraft("discardMany", scope, {revisions});
            }
        }
        onClosed: {
            revisions = {};
            if (discardSelected.visible && discardSelected.enabled)
                discardSelected.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    EmailTemplates {
        id: templates
        mail: root.mail
        available: root.available && root.visible
        scope: root.scope
        account: root.profile.accountName || ""
        onChosen: (subject, plainBody) => root.begin({draftId: root.mail.newDraftId(),
            revision: "0", fresh: "template", subject, plainBody})
    }

    Loader {
        id: editor
        anchors.fill: parent
        active: false
        focus: active
        sourceComponent: EmailComposer {
            contactBook: root.contactBook
            mail: root.mail
            session: root.session
            profile: root.scope === session.scope ? root.profile : null
            available: root.available && root.scope === session.scope
            lifecycleBlocked: root.lifecycleBlocked
            templateOpen: root.templatesOpen
            onTemplateRequested: (subject, plainBody) => templates.copyText(subject, plainBody)
            onOutboxRequested: {
                root.mail.releaseRecipientHistory(session.scope);
                editor.active = false;
                if (root.mail.attachmentStore)
                    root.mail.attachmentStore.clear();
                root.session = null;
                root.clearSelection();
                root.rows = [];
                root.outboxRequested();
            }
            onFinished: closeWindow => {
                if (root.scope === session.scope && session.draft.revision !== "0") {
                    root.returnId = draftId;
                    root.returnIndex = list.currentIndex;
                    if (root.selected[draftId]) {
                        const next = Object.assign({}, root.selected);
                        next[draftId] = revision;
                        root.selected = next;
                    }
                }
                root.mail.releaseRecipientHistory(session.scope);
                editor.active = false;
                if (root.mail.attachmentStore)
                    root.mail.attachmentStore.clear();
                root.session = null;
                if (closeWindow)
                    root.closeRequested();
                else {
                    if (root.returnIndex < 0)
                        compose.forceActiveFocus(Qt.TabFocusReason);
                    root.reload();
                }
            }
        }
    }
}
