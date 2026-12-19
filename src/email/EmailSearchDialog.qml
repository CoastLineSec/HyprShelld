pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "emailSearchDialog"

    required property var mail
    required property bool ready
    property bool history: false
    property var mailbox: null
    property bool attempted: false
    readonly property bool editing: !!mailbox
    readonly property bool saving: editing || saveMailbox.checked
    readonly property bool pending: attempted && !!mail.smartMailboxBusy
    property string profileId: ""
    property string folderId: ""
    readonly property var profiles: Array.from(mail.profiles || []).filter(row => row.syncEligible && !row.unified)
    function needsFolders(id) {
        return !!id && !Array.from(mail.folders || []).some(row => row.profileId === id);
    }
    readonly property bool externalFolders: needsFolders(profileId)
    readonly property bool loadingFolders: externalFolders && mail.loadingSearchFolders === true
    readonly property var folders: foldersFor(profileId)
    readonly property bool missingScope: (!!profileId && !profiles.some(row => row.profileId === profileId))
        || (!!folderId && !folders.some(row => row.folderId === folderId))
    onProfileIdChanged: {
        if (needsFolders(profileId) && profiles.some(row => row.profileId === profileId))
            mail.loadSearchFolders(profileId);
    }
    readonly property bool hasCriteria: !!(terms.text.trim() || excluded.text.trim() || sender.text.trim() || recipient.text.trim()
        || subject.text.trim() || fromDate.text || toDate.text || unread.checked || starred.checked || attachments.checked)
    readonly property string error: externalFolders && mail.searchFoldersError ? mail.searchFoldersError
        : missingScope && !loadingFolders ? qsTr("Choose an available account and folder.")
        : !validDate(fromDate.text) || !validDate(toDate.text) ? qsTr("Use YYYY-MM-DD, starting in 1970.")
        : fromDate.text && toDate.text && toDate.text < fromDate.text ? qsTr("The end date precedes the start date.") : ""
    signal submitted(var query)
    signal saved(string mailboxId)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(536, parent ? parent.width - 24 : 536)
    height: Math.min(parent ? parent.height - 24 : 600,
        implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding
        + (history ? recent.implicitHeight : fields.implicitHeight) + 8)
    modal: true
    focus: true
    title: editing ? qsTr("Edit Smart Mailbox") : history ? qsTr("Search history") : qsTr("Search synced mail")
    closePolicy: pending ? Popup.NoAutoClose : saving ? Popup.CloseOnEscape : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onReadyChanged: if (!ready) close()
    onAboutToHide: confirm.close()
    onClosed: {
        mailbox = null;
        mailboxName.clear();
        saveMailbox.checked = false;
        attempted = false;
        populate({});
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onSmartMailboxSaved(mailboxId) {
            if (root.visible && root.attempted) {
                root.close();
                root.saved(mailboxId);
            }
        }
        function onSmartMailboxDeleted(mailboxId) {
            if (root.mailbox?.id === mailboxId)
                root.close();
        }
    }

    function validDate(value) {
        if (!value)
            return true;
        if (!/^\d{4}-\d{2}-\d{2}$/.test(value) || value < "1970-01-01")
            return false;
        const date = new Date(value + "T00:00:00Z");
        return !isNaN(date.getTime()) && date.toISOString().slice(0, 10) === value;
    }

    function foldersFor(id) {
        if (!id)
            return [];
        const local = Array.from(mail.folders || []).filter(row => row.profileId === id);
        const items = local.length ? local : Array.from(mail.searchFolders || []).filter(row => row.profileId === id);
        return items.filter(row => row.selectable !== false);
    }

    // The platform popup delegate auto-detects markup. Keep the original
    // identifiers and plain-text labels, substituting only in the menu.
    function menuName(name) {
        return (name || "").replace(/</g, "＜");
    }

    function summary(query) {
        const account = profiles.find(row => row.profileId === query.profileId);
        const selected = query.folderId && foldersFor(query.profileId).find(row => row.folderId === query.folderId);
        return [query.profileId ? account?.accountName || qsTr("Saved account") : qsTr("All accounts"),
            query.folderId ? selected?.name || qsTr("Saved folder") : "",
            query.exclude ? qsTr("Excludes “%1”").arg(query.exclude) : "",
            query.sender ? qsTr("From %1").arg(query.sender) : "",
            query.recipient ? qsTr("To %1").arg(query.recipient) : "",
            query.subject ? qsTr("Subject %1").arg(query.subject) : "",
            query.fromDate, query.toDate, query.unread ? qsTr("Unread") : "",
            query.starred ? qsTr("Starred") : "", query.attachments ? qsTr("Attachments") : "",
            query.includeBody === false ? qsTr("Headers only") : ""].filter(Boolean).join(" · ");
    }

    function populate(query) {
        profileId = query.profileId || "";
        folderId = query.folderId || "";
        terms.text = query.text || "";
        excluded.text = query.exclude || "";
        sender.text = query.sender || "";
        recipient.text = query.recipient || "";
        subject.text = query.subject || "";
        fromDate.text = query.fromDate || "";
        toDate.text = query.toDate || "";
        unread.checked = !!query.unread;
        starred.checked = !!query.starred;
        attachments.checked = !!query.attachments;
        body.checked = query.includeBody !== false;
    }

    function show(query, current = null) {
        history = false;
        mailbox = current;
        mailboxName.text = mailbox?.name || "";
        saveMailbox.checked = false;
        attempted = false;
        populate(query);
        open();
        const field = editing ? mailboxName : terms;
        field.forceActiveFocus(Qt.TabFocusReason);
        field.selectAll();
    }

    function submit() {
        if (!apply.enabled || history || confirm.visible)
            return;
        const query = {text: terms.text.trim(), sender: sender.text.trim(), recipient: recipient.text.trim(),
            subject: subject.text.trim(), fromDate: fromDate.text, toDate: toDate.text,
            profileId, folderId, unread: unread.checked, starred: starred.checked,
            attachments: attachments.checked, includeBody: body.checked};
        if (excluded.text.trim())
            query.exclude = excluded.text.trim();
        if (saving) {
            attempted = true;
            mail.saveSmartMailbox(mailbox?.id || "", mailbox?.revision || 0, mailboxName.text.trim(), query);
            return;
        }
        close();
        submitted(query);
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        font.weight: Font.Medium
        font.pixelSize: 13
    }
    component Phrase: ShellSearchField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        maximumLength: 256
        placeholderText: qsTr("Words or phrase")
        onAccepted: root.submit()
    }
    component Entry: ShellTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        maximumLength: 256
        selectByMouse: true
        implicitHeight: 40
        onAccepted: root.submit()
    }

    contentItem: ShellScrollView {
        id: scroll
        stableGutter: true
        revealFocus: true
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 0
            ColumnLayout {
                id: fields
                visible: !root.history
                enabled: !root.pending
                Layout.fillWidth: true
                spacing: 8

                ShellCheckBox {
                    id: saveMailbox
                    objectName: "emailSaveSmartMailbox"
                    visible: !root.editing && !!root.mail.saveSmartMailbox
                    text: qsTr("Save as a Smart Mailbox")
                    onClicked: if (checked) mailboxName.forceActiveFocus(Qt.TabFocusReason)
                }
                Entry {
                    id: mailboxName
                    objectName: "emailSmartMailboxName"
                    visible: root.saving
                    maximumLength: 80
                    placeholderText: qsTr("Smart Mailbox name")
                    Accessible.name: placeholderText
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.saving
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    text: qsTr("These filters stay on this device even when search history is off.")
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    uniformCellWidths: true
                    columnSpacing: 10
                    rowSpacing: 6
                    Caption { text: qsTr("Contains") }
                    Caption { text: qsTr("Doesn’t contain") }
                    Phrase {
                        id: terms
                        objectName: "emailSearchTerms"
                        Accessible.name: qsTr("Contains")
                    }
                    Phrase {
                        id: excluded
                        objectName: "emailSearchExclude"
                        Accessible.name: qsTr("Doesn’t contain")
                        Accessible.description: qsTr("Skip messages containing this phrase, ignoring case.")
                    }
                    Caption { text: qsTr("Account") }
                    Caption { text: qsTr("Folder") }
                    ShellComboBox {
                        id: accounts
                        objectName: "emailSearchAccount"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 40
                        Accessible.name: qsTr("Account")
                        textRole: "accountName"
                        model: [{accountName: qsTr("All accounts")}].concat(root.profiles.map(
                            row => ({accountName: root.menuName(row.accountName)})))
                        currentIndex: [""].concat(root.profiles.map(row => row.profileId)).indexOf(root.profileId)
                        onActivated: index => {
                            root.folderId = "";
                            root.profileId = index > 0 ? root.profiles[index - 1].profileId : "";
                        }
                    }
                    ShellComboBox {
                        id: folder
                        objectName: "emailSearchFolder"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 40
                        Accessible.name: qsTr("Folder")
                        enabled: !root.loadingFolders && (root.folders.length > 0 || !!root.folderId)
                        textRole: "name"
                        displayText: root.loadingFolders ? qsTr("Loading…") : currentText
                        model: [{name: qsTr("All folders")}].concat(root.folders.map(
                            row => ({name: root.menuName(row.name)})))
                        currentIndex: [""].concat(root.folders.map(row => row.folderId)).indexOf(root.folderId)
                        onActivated: index => root.folderId = index > 0 ? root.folders[index - 1].folderId : ""
                    }
                    Caption { text: qsTr("From") }
                    Caption { text: qsTr("To or Cc") }
                    Entry {
                        id: sender
                        objectName: "emailSearchSender"
                        Accessible.name: qsTr("From")
                        placeholderText: qsTr("Name or address")
                    }
                    Entry {
                        id: recipient
                        objectName: "emailSearchRecipient"
                        Accessible.name: qsTr("To or Cc")
                        placeholderText: qsTr("Recipient")
                    }
                    Caption { text: qsTr("Subject"); Layout.columnSpan: 2 }
                    Entry {
                        id: subject
                        objectName: "emailSearchSubject"
                        Layout.columnSpan: 2
                        Accessible.name: qsTr("Subject")
                        placeholderText: qsTr("Contains")
                    }
                    Caption { text: qsTr("Received from") }
                    Caption { text: qsTr("Through") }
                    Entry {
                        id: fromDate
                        objectName: "emailSearchFromDate"
                        maximumLength: 10
                        Accessible.name: qsTr("Received from")
                        placeholderText: qsTr("YYYY-MM-DD")
                    }
                    Entry {
                        id: toDate
                        objectName: "emailSearchToDate"
                        maximumLength: 10
                        Accessible.name: qsTr("Received through")
                        placeholderText: qsTr("YYYY-MM-DD")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ShellCheckBox { id: unread; objectName: "emailSearchUnread"; text: qsTr("Unread") }
                    ShellCheckBox { id: starred; objectName: "emailSearchStarred"; text: qsTr("Starred") }
                    ShellCheckBox { id: attachments; objectName: "emailSearchAttachments"; text: qsTr("Has attachments") }
                }
                ShellCheckBox {
                    id: body
                    objectName: "emailSearchBody"
                    text: qsTr("Include cached message text")
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    text: qsTr("Only synced headers, known attachments and message text saved on this device can match.")
                }
            }

            ColumnLayout {
                id: recent
                visible: root.history
                Layout.fillWidth: true
                spacing: 8
                ShellCheckBox {
                    id: remember
                    objectName: "emailRememberSearches"
                    text: qsTr("Remember searches for this session")
                    checked: root.mail.rememberSearches === true
                    onClicked: root.mail.rememberSearches = checked
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    text: qsTr("Keep up to 10 searches in memory. Turning this off or quitting Emaild clears the list.")
                }
                Repeater {
                    model: root.history ? root.mail.searchHistory || [] : []
                    delegate: RowLayout {
                        id: entry
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        EmailButton {
                            objectName: "emailRecentSearch-" + entry.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            readonly property string description: root.summary(entry.modelData)
                            text: [entry.modelData.text, description].filter(Boolean).join(" · ")
                            Accessible.name: qsTr("Reuse search %1").arg(text)
                            onClicked: {
                                root.populate(entry.modelData);
                                root.history = false;
                                terms.forceActiveFocus(Qt.TabFocusReason);
                            }
                        }
                        EmailButton {
                            objectName: "emailRemoveSearch-" + entry.index
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove search %1").arg(entry.index + 1)
                            onClicked: root.mail.removeSearch(entry.index)
                        }
                    }
                }
                EmailButton {
                    objectName: "emailClearSearchHistory"
                    visible: !!root.mail.searchHistory?.length
                    text: qsTr("Clear history")
                    onClicked: root.mail.clearSearchHistory()
                }
            }
        }
    }

    footer: ColumnLayout {
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: !root.history && !!text
            text: root.error || (root.attempted && root.saving ? root.mail.smartMailboxError || "" : "")
            textFormat: Text.PlainText
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            spacing: 6
            enabled: !root.pending
            component Action: EmailButton {
                implicitWidth: contentItem.implicitWidth + 22
                horizontalPadding: 10
            }
            Action {
                objectName: "emailSearchHistory"
                visible: !root.saving
                text: root.history ? qsTr("Filters") : qsTr("History")
                onClicked: {
                    root.history = !root.history;
                    if (root.history)
                        remember.forceActiveFocus(Qt.TabFocusReason);
                    else
                        terms.forceActiveFocus(Qt.TabFocusReason);
                }
            }
            Action {
                objectName: "emailDeleteSmartMailbox"
                visible: root.editing
                enabled: root.ready && !root.mail.smartMailboxBusy
                text: qsTr("Delete…")
                onClicked: confirm.open()
            }
            Item { Layout.fillWidth: true }
            Action {
                objectName: "emailResetFilters"
                visible: !root.history
                text: qsTr("Reset")
                onClicked: {
                    root.populate({});
                    terms.forceActiveFocus(Qt.TabFocusReason);
                }
            }
            Action {
                objectName: "emailCancelSearch"
                text: root.history ? qsTr("Done") : qsTr("Cancel")
                onClicked: root.close()
            }
            Action {
                id: apply
                objectName: "emailApplySearch"
                visible: !root.history
                highlighted: true
                enabled: root.ready && root.hasCriteria && !root.error && !root.loadingFolders
                    && (!root.saving || (!!mailboxName.text.trim() && !root.mail.smartMailboxBusy))
                text: root.saving ? qsTr("Save") : qsTr("Search")
                onClicked: root.submit()
            }
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailDeleteSmartMailboxDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(408, root.width - 12)
        modal: true
        focus: true
        title: qsTr("Delete Smart Mailbox?")
        closePolicy: Popup.CloseOnEscape
        onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: 16
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                color: ShellTheme.onSurface
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: qsTr("Remove “%1” and its saved filters from this device? All messages will stay in their folders.")
                    .arg(root.mailbox?.name || "")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                EmailButton {
                    id: cancel
                    objectName: "emailCancelDeleteSmartMailbox"
                    text: qsTr("Cancel")
                    onClicked: confirm.reject()
                }
                EmailButton {
                    objectName: "emailConfirmDeleteSmartMailbox"
                    text: qsTr("Delete")
                    enabled: root.ready && root.editing && !root.mail.smartMailboxBusy
                    onClicked: {
                        confirm.close();
                        root.attempted = true;
                        root.mail.deleteSmartMailbox(root.mailbox.id, root.mailbox.revision);
                    }
                }
            }
        }
    }
}
