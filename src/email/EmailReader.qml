pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: root
    property var message: ({})
    property string sourceAccount: ""
    property string sourceFolder: ""
    property bool lifecycleBlocked: false
    property bool showBackButton: false
    readonly property bool hasMessage: !!message && !!message.messageId
    readonly property bool headersOnly: message.metadataOnly === true
    readonly property string sender: message.senderName || message.senderAddress || qsTr("Unknown sender")
    readonly property string messageKey: hasMessage ? JSON.stringify([message.profileId, message.folderId, message.messageId]) : ""
    signal backRequested()

    clip: true
    onMessageKeyChanged: {
        const viewport = scroll.contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
        body.deselect();
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ControlMetrics.precise ? 14 : root.width < 400 ? 16 : 22
        spacing: ControlMetrics.panelGap
        EmailButton {
            objectName: "emailReaderBack"
            visible: root.showBackButton
            text: qsTr("Back")
            enabled: !root.lifecycleBlocked
            onClicked: root.backRequested()
        }

        ShellScrollView {
            id: scroll
            objectName: "emailReaderScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.hasMessage
            contentWidth: availableWidth
            stableGutter: true
            clip: true
            activeFocusOnTab: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: ControlMetrics.panelGap + 8

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.message.subject || qsTr("No subject")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    font.pixelSize: ControlMetrics.precise || root.width < 400 ? 21 : 25
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    EmailAvatar {
                        name: root.sender
                        accent: root.message.accountColor || ShellTheme.primary
                        implicitWidth: 42
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: root.sender
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurface
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: !!text
                            text: root.message.senderName && root.message.senderName !== root.message.senderAddress
                                ? root.message.senderAddress || "" : ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                    }
                    ColumnLayout {
                        Layout.maximumWidth: scroll.availableWidth * 0.32
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            horizontalAlignment: Text.AlignRight
                            text: root.message.receivedAtUtcMs
                                ? ShellTime.formatDateTime(new Date(root.message.receivedAtUtcMs), false)
                                : root.message.receivedLabel || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurface
                            font.pixelSize: 12
                        }
                        Label {
                            objectName: "emailReaderSafetyLabel"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: root.headersOnly ? qsTr("Headers only") : qsTr("Plain text")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }
                }

                Label {
                    objectName: "emailReaderAccount"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!text
                    text: [root.message.accountName || root.sourceAccount,
                        root.message.folderName || root.sourceFolder].filter(Boolean).join(" · ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.accentText
                    font.weight: Font.Medium
                }
                Label {
                    objectName: "emailReaderRecipients"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!text
                    text: root.message.recipients ? qsTr("To / Cc  %1").arg(root.message.recipients) : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    font.pixelSize: 13
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: ShellTheme.outline
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: remoteCopy.implicitHeight + 20
                    visible: !root.headersOnly && root.message.remoteContentBlocked === true
                    radius: ControlMetrics.fieldRadius
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                    Label {
                        id: remoteCopy
                        anchors.fill: parent
                        anchors.margins: 10
                        text: qsTr("Remote images are blocked. Loading them can reveal your IP address and that you opened this message.")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.warningContainerForeground
                        font.pixelSize: 12
                    }
                }
                Label {
                    objectName: "emailReaderMetadataCopy"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.headersOnly
                    text: qsTr("Emaild saved the headers. The message body and attachments haven’t been downloaded.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 14
                    lineHeight: 1.2
                }
                TextEdit {
                    id: body
                    objectName: "emailBody"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !root.headersOnly
                    text: root.headersOnly ? "" : root.message.bodyText || root.message.preview || ""
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 14
                    color: ShellTheme.onSurface
                    selectionColor: ShellTheme.primary
                    selectedTextColor: ShellTheme.primaryForeground
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: attachmentLayout.implicitHeight + 24
                    visible: !root.headersOnly && root.message.hasAttachment === true
                    radius: ControlMetrics.fieldRadius
                    color: ShellTheme.well
                    border.color: ShellTheme.outline
                    RowLayout {
                        id: attachmentLayout
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10
                        EmailIcon {
                            name: "attachment"
                            color: ShellTheme.accentText
                            implicitWidth: 22
                            implicitHeight: 22
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: root.message.attachmentName || qsTr("Attachment")
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurface
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Opening attachments is not available.")
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.hasMessage
            spacing: 14
            Item { Layout.fillHeight: true }
            EmailIcon {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 46
                implicitHeight: 46
                color: ShellTheme.accentText
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Select a message")
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Item { Layout.fillHeight: true }
        }
    }
}
