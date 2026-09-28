pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root

    objectName: "emailMessages"

    required property var messages
    property string selectedMessageId: ""
    property string folderName: ""
    property string density: "comfortable"
    property bool lifecycleBlocked: false
    property string query: ""
    readonly property var visibleMessages: {
        const needle = query.trim().toLocaleLowerCase();
        if (!needle)
            return messages;
        return messages.filter(message => [message.senderName, message.senderAddress,
                message.subject, message.preview].join(" ").toLocaleLowerCase().includes(needle));
    }
    signal messageSelected(string messageId)
    signal refreshRequested()

    color: ShellTheme.card
    radius: 18
    border.color: ShellTheme.outline
    clip: true

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    Layout.fillWidth: true
                    text: root.folderName || qsTr("Messages")
                    color: ShellTheme.onSurface
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: root.visibleMessages.length === 1
                        ? qsTr("1 message")
                        : qsTr("%1 messages").arg(root.visibleMessages.length)
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                }
            }
            EmailButton {
                objectName: "emailRefresh"
                text: qsTr("Reload status")
                enabled: !root.lifecycleBlocked
                onClicked: root.refreshRequested()
            }
        }

        TextField {
            id: search
            objectName: "emailMessageSearch"
            Layout.fillWidth: true
            implicitHeight: 44
            placeholderText: qsTr("Search messages")
            enabled: root.messages.length > 0 && !root.lifecycleBlocked
            text: root.query
            selectByMouse: true
            onTextEdited: root.query = text
            Accessible.name: placeholderText
            background: Rectangle {
                radius: 12
                color: ShellTheme.well
                border.width: search.activeFocus ? 2 : 1
                border.color: search.activeFocus ? ShellTheme.primary : ShellTheme.outline
            }
        }

        ListView {
            id: list
            objectName: "emailMessageList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.visibleMessages
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            delegate: Button {
                id: row
                required property var modelData
                width: list.width
                height: root.density === "compact" ? 74 : 96
                enabled: !root.lifecycleBlocked
                leftPadding: 12
                rightPadding: 12
                topPadding: 10
                bottomPadding: 10
                Accessible.name: qsTr("Message from %1: %2").arg(modelData.senderName || modelData.senderAddress).arg(modelData.subject)
                onClicked: root.messageSelected(modelData.messageId)

                background: Rectangle {
                    radius: 13
                    color: root.selectedMessageId === row.modelData.messageId
                        ? ShellTheme.primaryContainer
                        : row.down ? ShellTheme.surfacePressed
                        : row.hovered ? ShellTheme.surfaceHover : "transparent"
                    border.width: row.visualFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }

                contentItem: RowLayout {
                    spacing: 10

                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 2
                        implicitWidth: 9
                        implicitHeight: 9
                        radius: 5
                        color: row.modelData.unread ? ShellTheme.primary : "transparent"
                        border.width: row.modelData.unread ? 0 : 1
                        border.color: ShellTheme.outline
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: row.modelData.senderName || row.modelData.senderAddress
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: ShellTheme.onSurface
                                font.weight: row.modelData.unread ? Font.DemiBold : Font.Normal
                            }
                            Label {
                                text: row.modelData.receivedLabel || ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 11
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.subject || qsTr("No subject")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.weight: row.modelData.unread ? Font.DemiBold : Font.Normal
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: root.density !== "compact"
                            text: row.modelData.preview || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }

                    Label {
                        visible: row.modelData.hasAttachment === true
                        text: qsTr("File")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        Accessible.name: qsTr("Has attachment")
                    }
                    Label {
                        visible: row.modelData.flagged === true
                        text: "★"
                        color: ShellTheme.warning
                        Accessible.name: qsTr("Flagged")
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 300)
                visible: root.visibleMessages.length === 0
                text: root.messages.length > 0 && root.query.length > 0
                    ? qsTr("No message matches this search.")
                    : qsTr("Mailbox synchronization has not started. No messages are available.")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
            }
        }
    }
}
