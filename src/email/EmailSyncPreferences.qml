pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var mail
    required property bool editable
    property string selectedScope: ""
    property var changes: ({})
    readonly property bool dirty: Object.keys(changes).length > 0
    readonly property var accounts: Array.from(mail.profiles || []).filter(row =>
        row.syncEligible && !row.unified && row.draftScope)
    readonly property var profile: accounts.find(row => row.draftScope === selectedScope) || accounts[0]
    readonly property bool allowed: !!profile?.backgroundEnabled
    readonly property bool scheduleReady: allowed && intervals.includes(profile.syncInterval)
    readonly property var waiting: accounts.find(row => row.backgroundEnabled && changes[row.draftScope]
        && !intervals.includes(row.syncInterval))
    readonly property var draft: scheduleReady ? (changes[profile.draftScope] || profile) : ({})
    readonly property int interval: draft.syncInterval || 0
    readonly property bool automatic: interval > 0
    readonly property var intervals: [0, 5, 15, 30, 60]
    spacing: 8

    function reset(profileId) {
        changes = {};
        selectedScope = (accounts.find(row => row.profileId === profileId) || accounts[0])?.draftScope || "";
    }

    function forget(scope) {
        const pending = Object.assign({}, changes);
        delete pending[scope];
        changes = pending;
    }

    function update(minutes, metered, battery) {
        if (!scheduleReady || !editable || !intervals.includes(minutes))
            return;
        const allowMetered = minutes > 0 && metered;
        const pauseOnBattery = minutes > 0 && battery;
        if (minutes === (profile.syncInterval || 0) && allowMetered === !!profile.allowMetered
                && pauseOnBattery === !!profile.pauseOnBattery) {
            forget(profile.draftScope);
            return;
        }
        const pending = Object.assign({}, changes);
        pending[profile.draftScope] = {syncInterval: minutes, allowMetered, pauseOnBattery};
        changes = pending;
    }

    function status() {
        if (!profile)
            return qsTr("Enable an email account in Online Accounts to set up background sync.");
        if (!allowed)
            return qsTr("In Online Accounts, allow Emaild to run in the background for this account. Then choose a check interval here.");
        if (!scheduleReady)
            return qsTr("The schedule is unavailable. Retry to load this account’s settings.");
        if (changes[profile.draftScope])
            return automatic ? qsTr("Save to apply the new schedule.") : qsTr("Save to turn off automatic checks.");
        switch (profile.backgroundState) {
        case "checking": return qsTr("Checking for new mail…");
        case "scheduled": return qsTr("Automatic checks scheduled");
        case "offline": return qsTr("Waiting for a network connection");
        case "metered": return qsTr("Waiting for an unmetered network");
        case "unknown-network": return qsTr("Waiting for network cost information");
        case "battery": return qsTr("Paused on battery power");
        case "low-battery": return qsTr("Paused while the battery is low");
        case "power-saver": return qsTr("Paused while Power Saver is on");
        case "retrying": return qsTr("Check failed. Emaild will try again.");
        case "needs-attention": return qsTr("Check failed. Review access in Online Accounts.");
        case "sleeping": return qsTr("Waiting for the computer to wake up");
        case "suspended": return qsTr("Background sync is paused for Emaild.");
        default: return qsTr("Use Sync inbox to check for new mail.");
        }
    }

    GridLayout {
        Layout.fillWidth: true
        visible: !!root.profile
        columns: 2
        columnSpacing: 16
        rowSpacing: 8

        Label {
            text: qsTr("Account")
            color: ShellTheme.onSurface
        }
        ShellComboBox {
            objectName: "emailSyncAccount"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 44
            enabled: root.editable && root.accounts.length > 1
            Accessible.name: qsTr("Email account")
            textRole: "name"
            valueRole: "scope"
            model: root.accounts.map(row => ({
                name: (row.accountName || qsTr("Mail account")).replace(/</g, "＜"), scope: row.draftScope
            }))
            currentValue: root.profile?.draftScope || ""
            onModelChanged: if (popup?.visible) popup.close()
            onActivated: index => {
                if (model[index])
                    root.selectedScope = model[index].scope;
            }
        }

        Label {
            visible: root.scheduleReady
            text: qsTr("Check mail")
            color: ShellTheme.onSurface
        }
        ShellComboBox {
            objectName: "emailSyncInterval"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 44
            visible: root.scheduleReady
            enabled: root.editable && root.scheduleReady
            Accessible.name: qsTr("Check for new mail")
            model: [qsTr("Manual"), qsTr("Every 5 minutes"), qsTr("Every 15 minutes"),
                    qsTr("Every 30 minutes"), qsTr("Every hour")]
            currentIndex: root.scheduleReady ? root.intervals.indexOf(root.interval) : -1
            onActivated: index => root.update(root.intervals[index], !!root.draft.allowMetered, !!root.draft.pauseOnBattery)
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: statusFields.implicitHeight + 24
        radius: ControlMetrics.fieldRadius
        color: ShellTheme.infoContainer
        border.color: ShellTheme.infoOutline

        ColumnLayout {
            id: statusFields
            anchors.fill: parent
            anchors.margins: 12
            spacing: 4

            Label {
                objectName: "emailSyncStatus"
                Layout.fillWidth: true
                text: root.status()
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.infoContainerForeground
                font.weight: Font.DemiBold
            }
            Label {
                objectName: "emailSyncLastCheck"
                Layout.fillWidth: true
                visible: root.scheduleReady && root.profile?.lastSyncUtcMs > 0
                text: visible ? qsTr("Last successful check %1 · %2 new")
                    .arg(ShellTime.formatDateTime(new Date(root.profile.lastSyncUtcMs), false))
                    .arg(root.profile.newMessages || 0) : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.infoContainerForeground
                font.pixelSize: 13
            }
        }
    }

    EmailButton {
        objectName: "emailSyncRetry"
        Layout.alignment: Qt.AlignLeft
        visible: root.allowed && !root.scheduleReady
        enabled: root.editable && !root.mail.busy
        text: qsTr("Retry")
        onClicked: root.mail.refresh()
    }

    EmailButton {
        objectName: "emailSyncOnlineAccounts"
        Layout.alignment: Qt.AlignLeft
        visible: !root.allowed || (root.scheduleReady && root.profile.backgroundState === "needs-attention")
        enabled: root.editable
        text: qsTr("Open Online Accounts")
        onClicked: root.mail.openOnlineAccounts()
    }

    ShellSwitch {
        objectName: "emailSyncMetered"
        Layout.fillWidth: true
        visible: root.scheduleReady
        enabled: root.editable && root.automatic
        text: qsTr("Allow metered or unknown networks")
        checked: !!root.draft.allowMetered
        onClicked: root.update(root.interval, checked, !!root.draft.pauseOnBattery)
    }

    ShellSwitch {
        objectName: "emailSyncBattery"
        Layout.fillWidth: true
        visible: root.scheduleReady
        enabled: root.editable && root.automatic
        text: qsTr("Pause on battery power")
        checked: !!root.draft.pauseOnBattery
        onClicked: root.update(root.interval, !!root.draft.allowMetered, checked)
    }

    Label {
        Layout.fillWidth: true
        visible: root.scheduleReady
        text: qsTr("On battery, Emaild checks half as often unless paused. Checks always pause on low battery or in Power Saver.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }
}
