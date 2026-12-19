pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var mail
    required property var messages
    required property string scope
    required property bool ready
    property var target: null
    property bool pending: false
    property bool returning: false
    property string error: ""
    readonly property bool rescheduling: !!target?.until
    readonly property bool current: !!target && scope === target.scope && mail.available
        && messages.some(row => row.messageId === target.id && row.canSnooze
            && (row.snoozedUntilUtcMs || 0) === target.until)
    signal settled(string messageId, bool removed)

    objectName: "emailSnoozeDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(528, parent ? parent.width - 28 : 528)
    height: Math.min(implicitHeight, parent ? parent.height - 28 : 600)
    title: rescheduling ? qsTr("Reschedule snooze") : qsTr("Snooze until")
    modal: true
    focus: true
    closePolicy: pending ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
    onClosed: target = null
    // A reminder can expire, or the account can change, during editing.
    onCurrentChanged: if (!current && visible && !pending) Qt.callLater(closeStaleReview)

    function closeStaleReview() {
        // Closing clears the target, which is also an input to current.
        if (!current && visible && !pending)
            close();
    }

    function show(messageId, early = false) {
        if (!ready || visible || pending)
            return;
        const row = messages.find(item => item.messageId === messageId && item.canSnooze);
        if (!row || (early && !row.snoozedUntilUtcMs))
            return;
        target = {id: messageId, until: row.snoozedUntilUtcMs || 0, scope,
            subject: row.subject || qsTr("No subject"),
            sender: row.senderName || row.senderAddress || qsTr("Unknown sender")};
        error = "";
        if (early)
            submit(true);
        else
            open();
    }

    function submit(early) {
        if (!current || !ready || pending || (early ? !rescheduling : !opened))
            return;
        const decision = early ? null : schedule.editor?.decision();
        if (!early && !decision)
            return;
        error = "";
        pending = true;
        returning = early;
        mail.setSnooze(target.id, early ? 0 : decision.scheduledUtcMs);
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onSnoozeFinished(messageId, error) {
            if (!root.pending || root.target?.id !== messageId)
                return;
            root.pending = false;
            if (root.current && error) {
                root.error = error;
                if (!root.visible)
                    root.open();
                return;
            }
            if (!error && root.target.scope === root.scope)
                root.settled(messageId, root.returning || !root.rescheduling);
            if (root.visible)
                root.close();
            else
                root.target = null;
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            EmailIcon {
                name: "snoozed"
                color: ShellTheme.accentText
                implicitWidth: 24
                implicitHeight: 24
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    objectName: "emailSnoozeSubject"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.target?.subject || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.target?.sender || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }

        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: details.implicitHeight
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            revealFocus: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: details
                width: scroll.availableWidth
                spacing: 12
                Loader {
                    id: schedule
                    readonly property EmailScheduleEditor editor: item as EmailScheduleEditor
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    active: !!root.target && root.visible
                    enabled: !root.pending
                    sourceComponent: EmailScheduleEditor {
                        mail: root.mail
                        initialUtcMs: root.target?.until || 0
                        snoozing: true
                    }
                }
                Label {
                    objectName: "emailSnoozeHint"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Snooze hides this message in Emaild only. With background access and new mail alerts enabled, reminders show a message count.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }

        Label {
            objectName: "emailSnoozeError"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: !!root.error
            text: root.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.error
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            EmailButton {
                id: cancel
                objectName: "emailSnoozeCancel"
                enabled: !root.pending
                text: qsTr("Cancel")
                onClicked: root.reject()
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailSnoozeReturn"
                visible: root.rescheduling
                enabled: root.opened && root.current && root.ready && !root.pending
                text: qsTr("Return now")
                onClicked: root.submit(true)
            }
            EmailButton {
                objectName: "emailSnoozeConfirm"
                highlighted: true
                enabled: root.opened && root.current && root.ready && !root.pending && !!schedule.editor?.valid
                text: root.rescheduling ? qsTr("Reschedule") : qsTr("Snooze")
                onClicked: root.submit(false)
            }
        }
    }
}
