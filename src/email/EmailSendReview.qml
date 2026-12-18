pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property string account
    required property bool queuing
    property bool finalSend: false
    property int undoSeconds: 0
    property string sendingProvider: ""
    property var draft: ({})
    readonly property string body: draft.plainBody || ""
    readonly property var files: Array.from(draft.attachments || [])
    signal queueRequested()
    signal sendRequested()

    objectName: finalSend ? "emailConfirmSend" : "emailSendReview"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(580, parent ? parent.width - 28 : 580)
    height: Math.min(implicitHeight, parent ? parent.height - 28 : 640)
    modal: true
    focus: true
    closePolicy: queuing ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: finalSend ? qsTr("Send with %1?").arg(sendingProvider) : qsTr("Review message")
    onOpened: back.forceActiveFocus(Qt.TabFocusReason)
    onClosed: draft = ({})

    function show(snapshot) {
        draft = snapshot;
        const viewport = scroll.contentItem as Flickable;
        if (viewport)
            viewport.contentY = 0;
        open();
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
    }

    component HeaderField: RowLayout {
        id: field
        required property string label
        required property string value
        Layout.fillWidth: true
        visible: !!value
        spacing: 10
        Label {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 62
            text: field.label
            font.weight: Font.Medium
            color: ShellTheme.onSurfaceMuted
        }
        Detail {
            text: field.value
            Accessible.name: field.label + " " + field.value
        }
    }

    contentItem: ColumnLayout {
        spacing: 12
        Detail {
            text: !root.finalSend ? qsTr("Moving this message to the Outbox saves it locally without sending.")
                : root.undoSeconds ? qsTr("Check the sender and recipients. You’ll have %1 seconds to undo.").arg(root.undoSeconds)
                : qsTr("Check the sender and all recipients before sending.")
            color: ShellTheme.accentText
            font.weight: Font.Medium
        }

        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(details.implicitHeight, 484)
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            stableGutter: true
            activeFocusOnTab: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: details
                width: scroll.availableWidth
                spacing: 10

                HeaderField {
                    label: qsTr("From")
                    value: root.draft.identityAddress || root.account
                }
                HeaderField { label: qsTr("To"); value: root.draft.to || "" }
                HeaderField { label: qsTr("Cc"); value: root.draft.cc || "" }
                HeaderField {
                    objectName: "emailReviewBcc"
                    label: qsTr("Bcc")
                    value: root.draft.bcc || ""
                }
                Detail {
                    objectName: "emailReviewGmailBcc"
                    visible: root.finalSend && root.sendingProvider === "Gmail" && !!root.draft.bcc?.trim()
                    text: qsTr("Gmail may keep Bcc addresses in your Sent copy.")
                    color: ShellTheme.onSurfaceMuted
                }
                Detail {
                    objectName: "emailReviewSmtp"
                    visible: root.finalSend && (root.sendingProvider === "SMTP" || root.sendingProvider === "Proton Mail Bridge")
                    text: root.sendingProvider === "Proton Mail Bridge"
                        ? qsTr("Emaild connects to your local Bridge over TLS and checks Sent for the server copy.")
                        : qsTr("Emaild requires an encrypted connection to the outgoing server. Check the Outbox if sending stops.")
                    color: ShellTheme.onSurfaceMuted
                }
                Detail {
                    objectName: "emailReviewMicrosoftCopy"
                    visible: root.finalSend && root.sendingProvider === "Microsoft"
                    text: root.draft.bcc?.trim()
                        ? qsTr("Microsoft may keep Bcc addresses in Drafts and Sent. If sending stops, check the Outbox before sending again.")
                        : qsTr("If sending stops, a draft may remain in Outlook. Check the Outbox before sending again.")
                    color: ShellTheme.onSurfaceMuted
                }

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
                Detail {
                    objectName: "emailReviewSubject"
                    text: root.draft.subject?.trim() ? root.draft.subject : qsTr("No subject")
                    font.weight: Font.DemiBold
                    font.pixelSize: 17
                    color: root.draft.subject?.trim() ? ShellTheme.onSurface : ShellTheme.error
                }
                Detail {
                    objectName: "emailReviewBody"
                    visible: !root.finalSend
                    text: !root.body.trim() ? qsTr("No message text")
                        : root.body.length > 2048 ? root.body.slice(0, 2048) + "…" : root.body
                    color: root.body.trim() ? ShellTheme.onSurface : ShellTheme.error
                }
                Detail {
                    visible: root.body.length > 2048
                    text: qsTr("Preview shortened. Return to the draft to read the full message.")
                    color: ShellTheme.onSurfaceMuted
                }
                Rectangle {
                    visible: root.files.length > 0
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: ShellTheme.outline
                }
                Detail {
                    objectName: "emailReviewAttachmentCount"
                    visible: root.finalSend || root.files.length > 0
                    text: qsTr("Attachments (%1)").arg(root.finalSend ? root.draft.attachmentCount || 0 : root.files.length)
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: root.files
                    RowLayout {
                        id: file
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        EmailIcon { name: "attachment" }
                        Detail { text: file.modelData.name }
                        Label {
                            text: Qt.locale().formattedDataSize(file.modelData.size, 1)
                            color: ShellTheme.onSurfaceMuted
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            EmailButton {
                id: back
                objectName: "emailReviewBack"
                text: root.finalSend ? qsTr("Cancel") : qsTr("Back to draft")
                enabled: !root.queuing
                onClicked: root.reject()
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: root.finalSend ? "emailSendNow" : "emailQueueDraft"
                highlighted: true
                text: root.finalSend ? (root.undoSeconds ? qsTr("Send") : qsTr("Send now")) : root.queuing ? qsTr("Queuing…") : qsTr("Move to Outbox")
                enabled: !root.queuing && (!root.finalSend || !!root.draft.confirmation)
                onClicked: root.finalSend ? root.sendRequested() : root.queueRequested()
            }
        }
    }
}
