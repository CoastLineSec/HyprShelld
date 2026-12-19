pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "EmailRecipients.js" as Recipients

ShellAppDialog {
    id: root
    objectName: "emailRecipientPreferences"
    required property var mail
    property var contactBook: null
    required property bool lifecycleBlocked
    readonly property var accounts: Array.from(mail.profiles || []).filter(row =>
        row.syncEligible && row.draftScope && !row.unified)
    property string scope: ""
    readonly property var profile: accounts.find(row => row.draftScope === scope)
    readonly property var history: visible && mail.available && profile && scope === mail.recipientHistory?.scope
        ? mail.recipientHistory : null
    readonly property bool ready: !!history && !history.busy && !history.error && !lifecycleBlocked
    property bool changing: false
    readonly property bool saving: changing && !!history?.busy
    readonly property var recipients: ready && history.enabled
        ? Array.from(history.recipients).map(row => Recipients.parse(row)).filter(item => item.valid) : []
    readonly property var matches: {
        const query = search.text.trim().toLowerCase().normalize();
        return query ? recipients.filter(item => item.raw.toLowerCase().normalize().includes(query)) : recipients;
    }

    anchors.centerIn: parent
    width: Math.min(488, parent ? parent.width - 24 : 488)
    height: Math.min(parent ? parent.height - 24 : 704, ready && !recipients.length ? (contactBook ? 550 : 434) : 704)
    modal: true
    focus: true
    title: qsTr("Recipient suggestions")
    closePolicy: saving || confirm.visible || lifecycleBlocked ? Popup.NoAutoClose : Popup.CloseOnEscape
    onClosed: release()
    onAccountsChanged: {
        if (visible && scope && !accounts.some(row => row.draftScope === scope))
            release();
    }

    function release() {
        confirm.close();
        search.clear();
        const oldScope = scope;
        scope = "";
        if (oldScope)
            mail.releaseRecipientHistory(oldScope);
    }

    function show(profileId) {
        const row = accounts.find(item => item.profileId === profileId) || accounts[0];
        if (!row || visible || lifecycleBlocked)
            return;
        open();
        select(row.draftScope);
    }

    function select(next) {
        if (!next || next === scope || saving || !accounts.some(row => row.draftScope === next))
            return;
        release();
        scope = next;
        request("load");
    }

    function request(action, address = "") {
        if (!visible || !profile || !mail.available || lifecycleBlocked || (action !== "load" && !ready))
            return;
        changing = action !== "load";
        mail.requestRecipientHistory(scope, action, address);
    }

    function forget(entry) {
        if (entry && recipients.some(item => item.key === entry.key))
            request("forget", entry.address);
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
    }

    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: qsTr("Account")
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                objectName: "emailRecipientAccount"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 42
                Accessible.name: qsTr("Recipient history account")
                enabled: !root.saving && !root.lifecycleBlocked && root.mail.available
                    && (root.accounts.length > 1 || (!root.profile && root.accounts.length > 0))
                textRole: "name"
                valueRole: "scope"
                model: root.accounts.map(row => ({
                    name: (row.accountName || qsTr("Mail account")).replace(/</g, "＜"), scope: row.draftScope
                }))
                currentValue: root.scope
                displayText: root.profile ? currentText : qsTr("Choose an account")
                onModelChanged: if (popup?.visible) popup.close()
                onActivated: index => root.select(model[index]?.scope)
            }
        }

        RowLayout {
            visible: !!root.contactBook
            Layout.fillWidth: true
            Caption {
                text: root.contactBook?.busy ? qsTr("Waiting for Contacts…")
                    : root.contactBook?.granted ? qsTr("Contacts enabled") : qsTr("Contacts off")
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            EmailButton {
                objectName: "emailRecipientContacts"
                implicitHeight: 36
                text: root.contactBook?.granted ? qsTr("Revoke access") : qsTr("Use Contacts…")
                enabled: !!root.contactBook && !root.contactBook.busy && !root.lifecycleBlocked
                onClicked: {
                    if (root.contactBook.granted)
                        root.contactBook.revoke();
                    else
                        root.contactBook.requestAccess();
                }
            }
        }
        EmailButton {
            text: qsTr("Allow another address book…")
            visible: !!root.contactBook?.granted
            enabled: visible && !root.contactBook?.busy && !root.lifecycleBlocked
            onClicked: root.contactBook.requestAccess()
        }
        Caption {
            visible: !!root.contactBook
            text: root.contactBook?.error || (root.contactBook?.granted
                ? qsTr("Revoking access removes Contacts suggestions for this account. Clear recent recipients separately.")
                : qsTr("Approve address books for this account, or use + in a draft to pick one address without granting access."))
            color: root.contactBook?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        ShellSwitch {
            id: suggestions
            objectName: "emailRecipientEnabled"
            Layout.fillWidth: true
            text: qsTr("Remember recent recipients")
            checked: root.history?.enabled === true
            enabled: root.ready
            onClicked: root.request(checked ? "enable" : "disable")
        }
        Caption {
            text: qsTr("Emaild remembers To and Cc addresses on this device after sending. Bcc stays out of history.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }

        ShellSearchField {
            id: search
            objectName: "emailRecipientFilter"
            Layout.fillWidth: true
            visible: root.recipients.length > 0
            placeholderText: qsTr("Filter by name or address")
            Accessible.name: placeholderText
            Keys.onDownPressed: if (list.count) list.forceActiveFocus(Qt.TabFocusReason)
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width
                visible: !list.count
                Caption {
                    objectName: "emailRecipientStatus"
                    horizontalAlignment: Text.AlignHCenter
                    text: !root.profile || !root.mail.available ? qsTr("Choose an available account.")
                        : root.history?.busy ? (root.saving ? qsTr("Saving changes…") : qsTr("Loading recipients…"))
                        : root.history?.error || (!root.ready ? qsTr("Recipient history is unavailable.")
                        : !root.history.enabled ? qsTr("Recent recipients are off. Saved addresses stay hidden until you turn them back on or clear the history.")
                        : root.recipients.length ? qsTr("No matching recipients.") : qsTr("No recent recipients."))
                    wrapMode: Text.Wrap
                    color: root.history?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
                }
                EmailButton {
                    objectName: "emailRecipientRetry"
                    Layout.alignment: Qt.AlignHCenter
                    visible: !!root.profile && root.mail.available && !root.lifecycleBlocked
                        && (!root.history || !!root.history.error)
                    text: qsTr("Retry")
                    onClicked: root.request("load")
                }
            }

            ListView {
                id: list
                objectName: "emailRecipientList"
                anchors.fill: parent
                model: root.matches
                activeFocusOnTab: count > 0 || activeFocus
                keyNavigationEnabled: true
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Recent recipients")
                Accessible.description: qsTr("Use the arrow keys to select an address and Delete to remove it.")
                Keys.onDeletePressed: event => {
                    if (!event.isAutoRepeat)
                        root.forget(root.matches[currentIndex]);
                }
                ScrollBar.vertical: ShellScrollBar { id: scroll }
                delegate: EmailHighlight {
                    id: entry
                    required property int index
                    required property var modelData
                    width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                    height: 56
                    selected: ListView.isCurrentItem && list.activeFocus
                    focused: selected
                    hovered: remove.hovered
                    pressed: remove.down
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.raw

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 10
                        EmailAvatar { name: entry.modelData.label }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 2
                            Caption {
                                text: entry.modelData.label
                                font.weight: Font.Medium
                                elide: Text.ElideMiddle
                            }
                            Caption {
                                text: entry.modelData.address
                                visible: text !== entry.modelData.label
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 13
                                elide: Text.ElideMiddle
                            }
                        }
                        EmailButton {
                            id: remove
                            objectName: "emailRecipientForget-" + entry.index
                            focusPolicy: Qt.NoFocus
                            text: qsTr("Remove")
                            implicitHeight: 34
                            horizontalPadding: 10
                            Accessible.name: qsTr("Remove %1 from recent recipients").arg(entry.modelData.address)
                            onClicked: root.forget(entry.modelData)
                        }
                    }
                }
            }
        }
    }

    footer: RowLayout {
        EmailButton {
            objectName: "emailRecipientClear"
            Layout.margins: 12
            text: qsTr("Clear history…")
            enabled: root.ready && (!root.history.enabled || root.recipients.length > 0)
            onClicked: {
                confirm.scope = root.scope;
                confirm.open();
            }
        }
        Item { Layout.fillWidth: true }
        EmailButton {
            objectName: "emailRecipientDone"
            Layout.margins: 12
            text: qsTr("Done")
            highlighted: true
            enabled: !root.saving && !root.lifecycleBlocked
            onClicked: root.close()
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailRecipientClearDialog"
        property string scope: ""
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(400, parent ? parent.width - 24 : 400)
        modal: true
        focus: true
        title: visible ? qsTr("Clear recipient history?") : ""
        onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
        closePolicy: Popup.CloseOnEscape
        contentItem: Label {
            text: !confirm.visible ? "" : qsTr("Remove recent recipients for %1 on this device? Your messages and Contacts stay in place.")
                .arg(root.profile?.accountName || qsTr("this account"))
            color: ShellTheme.onSurface
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            EmailButton {
                id: cancel
                objectName: "emailRecipientCancelClear"
                Layout.margins: 12
                text: qsTr("Cancel")
                onClicked: confirm.close()
            }
            EmailButton {
                objectName: "emailRecipientConfirmClear"
                Layout.margins: 12
                text: qsTr("Clear history")
                enabled: root.ready && confirm.scope === root.scope
                onClicked: {
                    confirm.close();
                    root.request("clear");
                }
            }
        }
    }
}
