pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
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
    readonly property bool confirming: confirmation.visible || cancelDialog.visible
    // Unlike local requests, this one belongs to the window even when the
    // user leaves this folder. Only the Undo interval locks navigation.
    property var submission: null
    readonly property bool waiting: submission?.operation === "sendOutbox" && mail.sendCountdown > 0
    readonly property bool busy: !!pending || waiting
    signal submissionFeedback(string text)
    required property int feedbackDuration
    property string shownWarning: ""
    property bool loaded: false
    readonly property bool canShowWarning: active && loaded && !pending && !confirming && !refreshQueued
        && Window.window?.visible === true && Window.window.visibility !== Window.Minimized
    readonly property string unseen: {
        const lines = [];
        for (let i = 0; i < warnings.count; ++i)
            lines.push(warnings.get(i).message);
        return lines.join("\n");
    }

    // A reconnect may change draft scope. Keep each result with the profile
    // that requested it, including while the engine has no profile list.
    ListModel { id: warnings }
    Instantiator {
        model: warnings
        delegate: Timer {
            required property int index
            required property string profileId
            interval: root.feedbackDuration
            running: root.mail.available && !root.mail.profiles.some(p => p.profileId === profileId)
            onTriggered: warnings.remove(index)
        }
    }

    function beginSubmission(operation, id) {
        submission = {operation, id, scope, provider, profileId: profile.profileId,
            accountName: profile.accountName || provider};
    }

    function remember(job, text) {
        const message = qsTr("%1 — %2").arg(job.accountName).arg(text);
        for (let i = 0; i < warnings.count; ++i) {
            const previous = warnings.get(i);
            if (previous.profileId === job.profileId && previous.message === message)
                return;
        }
        warnings.append({profileId: job.profileId, message});
    }

    onCanShowWarningChanged: if (canShowWarning) Qt.callLater(showWarnings)
    function showWarnings() {
        if (!canShowWarning)
            return;
        const lines = [];
        for (let i = warnings.count - 1; i >= 0; --i) {
            const entry = warnings.get(i);
            if (entry.profileId === profile.profileId) {
                lines.unshift(entry.message);
                warnings.remove(i);
            }
        }
        if (lines.length)
            shownWarning = lines.join("\n");
    }

    Timer {
        id: successTimer
        interval: root.feedbackDuration
        onTriggered: root.notice = ""
    }
    property string pending: ""
    property string pendingId: ""
    property string notice: ""
    property bool stale: false
    property bool refreshQueued: false
    property var rows: []
    property int offset: 0
    property bool more: false
    property string error: ""
    signal returned()

    objectName: "emailOutbox"

    function reload(start = offset, status = "", warning = "") {
        if (!active || busy || confirming)
            return;
        loaded = false;
        refreshQueued = false;
        offset = start;
        notice = status;
        error = warning;
        pending = "outbox";
        mail.requestDraft("outbox", scope, {offset});
    }

    // Delivery can finish without an open window. Coalesce live updates,
    // keeping the reviewed message stable until the user finishes with it.
    function refreshIfNeeded() {
        if (refreshQueued)
            reload(offset, notice, error);
    }
    onConfirmingChanged: if (!confirming && refreshQueued) Qt.callLater(refreshIfNeeded)
    onPendingChanged: if (!pending && refreshQueued) Qt.callLater(refreshIfNeeded)

    function currentReview(draft) {
        return active && !!provider && !!draft.confirmation && rows.some(entry =>
            entry.outboxId === draft.outboxId && entry.canSend && entry.state === "queued"
            && (entry.scheduleId || "") === (draft.scheduleId || ""));
    }

    function canCancelSchedule(entry) {
        return !!entry?.scheduleId && rows.some(row => row.outboxId === entry.outboxId
            && row.scheduleId === entry.scheduleId && row.canCancel !== false);
    }

    function change(operation, entry) {
        if (!active || busy || confirming || entry.activity || entry.outboxId === submission?.id
                || (submission && ["reviewOutbox", "checkSubmission"].includes(operation)))
            return;
        if (operation === "reviewOutbox") {
            if (!provider || !entry.canSend || entry.state !== "queued")
                return;
        } else if (operation === "cancelSchedule") {
            if (!canCancelSchedule(entry))
                return;
            cancelDialog.entry = entry;
            cancelDialog.open();
            return;
        } else if (entry.scheduleId) {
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
        successTimer.stop();
        notice = "";
        shownWarning = "";
        if (operation === "checkSubmission")
            beginSubmission(operation, entry.outboxId);
        else {
            pendingId = entry.outboxId;
            pending = operation;
        }
        mail.requestDraft(operation, scope, {outboxId: entry.outboxId});
    }

    function undoSend() {
        if (!active || !waiting || !mail.stopPendingSend())
            return;
        // Stopping the timer comes first. Even if restoring the draft fails,
        // the expired confirmation must never be dispatched.
        pendingId = submission.id;
        submission = null;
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
        mail: root.mail
        backgroundAllowed: root.profile.backgroundEnabled === true
        undoSeconds: root.mail.undoSendSeconds
        onClosed: if (root.waiting) undo.forceActiveFocus(Qt.TabFocusReason)
        account: root.profile.accountName || ""
        finalSend: true
        sendingProvider: root.provider
        queuing: root.busy || !!root.submission
        onSendRequested: {
            if (!opened || root.busy || root.submission || scheduling || draft.scheduleId || !root.currentReview(draft))
                return;
            const request = {outboxId: draft.outboxId, confirmation: draft.confirmation};
            root.beginSubmission("sendOutbox", request.outboxId);
            close();
            root.mail.requestDraft("sendOutbox", root.scope, request);
        }
        onScheduleRequested: {
            if (root.pending || !root.currentReview(draft))
                return;
            const decision = scheduleDecision();
            if (!decision)
                return;
            const request = {outboxId: draft.outboxId, confirmation: draft.confirmation,
                scheduleId: draft.scheduleId || "", scheduledUtcMs: decision.scheduledUtcMs, timeZone: decision.timeZone};
            root.pendingId = request.outboxId;
            root.pending = "scheduleOutbox";
            close();
            root.mail.requestDraft("scheduleOutbox", root.scope, request);
        }
    }

    ShellAppDialog {
        id: cancelDialog
        objectName: "emailCancelSchedule"
        property var entry: null
        property bool returnAfterClose: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent ? parent.width - 28 : 440)
        title: qsTr("Cancel scheduled send?")
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: keep.forceActiveFocus(Qt.TabFocusReason)
        onClosed: {
            entry = null;
            if (returnAfterClose) {
                returnAfterClose = false;
                root.returned();
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Detail {
                text: cancelDialog.entry?.subject || qsTr("No subject")
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
            }
            Detail {
                text: cancelDialog.entry ? root.deliveryLabel(cancelDialog.entry) : ""
                wrapMode: Text.Wrap
            }
            Detail {
                text: qsTr("The message and its attachments will return to Local drafts.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                EmailButton {
                    id: keep
                    objectName: "emailCancelScheduleKeep"
                    text: qsTr("Keep schedule")
                    onClicked: cancelDialog.reject()
                }
                EmailButton {
                    objectName: "emailCancelScheduleConfirm"
                    text: qsTr("Cancel schedule")
                    enabled: cancelDialog.opened && root.active && !root.pending && !!cancelDialog.entry
                    onClicked: {
                        const entry = cancelDialog.entry;
                        if (!root.canCancelSchedule(entry))
                            return;
                        root.pendingId = entry.outboxId;
                        root.pending = "cancelSchedule";
                        cancelDialog.close();
                        root.mail.requestDraft("cancelSchedule", root.scope,
                            {outboxId: entry.outboxId, scheduleId: entry.scheduleId});
                    }
                }
            }
        }
    }

    function deliveryLabel(entry) {
        return mail.scheduleFields(entry.scheduledUtcMs, entry.timeZone).label || "";
    }

    function reset() {
        refreshQueued = false;
        loaded = false;
        shownWarning = "";
        successTimer.stop();
        if (waiting && mail.stopPendingSend()) {
            remember(submission, qsTr("Send stopped. Review the message in the Outbox again."));
            submission = null;
        }
        if (confirming) {
            confirmation.close();
            cancelDialog.close();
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
        function onOutboxChanged() {
            if (root.active) {
                root.refreshQueued = true;
                Qt.callLater(root.refreshIfNeeded);
            }
        }
        function onDraftFinished(operation, scope, result, error) {
            if (root.submission?.operation === operation && root.submission.scope === scope) {
                const job = root.submission;
                root.submission = null;
                const confirmed = !error && job.id === result?.outboxId;
                const state = confirmed ? result.state : "";
                const notice = state === "complete" ? qsTr("%1 accepted the message. A copy is in Sent.").arg(job.provider)
                    : state === "accepted" ? qsTr("%1 accepted the message. Check status to sync Sent.").arg(job.provider) : "";
                const warning = !confirmed ? error || qsTr("Check the Outbox and Sent before sending again.")
                    : state === "unknown" ? qsTr("Sending is unconfirmed. Check status before sending a new copy.")
                    : state === "delivery-failed" ? qsTr("Some recipients may not have received the message. Check %1.").arg(job.provider)
                    : state === "retryable" ? qsTr("The message was not sent. Retry checks it again without sending.")
                    : state === "user-action" ? qsTr("%1 rejected the message. Return it to drafts for review.").arg(job.provider) : "";
                if (!notice)
                    root.remember(job, warning || qsTr("Check the Outbox and Sent before sending again."));
                if (root.active && job.profileId === root.profile.profileId && !root.pending && !root.confirming) {
                    root.reload(root.offset, notice);
                    if (notice)
                        successTimer.restart();
                } else {
                    if (root.active && job.profileId === root.profile.profileId
                            && (root.confirming || root.pending === "cancelSchedule"))
                        root.refreshQueued = true;
                    if (notice)
                        root.submissionFeedback(notice);
                }
                return;
            }
            if (!root.pending || root.pending !== operation)
                return;
            const id = root.pendingId;
            root.pendingId = "";
            root.pending = "";
            if (root.stale || !root.active || scope !== root.scope) {
                root.reset();
                return;
            }
            if (operation === "reviewOutbox") {
                if (error || id !== result.outboxId || !root.currentReview(result))
                    root.reload(root.offset, "", error || qsTr("Review unavailable. Check the Outbox."));
                else
                    confirmation.show(result);
            } else if (operation === "scheduleOutbox") {
                if (error || id !== result.outboxId)
                    root.reload(root.offset, "", error || qsTr("Check the Outbox before scheduling again."));
                else
                    root.reload(root.offset, qsTr("Delivery scheduled on this device."));
            } else if (operation === "cancelSchedule") {
                if (error) {
                    root.error = error;
                    root.refreshQueued = true;
                    root.refreshIfNeeded();
                } else {
                    root.refreshQueued = false;
                    if (cancelDialog.visible)
                        cancelDialog.returnAfterClose = true;
                    else
                        root.returned();
                }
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
                root.loaded = true;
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
            text: root.submission?.operation === "sendOutbox" ? qsTr("Sending with %1…").arg(root.submission.provider)
                : root.submission ? qsTr("Checking %1 and syncing Sent…").arg(root.submission.provider)
                : root.notice || (root.provider ? qsTr("Review a message to send it through %1.").arg(root.provider)
                    : qsTr("Messages stay on this device. Return a message to drafts to edit it."))
            color: root.notice || root.submission
                ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        ShellScrollView {
            id: errorScroll
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: Math.min(errorText.implicitHeight, root.height / 4)
            visible: !!errorText.text
            stableGutter: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                id: errorText
                objectName: "emailOutboxError"
                width: errorScroll.availableWidth
                text: [root.error, root.shownWarning].filter(Boolean).join("\n")
                textFormat: Text.PlainText
                color: ShellTheme.error
                wrapMode: Text.Wrap
            }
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
            enabled: root.active && !root.busy && !root.confirming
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
                readonly property string activity: modelData.activity || (!working || root.waiting ? ""
                    : root.submission.operation === "sendOutbox" ? "sending" : "checking")
                readonly property bool editable: !activity && ["queued", "user-action", "retryable"].includes(entryState)
                readonly property bool canSend: !activity && !root.submission && !!root.provider && !!modelData.canSend && entryState === "queued"
                readonly property bool canCheck: !activity && !root.submission && !!root.provider && !!modelData.canCheck && ["accepted", "unknown"].includes(entryState)
                readonly property bool working: modelData.outboxId === root.submission?.id
                readonly property bool scheduled: !!modelData.scheduleId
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
                            : item.activity === "checking" ? qsTr("Checking…")
                            : item.activity === "sending" ? (item.entryState === "accepted" ? qsTr("Accepted") : qsTr("Sending…"))
                            : item.scheduled ? (item.modelData.scheduleHeld ? qsTr("Needs review") : qsTr("Scheduled"))
                            : item.modelData.deliveryFailed ? qsTr("Delivery issue")
                            : item.entryState === "accepted" ? qsTr("Accepted")
                            : item.entryState === "queued" ? qsTr("Pending")
                            : item.entryState === "retryable" ? qsTr("Retry available")
                            : item.entryState === "user-action" ? qsTr("Needs attention")
                            : item.entryState === "unknown" ? qsTr("Status unknown") : qsTr("Read-only")
                        color: item.activity || (item.entryState === "queued" || item.entryState === "accepted")
                            && !item.modelData.deliveryFailed && !item.modelData.scheduleHeld
                            ? ShellTheme.accentText : ShellTheme.error
                        font.weight: Font.Medium
                    }
                }
                Detail {
                    text: item.modelData.to ? qsTr("To  %1").arg(item.modelData.to) : qsTr("No To recipients")
                }
                Detail {
                    objectName: "emailOutboxSchedule-" + item.index
                    visible: item.scheduled && !item.activity
                    text: item.scheduled ? root.deliveryLabel(item.modelData) : ""
                    color: ShellTheme.accentText
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
                Detail {
                    objectName: "emailOutboxAdvice-" + item.index
                    visible: !!text
                    text: item.activity ? "" : item.modelData.issue || (item.modelData.scheduleHeld
                        ? (item.canSend ? qsTr("Delivery paused. Review and reschedule or cancel to edit the draft.")
                            : qsTr("Delivery paused. Cancel the schedule and review the sender in Local drafts."))
                        : item.entryState === "accepted"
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
                        visible: item.editable && !item.scheduled && !item.canSend && item.modelData.canRetry !== false
                        implicitHeight: root.small ? 34 : 38
                        text: item.entryState === "queued" ? qsTr("Recheck") : qsTr("Retry")
                        Accessible.description: qsTr("Check the saved message again without sending.")
                        onClicked: root.change("retryOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxCancel-" + item.index
                        visible: item.editable && item.modelData.canCancel !== false
                        implicitHeight: root.small ? 34 : 38
                        text: item.scheduled ? qsTr("Cancel schedule…") : qsTr("Return to drafts")
                        Accessible.description: qsTr("Cancel this entry and keep its attachments.")
                        onClicked: root.change(item.scheduled ? "cancelSchedule" : "cancelOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxReview-" + item.index
                        visible: item.canSend
                        implicitHeight: root.small ? 34 : 38
                        highlighted: true
                        text: item.scheduled ? qsTr("Reschedule…") : qsTr("Review & send…")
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
            enabled: root.active && !root.busy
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
