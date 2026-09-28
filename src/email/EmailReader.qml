pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root

    objectName: "emailReader"

    property var message: ({})
    property bool lifecycleBlocked: false
    property bool showBackButton: false
    readonly property bool hasMessage: !!message && typeof message.messageId === "string" && message.messageId.length > 0
    signal backRequested()

    color: ShellTheme.card
    radius: 18
    border.color: ShellTheme.outline
    clip: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            EmailButton {
                objectName: "emailReaderBack"
                visible: root.showBackButton
                text: qsTr("Back")
                enabled: !root.lifecycleBlocked
                onClicked: root.backRequested()
            }
            Item { Layout.fillWidth: true }
            Rectangle {
                visible: root.hasMessage
                implicitWidth: safetyLabel.implicitWidth + 18
                implicitHeight: 30
                radius: 15
                color: ShellTheme.successContainer
                border.color: ShellTheme.successOutline
                Label {
                    id: safetyLabel
                    anchors.centerIn: parent
                    text: qsTr("Plain text")
                    color: ShellTheme.successContainerForeground
                    font.pixelSize: 11
                }
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.hasMessage
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: parent.width
                spacing: 16

                Label {
                    Layout.fillWidth: true
                    text: root.message.subject || qsTr("No subject")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    font.pixelSize: 24
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Rectangle {
                        implicitWidth: 42
                        implicitHeight: 42
                        radius: 14
                        color: root.message.accountColor || ShellTheme.primary
                        Label {
                            anchors.centerIn: parent
                            text: (root.message.senderName || root.message.senderAddress || "?").slice(0, 1).toUpperCase()
                            color: "white"
                            font.weight: Font.Bold
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: root.message.senderName || root.message.senderAddress || qsTr("Unknown sender")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.message.senderAddress || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }
                    Label {
                        text: root.message.receivedLabel || ""
                        textFormat: Text.PlainText
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: remoteCopy.implicitHeight + 24
                    visible: root.message.remoteContentBlocked === true
                    radius: 13
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                    Label {
                        id: remoteCopy
                        anchors.fill: parent
                        anchors.margins: 12
                        text: qsTr("Remote images are blocked. Loading them can reveal your IP address and that this message was opened.")
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: ShellTheme.warningContainerForeground
                        font.pixelSize: 11
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: root.message.bodyText || root.message.preview || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    lineHeight: 1.35
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: attachmentLayout.implicitHeight + 24
                    visible: root.message.hasAttachment === true
                    radius: 13
                    color: ShellTheme.well
                    border.color: ShellTheme.outline
                    RowLayout {
                        id: attachmentLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10
                        Label {
                            text: qsTr("File")
                            color: ShellTheme.primary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: root.message.attachmentName || qsTr("Attachment")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: ShellTheme.onSurface
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Opening attachments is not available.")
                                wrapMode: Text.WordWrap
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
            spacing: 12
            Item { Layout.fillHeight: true }
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 74
                implicitHeight: 74
                radius: 24
                color: ShellTheme.primaryContainer
                Label {
                    anchors.centerIn: parent
                    text: "@"
                    color: ShellTheme.primaryContainerForeground
                    font.pixelSize: 30
                    font.weight: Font.DemiBold
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Select a message to read")
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Message content stays in Emaild's private storage. Credentials remain in Online Accounts.")
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
            }
            Item { Layout.fillHeight: true }
        }
    }
}
