pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "emailMailboxOptionsDialog"

    required property var mail
    required property bool lifecycleBlocked
    readonly property var accounts: Array.from(mail.profiles || []).filter(row =>
        row.syncEligible && row.draftScope && !row.unified)
    property string scope: ""
    readonly property var profile: accounts.find(row => row.draftScope === scope)
    property var original: null
    property string slot: "auto"
    property int limit: 64
    property int folderIndex: -1
    property var changes: ({})
    readonly property var limits: [16, 64, 128, 256, 512]
    readonly property var folders: Array.from(original?.folders || [])
    readonly property var folder: folders[folderIndex]
    readonly property var folderEdits: {
        const edits = Object.assign({}, changes);
        if (folder) {
            const id = folder.folderId;
            if (aliasField.text.trim() === folder.alias && muted.checked === folder.muted)
                delete edits[id];
            else
                edits[id] = {folderId: id, alias: aliasField.text.trim(), muted: muted.checked};
        }
        return edits;
    }
    readonly property int start: quiet.checked ? minutes(quietStart.text) : -1
    readonly property int end: quiet.checked ? minutes(quietEnd.text) : -1
    readonly property string colorChoice: slot === "custom" ? customColor.text.trim() : slot
    readonly property bool dirty: !!original && (colorChoice !== original.colorSlot || limit !== original.cacheLimit
        || clearCache.checked || start !== original.quietStart || end !== original.quietEnd
        || Object.keys(folderEdits).length > 0)
    readonly property bool busy: mail.mailboxOptionsBusy === true
    readonly property bool ready: !!profile && mail.available && !lifecycleBlocked && !busy
    readonly property bool lowering: !!original && limit < original.cacheLimit
    readonly property string problem: !original ? ""
        : slot === "custom" && !/^#[0-9a-fA-F]{6}$/.test(colorChoice) ? qsTr("Use a color such as #2675CD.")
        : quiet.checked && (start < 0 || end < 0) ? qsTr("Enter both times in 24-hour format, such as 21:30.")
        : quiet.checked && start === end ? qsTr("Choose different start and end times.") : ""

    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 24 : 520)
    height: Math.min(parent ? parent.height - 24 : 690,
        implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding + fields.implicitHeight + 8)
    modal: true
    focus: true
    title: qsTr("Mailbox options")
    closePolicy: Popup.NoAutoClose
    onClosed: {
        confirm.close();
        scope = "";
        resetFields();
        if (mail.requestMailboxOptions)
            mail.requestMailboxOptions("");
    }
    onAccountsChanged: if (visible && scope && !accounts.some(row => row.draftScope === scope)) close()
    onReadyChanged: if (ready) receive()

    function show(profileId) {
        const row = accounts.find(item => item.profileId === profileId) || accounts[0];
        if (!row || visible || lifecycleBlocked || busy)
            return;
        open();
        load(row.draftScope);
    }

    function resetFields() {
        original = null;
        changes = {};
        folderIndex = -1;
        aliasField.clear();
        muted.checked = false;
        clearCache.checked = false;
        customColor.clear();
        quiet.checked = false;
        quietStart.clear();
        quietEnd.clear();
    }

    function load(next) {
        if (!next || dirty || lifecycleBlocked || busy || !accounts.some(row => row.draftScope === next))
            return;
        resetFields();
        scope = next;
        mail.requestMailboxOptions(scope);
        receive();
    }

    function receive() {
        const row = mail.mailboxOptions;
        if (!visible || !ready || original || !row || mail.mailboxOptionsError
                || row.scope !== scope || row.profileId !== profile.profileId)
            return;
        slot = row.colorSlot.startsWith("#") ? "custom" : row.colorSlot;
        customColor.text = slot === "custom" ? row.colorSlot : ShellTheme.primary.toString();
        limit = row.cacheLimit;
        quiet.checked = row.quietStart >= 0;
        quietStart.text = time(quiet.checked ? row.quietStart : 1320);
        quietEnd.text = time(quiet.checked ? row.quietEnd : 420);
        original = row;
        if (folders.length)
            selectFolder(0);
    }

    function selectFolder(index) {
        if (!folders[index] || index === folderIndex)
            return;
        changes = folderEdits;
        folderIndex = index;
        const values = changes[folder.folderId] || folder;
        aliasField.text = values.alias;
        muted.checked = values.muted;
    }

    function time(value) {
        return String(Math.floor(value / 60)).padStart(2, "0") + ":" + String(value % 60).padStart(2, "0");
    }

    function minutes(value) {
        return /^([01][0-9]|2[0-3]):[0-5][0-9]$/.test(value)
            ? Number(value.slice(0, 2)) * 60 + Number(value.slice(3)) : -2;
    }

    function cancel() {
        if (busy || lifecycleBlocked)
            return;
        if (dirty)
            confirm.ask("discard");
        else
            close();
    }

    function save() {
        if (!ready || !dirty || problem)
            return;
        mail.saveMailboxOptions(scope, original.revision, {
            colorSlot: colorChoice, cacheLimit: limit, clearCache: clearCache.checked,
            quietStart: start, quietEnd: end, folders: Object.values(folderEdits)
        });
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onMailboxOptionsChanged() { root.receive(); }
        function onMailboxOptionsSaved() { if (root.visible) root.close(); }
    }

    component Caption: Label {
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        font.weight: Font.DemiBold
    }
    component Hint: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }
    component Choice: ShellComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: 40
    }
    component Entry: ShellTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: 40
        selectByMouse: true
        Accessible.name: placeholderText
    }

    contentItem: ShellScrollView {
        id: scroll
        stableGutter: true
        revealFocus: true
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: fields
            width: scroll.availableWidth
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Caption { text: qsTr("Account") }
                Choice {
                    id: accountMenu
                    objectName: "emailMailboxAccount"
                    Accessible.name: qsTr("Account for mailbox options")
                    enabled: root.ready && root.accounts.length > 1 && !root.dirty
                    model: root.accounts.map(row => row.accountName.replace(/</g, "＜"))
                    currentIndex: root.accounts.findIndex(row => row.draftScope === root.scope)
                    onActivated: index => root.load(root.accounts[index]?.draftScope)
                }
            }
            Hint {
                visible: !root.original
                text: root.busy ? qsTr("Loading mailbox options…") : qsTr("Mailbox options are unavailable.")
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: !!root.original
                enabled: root.ready
                spacing: 8

                Caption { text: qsTr("Account color") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: [
                            {id: "auto", name: qsTr("Auto")},
                            {id: "primary", name: qsTr("Primary"), tint: ShellTheme.primary},
                            {id: "companion", name: qsTr("Companion"), tint: ShellTheme.companion},
                            {id: "secondary", name: qsTr("Secondary"), tint: ShellTheme.secondary},
                            {id: "tertiary", name: qsTr("Tertiary"), tint: ShellTheme.tertiary},
                            {id: "custom", name: qsTr("Custom")}
                        ]
                        EmailButton {
                            id: swatch
                            required property var modelData
                            objectName: "emailMailboxColor-" + modelData.id
                            Layout.fillWidth: !modelData.tint
                            Layout.minimumWidth: modelData.tint ? 38 : 60
                            implicitWidth: modelData.tint ? 38 : 86
                            implicitHeight: 38
                            horizontalPadding: 5
                            highlighted: root.slot === modelData.id
                            text: modelData.tint ? "" : modelData.name
                            Accessible.name: modelData.name
                            Accessible.role: Accessible.RadioButton
                            Accessible.checked: highlighted
                            ToolTip.text: modelData.name
                            ToolTip.visible: hovered && !!modelData.tint
                            onClicked: {
                                root.slot = modelData.id;
                                if (root.slot === "custom")
                                    customColor.forceActiveFocus(Qt.TabFocusReason);
                            }
                            Rectangle {
                                anchors.centerIn: parent
                                visible: !!swatch.modelData.tint
                                width: 20
                                height: 20
                                radius: 10
                                color: swatch.modelData.tint || "transparent"
                                border.color: swatch.highlighted ? ShellTheme.primaryForeground : ShellTheme.outline
                                border.width: swatch.highlighted ? 2 : 1
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.slot === "custom"
                    Entry {
                        id: customColor
                        objectName: "emailMailboxColorHex"
                        maximumLength: 7
                        placeholderText: qsTr("Custom color (#RRGGBB)")
                    }
                    Rectangle {
                        implicitWidth: 36
                        implicitHeight: 36
                        radius: ControlMetrics.fieldRadius
                        color: /^#[0-9a-fA-F]{6}$/.test(root.colorChoice) ? root.colorChoice : "transparent"
                        border.color: ShellTheme.outline
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 12
                    Caption { text: qsTr("Server folder") }
                    Choice {
                        id: folderMenu
                        objectName: "emailMailboxFolder"
                        enabled: !!root.folder
                        Accessible.name: qsTr("Server folder")
                        model: root.folders.map(row => row.name.replace(/</g, "＜"))
                        currentIndex: root.folderIndex
                        displayText: root.folder ? currentText : qsTr("Sync to load folders")
                        onActivated: index => root.selectFolder(index)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: !!root.folder
                    Entry {
                        id: aliasField
                        objectName: "emailMailboxAlias"
                        maximumLength: 80
                        placeholderText: qsTr("Local name (optional)")
                    }
                    ShellCheckBox {
                        id: muted
                        objectName: "emailMailboxMuted"
                        text: qsTr("Mute this folder")
                    }
                }
                Hint { text: qsTr("Local names and notification settings stay on this device.") }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    ShellCheckBox {
                        id: quiet
                        objectName: "emailMailboxQuiet"
                        text: qsTr("Quiet hours")
                    }
                    Entry {
                        id: quietStart
                        objectName: "emailMailboxQuietStart"
                        enabled: quiet.checked
                        maximumLength: 5
                        placeholderText: qsTr("Start")
                    }
                    Caption { text: qsTr("to") }
                    Entry {
                        id: quietEnd
                        objectName: "emailMailboxQuietEnd"
                        enabled: quiet.checked
                        maximumLength: 5
                        placeholderText: qsTr("End")
                    }
                }
                Hint { text: qsTr("Pause new mail alerts in local time (HH:mm). Sync continues.") }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 12
                    Caption { text: qsTr("Offline cache") }
                    Choice {
                        id: cacheLimit
                        objectName: "emailMailboxLimit"
                        Accessible.name: qsTr("Offline cache limit")
                        model: root.limits.map(count => qsTr("%1 messages").arg(count))
                        currentIndex: root.limits.indexOf(root.limit)
                        onActivated: index => root.limit = root.limits[index]
                    }
                }
                ShellCheckBox {
                    id: clearCache
                    objectName: "emailMailboxClearCache"
                    text: qsTr("Clear cached messages on save")
                }
                Hint {
                    text: qsTr("Cached here · %1 of %2 messages. Clearing removes offline text and attachment lists. Headers and server mail stay in place.")
                        .arg(root.original?.cachedCount || 0).arg(root.original?.cacheLimit || 0)
                }
            }
        }
    }

    footer: ColumnLayout {
        Hint {
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: !!text
            text: root.problem || root.mail.mailboxOptionsError || (root.lowering ? qsTr("A lower limit can remove offline copies.") : "")
            color: root.problem || root.mail.mailboxOptionsError ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 12
            EmailButton {
                objectName: "emailMailboxRetry"
                visible: !root.busy && (!root.original || !!root.mail.mailboxOptionsError)
                text: root.original ? qsTr("Reload") : qsTr("Retry")
                enabled: root.ready
                onClicked: root.dirty ? confirm.ask("reload") : root.load(root.scope)
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailMailboxCancel"
                text: qsTr("Cancel")
                enabled: !root.busy && !root.lifecycleBlocked
                onClicked: root.cancel()
            }
            EmailButton {
                objectName: "emailMailboxSave"
                text: root.busy && root.original ? qsTr("Saving…") : qsTr("Save")
                highlighted: true
                enabled: root.ready && root.dirty && !root.problem
                onClicked: {
                    if (root.lowering || clearCache.checked)
                        confirm.ask("save");
                    else
                        root.save();
                }
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible && !root.busy && !root.lifecycleBlocked && !confirm.visible
            && !accountMenu.popup.visible && !folderMenu.popup.visible && !cacheLimit.popup.visible
        onActivated: root.cancel()
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailMailboxConfirm"
        property string action: ""
        function ask(next) {
            action = next;
            open();
        }
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(408, root.width - 12)
        modal: true
        focus: true
        title: action === "reload" ? qsTr("Discard changes and reload?")
            : action === "discard" ? qsTr("Discard changes?") : clearCache.checked
            ? qsTr("Clear offline copies?") : qsTr("Lower the cache limit?")
        closePolicy: Popup.CloseOnEscape
        onOpened: keep.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: 16
            Hint {
                color: ShellTheme.onSurface
                text: confirm.action !== "save" ? qsTr("This account’s unsaved changes will be lost.")
                    : clearCache.checked ? qsTr("Saving removes all cached message bodies and attachment lists for this account. You can download them again while online.")
                    : qsTr("Saving keeps up to %1 messages offline for this account. Extra cached copies will be removed.").arg(root.limit)
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                EmailButton {
                    id: keep
                    objectName: "emailMailboxConfirmCancel"
                    text: qsTr("Cancel")
                    onClicked: confirm.reject()
                }
                EmailButton {
                    objectName: "emailMailboxConfirmAction"
                    text: confirm.action === "reload" ? qsTr("Reload") : confirm.action === "discard" ? qsTr("Discard") : qsTr("Save")
                    enabled: !root.lifecycleBlocked && !root.busy
                    onClicked: {
                        confirm.close();
                        if (confirm.action === "reload") {
                            root.resetFields();
                            root.load(root.scope);
                        } else if (confirm.action === "discard")
                            root.close();
                        else
                            root.save();
                    }
                }
            }
        }
    }
}
