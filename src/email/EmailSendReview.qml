pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property string account
    required property bool queuing
    property var draft: ({})
    readonly property string body: draft.plainBody || ""
    readonly property var files: Array.from(draft.attachments || [])
    signal queueRequested()

    objectName: "emailSendReview"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(580, parent ? parent.width - 28 : 580)
    height: Math.min(implicitHeight, parent ? parent.height - 28 : 640)
    modal: true
    focus: true
    closePolicy: queuing ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: qsTr("Review message")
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
            text: qsTr("This message will stay in the local Outbox. Delivery is disabled.")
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
                    visible: root.files.length > 0
                    text: qsTr("Attachments (%1)").arg(root.files.length)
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
                text: qsTr("Back to draft")
                enabled: !root.queuing
                onClicked: root.reject()
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailQueueDraft"
                highlighted: true
                text: root.queuing ? qsTr("Queuing…") : qsTr("Move to Outbox")
                enabled: !root.queuing
                onClicked: root.queueRequested()
            }
        }
    }
}
