pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: root

    required property var mail
    required property var profile
    required property bool lifecycleBlocked
    readonly property string provider: profile.sendingProvider || ""
    readonly property string scope: profile.draftScope || ""
    readonly property bool active: visible && !!scope && mail.available && !lifecycleBlocked
    readonly property bool small: width < 560 || height < 445
    readonly property bool confirming: confirmation.visible
    readonly property bool waiting: pending === "sendOutbox" && mail.sendCountdown > 0
    property string pending: ""
    property string pendingId: ""
    property string notice: ""
    property bool stale: false
    property var rows: []
    property int offset: 0
    property bool more: false
    property string error: ""
    signal returned()

    objectName: "emailOutbox"

    function reload(start = offset, status = "", warning = "") {
        if (!active || pending)
            return;
        offset = start;
        notice = status;
        error = warning;
        pending = "outbox";
        mail.requestDraft("outbox", scope, {offset});
    }

    function change(operation, entry) {
        if (!active || pending || confirming)
            return;
        if (operation === "reviewOutbox") {
            if (!provider || !entry.canSend || entry.state !== "queued")
                return;
        } else if (operation === "checkSubmission") {
            if (!provider || !entry.canCheck || !["accepted", "unknown"].includes(entry.state))
                return;
        } else if (!["queued", "user-action", "retryable"].includes(entry.state)
                || !(operation === "retryOutbox" && entry.canRetry !== false
                    || operation === "cancelOutbox" && entry.canCancel !== false)) {
            return;
        }
        error = "";
        notice = "";
        pendingId = entry.outboxId;
        pending = operation;
        mail.requestDraft(operation, scope, {outboxId: entry.outboxId});
    }

    function undoSend() {
        if (!active || !waiting || !mail.stopPendingSend())
            return;
        // Stopping the timer comes first. Even if restoring the draft fails,
        // the expired confirmation must never be dispatched.
        pending = "cancelOutbox";
        notice = qsTr("Send stopped. Returning the message to drafts…");
        mail.requestDraft(pending, scope, {outboxId: pendingId});
    }

    Shortcut {
        sequence: "Ctrl+Z"
        enabled: root.active && root.waiting
        onActivated: root.undoSend()
    }

    EmailSendReview {
        id: confirmation
        undoSeconds: root.mail.undoSendSeconds
        onClosed: if (root.waiting) undo.forceActiveFocus(Qt.TabFocusReason)
        account: root.profile.accountName || ""
        finalSend: true
        sendingProvider: root.provider
        queuing: !!root.pending
        onSendRequested: {
            if (!opened || root.pending || !root.active || !root.provider
                    || !draft.confirmation || !root.rows.some(row => row.outboxId === draft.outboxId && row.canSend))
                return;
            const request = {outboxId: draft.outboxId, confirmation: draft.confirmation};
            root.pendingId = request.outboxId;
            root.pending = "sendOutbox";
            close();
            root.mail.requestDraft("sendOutbox", root.scope, request);
        }
    }

    function reset() {
        if (waiting && mail.stopPendingSend()) {
            pending = "";
            pendingId = "";
        }
        if (confirming) {
            confirmation.draft = {};
            confirmation.close();
        }
        notice = "";
        stale = !!pending;
        rows = [];
        more = false;
        offset = 0;
        error = "";
        if (active)
            Qt.callLater(reload);
    }

    onScopeChanged: reset()
    onProviderChanged: reset()
    onActiveChanged: reset()

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onDraftFinished(operation, scope, result, error) {
            if (!root.pending || root.pending !== operation)
                return;
            const id = root.pendingId;
            root.pendingId = "";
            root.pending = "";
            if (root.stale || !root.active || scope !== root.scope) {
                root.reset();
                return;
            }
            if (operation === "sendOutbox" || operation === "checkSubmission") {
                if (error || id !== result.outboxId) {
                    root.reload(root.offset, "", error || qsTr("Check the Outbox and Sent before sending again."));
                    return;
                }
                const state = result.state;
                const notice = state === "complete" ? qsTr("%1 accepted the message. A copy is in Sent.").arg(root.provider)
                    : state === "accepted" ? qsTr("%1 accepted the message. Check status to sync Sent.").arg(root.provider) : "";
                const warning = state === "unknown" ? qsTr("Sending is unconfirmed. Check status before sending a new copy.")
                    : state === "delivery-failed" ? qsTr("Some recipients may not have received the message. Check %1.").arg(root.provider)
                    : state === "retryable" ? qsTr("The message was not sent. Retry checks it again without sending.")
                    : state === "user-action" ? qsTr("%1 rejected the message. Return it to drafts for review.").arg(root.provider) : "";
                root.reload(root.offset, notice, warning);
            } else if (operation === "reviewOutbox") {
                if (error || id !== result.outboxId || !result.confirmation || !root.provider)
                    root.reload(root.offset, "", error || qsTr("Review unavailable. Check the Outbox."));
                else
                    confirmation.show(result);
            } else if (error) {
                root.notice = "";
                root.error = error;
                if (operation === "outbox") {
                    root.rows = [];
                    root.more = false;
                }
            } else if (operation === "cancelOutbox") {
                root.returned();
            } else if (operation === "retryOutbox") {
                root.reload();
            } else if (!result.items.length && root.offset) {
                root.reload(Math.max(0, root.offset - 50), root.notice, root.error);
            } else {
                root.rows = result.items;
                root.more = result.hasMore;
                list.positionViewAtBeginning();
            }
        }
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        elide: Text.ElideRight
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.small ? 12 : ControlMetrics.precise ? 14 : 20
        spacing: root.small ? 8 : 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            EmailIcon {
                name: "outbox"
                color: ShellTheme.accentText
                implicitWidth: 26
                implicitHeight: 26
            }
            Label {
                text: qsTr("Outbox")
                color: ShellTheme.onSurface
                font.pixelSize: ControlMetrics.precise ? 19 : 23
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Detail {
                text: root.profile.accountName || ""
                horizontalAlignment: Text.AlignRight
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.waiting
            spacing: 12
            Detail {
                objectName: "emailSendCountdown"
                text: qsTr("Sending with %1 in %2 s").arg(root.provider).arg(root.mail.sendCountdown)
                color: ShellTheme.accentText
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            EmailButton {
                id: undo
                objectName: "emailUndoSend"
                highlighted: true
                enabled: root.active && root.waiting
                text: qsTr("Undo")
                Accessible.name: qsTr("Undo send")
                Accessible.description: qsTr("Return this message and its attachments to drafts. Ctrl+Z")
                onClicked: root.undoSend()
            }
        }
        Detail {
            objectName: "emailOutboxNotice"
            visible: !root.waiting
            text: root.pending === "sendOutbox" ? qsTr("Sending with %1…").arg(root.provider)
                : root.pending === "checkSubmission" ? qsTr("Checking %1 and syncing Sent…").arg(root.provider)
                : root.notice || (root.provider ? qsTr("Review a message to send it through %1.").arg(root.provider)
                    : qsTr("Messages stay on this device. Return a message to drafts to edit it."))
            color: root.notice || root.pending === "sendOutbox" || root.pending === "checkSubmission"
                ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        Detail {
            objectName: "emailOutboxError"
            visible: !!text
            text: root.error
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }
        ListView {
            id: list
            objectName: "emailOutboxList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.rows
            enabled: root.active && !root.pending && !root.confirming
            activeFocusOnTab: count > 0 || activeFocus
            keyNavigationEnabled: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Local Outbox")
            ScrollBar.vertical: ShellScrollBar { id: bar }

            Label {
                anchors.centerIn: parent
                visible: !list.count && !root.error
                text: root.pending ? qsTr("Loading Outbox…") : !root.active ? qsTr("Outbox unavailable")
                    : qsTr("Your Outbox is empty")
                font.pixelSize: 17
                font.weight: Font.Medium
                color: ShellTheme.onSurfaceMuted
            }

            delegate: ColumnLayout {
                id: item
                required property var modelData
                required property int index
                readonly property string entryState: modelData.state
                readonly property bool editable: ["queued", "user-action", "retryable"].includes(entryState)
                readonly property bool canSend: !!root.provider && !!modelData.canSend && entryState === "queued"
                readonly property bool canCheck: !!root.provider && !!modelData.canCheck && ["accepted", "unknown"].includes(entryState)
                readonly property bool working: modelData.outboxId === root.pendingId
                width: list.width - bar.implicitWidth - 6
                spacing: root.small ? 6 : 8

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    spacing: 10
                    Detail {
                        text: item.modelData.subject || qsTr("No subject")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    Label {
                        objectName: "emailOutboxState-" + item.index
                        text: item.working && root.waiting ? qsTr("Waiting")
                            : item.working && root.pending === "sendOutbox" ? qsTr("Sending…")
                            : item.working && root.pending === "checkSubmission" ? qsTr("Checking…")
                            : item.modelData.deliveryFailed ? qsTr("Delivery issue")
                            : item.entryState === "accepted" ? qsTr("Accepted")
                            : item.entryState === "queued" ? qsTr("Pending")
                            : item.entryState === "retryable" ? qsTr("Retry available")
                            : item.entryState === "user-action" ? qsTr("Needs attention")
                            : item.entryState === "unknown" ? qsTr("Status unknown") : qsTr("Read-only")
                        color: (item.entryState === "queued" || item.entryState === "accepted") && !item.modelData.deliveryFailed
                            ? ShellTheme.accentText : ShellTheme.error
                        font.weight: Font.Medium
                    }
                }
                Detail {
                    text: item.modelData.to ? qsTr("To  %1").arg(item.modelData.to) : qsTr("No To recipients")
                }
                Detail {
                    visible: !!text
                    text: item.modelData.issue || (item.entryState === "accepted"
                        ? qsTr("Select Check status to sync the Sent copy.")
                        : item.entryState === "unknown" ? qsTr("Sending is unconfirmed. Check your account before sending a new copy.")
                        : root.provider && item.entryState === "queued" && !item.canSend
                        ? qsTr("Return to drafts and review this message again to enable sending.") : "")
                    wrapMode: Text.Wrap
                    color: item.modelData.issue || item.entryState === "unknown" ? ShellTheme.error : ShellTheme.onSurfaceMuted
                }
                RowLayout {
                    Layout.fillWidth: true
                    EmailIcon { name: "attachment"; visible: item.modelData.attachmentCount > 0 }
                    Detail {
                        text: item.modelData.attachmentCount || ""
                        Accessible.name: qsTr("Attachments (%1)").arg(item.modelData.attachmentCount)
                    }
                    EmailButton {
                        objectName: "emailOutboxRetry-" + item.index
                        visible: item.editable && !item.canSend && item.modelData.canRetry !== false
                        implicitHeight: root.small ? 34 : 38
                        text: item.entryState === "queued" ? qsTr("Recheck") : qsTr("Retry")
                        Accessible.description: qsTr("Check the saved message again without sending.")
                        onClicked: root.change("retryOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxCancel-" + item.index
                        visible: item.editable && item.modelData.canCancel !== false
                        implicitHeight: root.small ? 34 : 38
                        text: qsTr("Return to drafts")
                        Accessible.description: qsTr("Cancel this entry and keep its attachments.")
                        onClicked: root.change("cancelOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxReview-" + item.index
                        visible: item.canSend
                        implicitHeight: root.small ? 34 : 38
                        highlighted: true
                        text: qsTr("Review & send…")
                        Accessible.description: qsTr("Confirm the sender and recipients before sending with %1.").arg(root.provider)
                        onClicked: root.change("reviewOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxCheck-" + item.index
                        visible: item.canCheck
                        implicitHeight: root.small ? 34 : 38
                        text: qsTr("Check status")
                        Accessible.description: qsTr("Check with %1 and sync Sent without resending.").arg(root.provider)
                        onClicked: root.change("checkSubmission", item.modelData)
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    implicitHeight: 1
                    color: ShellTheme.outline
                }
            }
        }
        RowLayout {
            visible: root.offset > 0 || root.more
            enabled: root.active && !root.pending
            Layout.fillWidth: true
            EmailButton {
                objectName: "emailOutboxPrevious"
                text: qsTr("Previous")
                enabled: root.offset > 0
                onClicked: root.reload(Math.max(0, root.offset - 50))
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailOutboxNext"
                text: qsTr("Next")
                enabled: root.more
                onClicked: root.reload(root.offset + root.rows.length)
            }
        }
    }
}
