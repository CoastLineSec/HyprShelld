pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: root

    required property var messages
    property string selectedMessageId: ""
    property string folderName: ""
    property string density: "comfortable"
    property bool lifecycleBlocked: false
    property alias query: search.text
    readonly property var visibleMessages: {
        const needle = query.trim().toLocaleLowerCase();
        return needle ? messages.filter(message => [message.senderName, message.senderAddress,
            message.subject, message.preview].join(" ").toLocaleLowerCase().includes(needle)) : messages;
    }
    signal messageSelected(string messageId)
    clip: true

    function restorePosition() {
        const index = visibleMessages.findIndex(message => message.messageId === selectedMessageId);
        list.currentIndex = Math.max(-1, index === -1 && visibleMessages.length ? 0 : index);
        if (index >= 0)
            list.positionViewAtIndex(index, ListView.Contain);
        else
            list.positionViewAtBeginning();
    }
    onVisibleMessagesChanged: Qt.callLater(restorePosition)
    onSelectedMessageIdChanged: Qt.callLater(restorePosition)
    onVisibleChanged: if (visible) Qt.callLater(restorePosition)

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ControlMetrics.precise ? 9 : 13
        spacing: ControlMetrics.panelGap

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: 32
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.folderName || qsTr("Messages")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: ControlMetrics.precise ? 17 : 20
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
            }
            Label {
                text: root.visibleMessages.length === 1 ? qsTr("1 message") : qsTr("%1 messages").arg(root.visibleMessages.length)
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
        }
        ShellSearchField {
            id: search
            objectName: "emailMessageSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search this folder")
            enabled: (root.messages.length > 0 || hasQuery) && !root.lifecycleBlocked
            Accessible.name: placeholderText
            Keys.onDownPressed: if (list.count) list.forceActiveFocus(Qt.TabFocusReason)
            onAccepted: if (list.count) root.messageSelected(root.visibleMessages[Math.max(0, list.currentIndex)].messageId)
        }

        ListView {
            id: list
            objectName: "emailMessageList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            activeFocusOnTab: count > 0 && !root.lifecycleBlocked
            keyNavigationEnabled: !root.lifecycleBlocked
            clip: true
            spacing: ControlMetrics.precise ? 1 : 3
            model: root.visibleMessages
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ShellScrollBar { id: scroll }
            Accessible.role: Accessible.List
            Accessible.name: root.folderName
            Keys.onPressed: event => {
                if (!root.lifecycleBlocked && currentIndex >= 0 && currentIndex < count
                        && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space)) {
                    event.accepted = true;
                    root.messageSelected(root.visibleMessages[currentIndex].messageId);
                }
            }

            delegate: ShellItemDelegate {
                id: row
                required property var modelData
                required property int index
                readonly property bool selected: root.selectedMessageId === modelData.messageId
                readonly property string sender: modelData.senderName || modelData.senderAddress || qsTr("Unknown sender")
                readonly property string subject: modelData.subject || qsTr("No subject")
                readonly property color detailColor: selected || ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                anchors.left: parent ? parent.left : undefined
                width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                height: Math.max(50, details.implicitHeight + 2 * verticalPadding)
                enabled: !root.lifecycleBlocked
                activeFocusOnTab: false
                horizontalPadding: ControlMetrics.precise ? 8 : 10
                verticalPadding: root.density === "compact" ? 5 : ControlMetrics.precise ? 7 : ControlMetrics.fluid ? 11 : 9
                Accessible.name: [modelData.unread ? qsTr("Unread") : "", sender, subject, modelData.receivedLabel,
                    modelData.hasAttachment ? qsTr("Has attachment") : "", modelData.flagged ? qsTr("Flagged") : ""].filter(Boolean).join(" · ")
                Accessible.selected: selected
                onClicked: {
                    list.currentIndex = index;
                    list.forceActiveFocus(Qt.MouseFocusReason);
                    root.messageSelected(modelData.messageId);
                }
                background: EmailHighlight {
                    selected: row.selected
                    pressed: row.down
                    hovered: row.hovered
                    focused: list.activeFocus && row.ListView.isCurrentItem
                }
                contentItem: ColumnLayout {
                    id: details
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Rectangle {
                            implicitWidth: 8
                            implicitHeight: 8
                            radius: 4
                            visible: !!row.modelData.unread
                            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.accentText
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.sender
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: 14
                            font.weight: row.modelData.unread ? Font.Bold : Font.Medium
                            color: ShellTheme.onSurface
                        }
                        Label {
                            Layout.maximumWidth: row.width * 0.34
                            text: row.modelData.receivedLabel || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: row.detailColor
                            font.pixelSize: 11
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.subject
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.weight: row.modelData.unread ? Font.DemiBold : Font.Normal
                        }
                        EmailIcon {
                            visible: row.modelData.hasAttachment === true
                            name: "attachment"
                            implicitWidth: 14
                            implicitHeight: 14
                            color: row.detailColor
                        }
                        Label {
                            visible: row.modelData.flagged === true
                            text: "★"
                            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.warning
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: root.density !== "compact"
                        text: row.modelData.preview || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: row.detailColor
                        font.pixelSize: 12
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 300)
                visible: list.count === 0
                text: root.query.trim() ? qsTr("No messages match this search.") : qsTr("No messages in this folder.")
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
            }
        }
    }
}
