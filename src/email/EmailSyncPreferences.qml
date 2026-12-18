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
    readonly property bool scheduleReady: allowed && loaded(profile)
    readonly property var waiting: accounts.find(row => row.backgroundEnabled && changes[row.draftScope]
        && !loaded(row))
    readonly property var draft: scheduleReady ? (changes[profile.draftScope] || profile) : ({})
    readonly property int interval: draft.syncInterval || 0
    readonly property bool automatic: interval > 0
    readonly property var intervals: [0, 5, 15, 30, 60]
    readonly property var previews: ["count", "sender", "subject", "message"]
    readonly property bool notifying: automatic && !!draft.notificationsEnabled
    spacing: 8

    function loaded(row) {
        return intervals.includes(row.syncInterval) && typeof row.notificationsEnabled === "boolean"
            && previews.includes(row.notificationPreview);
    }

    function reset(profileId) {
        changes = {};
        selectedScope = (accounts.find(row => row.profileId === profileId) || accounts[0])?.draftScope || "";
    }

    function forget(scope) {
        const pending = Object.assign({}, changes);
        delete pending[scope];
        changes = pending;
    }

    function update(patch) {
        if (!scheduleReady || !editable)
            return;
        const next = Object.assign({}, draft, patch);
        if (!intervals.includes(next.syncInterval) || !previews.includes(next.notificationPreview))
            return;
        const syncInterval = next.syncInterval;
        const allowMetered = syncInterval > 0 && !!next.allowMetered;
        const pauseOnBattery = syncInterval > 0 && !!next.pauseOnBattery;
        const notificationsEnabled = syncInterval > 0 && next.notificationsEnabled;
        const notificationPreview = notificationsEnabled ? next.notificationPreview : "count";
        const edit = {syncInterval, allowMetered, pauseOnBattery, notificationsEnabled, notificationPreview};
        if (Object.keys(edit).every(key => edit[key] === profile[key])) {
            forget(profile.draftScope);
            return;
        }
        const pending = Object.assign({}, changes);
        pending[profile.draftScope] = edit;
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
            return automatic ? qsTr("Save to apply your changes.")
                : qsTr("Save to turn off automatic checks and notifications.");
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

    component Hint: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }

    GridLayout {
        Layout.fillWidth: true
        visible: !!root.profile
        columns: 2
        columnSpacing: 16
        rowSpacing: 8

        Label {
            id: accountLabel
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
            id: intervalLabel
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
            onActivated: index => root.update({syncInterval: root.intervals[index]})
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
        objectName: "emailSyncNotifications"
        Layout.fillWidth: true
        visible: root.scheduleReady
        enabled: root.editable && root.automatic
        text: qsTr("New mail notifications")
        checked: root.notifying
        onClicked: root.update({notificationsEnabled: checked})
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.notifying
        spacing: 16

        Label {
            Layout.preferredWidth: Math.max(implicitWidth, accountLabel.implicitWidth, intervalLabel.implicitWidth)
            text: qsTr("Preview")
            color: ShellTheme.onSurface
        }
        ShellComboBox {
            objectName: "emailNotificationPreview"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: 44
            enabled: root.editable && root.notifying
            Accessible.name: qsTr("New mail notification preview")
            Accessible.description: excerptHelp.visible ? excerptHelp.text : privacyHelp.text
            model: [qsTr("Count only"), qsTr("Sender"), qsTr("Sender and subject"),
                    qsTr("Sender, subject and message")]
            currentIndex: root.notifying ? root.previews.indexOf(root.draft.notificationPreview) : 0
            onActivated: index => root.update({notificationPreview: root.previews[index]})
        }
    }

    Hint {
        id: excerptHelp
        objectName: "emailNotificationExcerptHelp"
        visible: root.notifying && root.draft.notificationPreview === "message"
        text: qsTr("Emaild may fetch the newest message’s text for the preview. Attachments stay on demand.")
    }
    Hint {
        id: privacyHelp
        objectName: "emailNotificationHelp"
        visible: root.scheduleReady && (!root.automatic || root.notifying)
        text: !root.automatic ? qsTr("Choose a check interval to enable notifications.")
            : qsTr("Emaild groups new mail by account. Read-only lock screen previews are hidden by default in Settings → Lock & Login.")
    }
    Hint {
        objectName: "emailNotificationAvailability"
        visible: root.notifying && root.profile?.notificationsAvailable === false
        text: root.profile?.notificationsEnabled
            ? qsTr("Waiting for the HyprShelld notification service.")
            : qsTr("Save to connect to the HyprShelld notification service.")
    }

    ShellSwitch {
        objectName: "emailSyncMetered"
        Layout.fillWidth: true
        visible: root.scheduleReady
        enabled: root.editable && root.automatic
        text: qsTr("Allow metered or unknown networks")
        checked: !!root.draft.allowMetered
        onClicked: root.update({allowMetered: checked})
    }

    ShellSwitch {
        objectName: "emailSyncBattery"
        Layout.fillWidth: true
        visible: root.scheduleReady
        enabled: root.editable && root.automatic
        text: qsTr("Pause on battery power")
        checked: !!root.draft.pauseOnBattery
        onClicked: root.update({pauseOnBattery: checked})
    }

    Hint {
        visible: root.scheduleReady
        text: qsTr("On battery, Emaild checks half as often unless paused. Checks always pause on low battery or in Power Saver.")
    }
}
