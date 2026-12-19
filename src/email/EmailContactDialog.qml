pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "EmailRecipients.js" as Recipients

ShellAppDialog {
    id: root
    objectName: "emailContactDialog"
    required property var contactBook
    required property string messageKey
    required property var mailboxes
    readonly property string currentKey: contactBook && messageKey && mailboxes.length
        ? JSON.stringify([messageKey, mailboxes]) : ""
    property string reviewedKey: ""
    readonly property var selected: visible && reviewedKey === currentKey ? mailboxes[list.currentIndex] : ""

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(484, parent ? parent.width - 24 : 484)
    height: Math.min(494, parent ? parent.height - 24 : 494)
    title: qsTr("Message contacts")
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onCurrentKeyChanged: if (visible && reviewedKey !== currentKey) close()
    onClosed: reviewedKey = ""
    onOpened: list.forceActiveFocus(Qt.TabFocusReason)

    function show() {
        if (visible || !currentKey)
            return;
        reviewedKey = currentKey;
        open();
        list.currentIndex = 0;
        list.positionViewAtBeginning();
    }

    function review(mode) {
        if (selected && contactBook && !contactBook.busy)
            contactBook.review(selected, mode);
    }

    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
    }

    component Action: EmailButton {
        required property string operation
        objectName: "emailContactAction-" + operation
        enabled: !!root.selected && !root.contactBook?.busy
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        horizontalPadding: 6
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        onClicked: root.review(operation)
    }

    contentItem: ColumnLayout {
        spacing: 10
        Line {
            text: qsTr("Choose the sender or a To or Cc recipient. Review any changes in Contacts. Names in messages can be misleading.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 13
        }
        ListView {
            id: list
            objectName: "emailContactAddresses"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.visible ? root.mailboxes : []
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Sender and visible recipients")
            ScrollBar.vertical: ShellScrollBar { id: scroll }
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.review("view"); }
            delegate: ShellItemDelegate {
                id: row
                required property int index
                required property string modelData
                readonly property var item: Recipients.parse(modelData)
                width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                implicitHeight: contentItem.implicitHeight + 16
                focusPolicy: Qt.NoFocus
                selectedOption: ListView.isCurrentItem
                highlighted: selectedOption
                Accessible.name: modelData
                onClicked: {
                    list.currentIndex = index;
                    list.forceActiveFocus(Qt.MouseFocusReason);
                }
                contentItem: ColumnLayout {
                    spacing: 2
                    Line {
                        text: row.item.label
                        visible: text !== row.item.address
                        maximumLineCount: 1
                        elide: Text.ElideRight
                        font.pixelSize: 13
                    }
                    Line {
                        text: row.item.address
                        font.weight: Font.Medium
                    }
                }
            }
        }
        Line {
            visible: !!text
            color: ShellTheme.error
            text: root.contactBook?.error || ""
            font.pixelSize: 13
        }
        RowLayout {
            Layout.fillWidth: true
            Action { operation: "view"; text: qsTr("View contact") }
            Action { operation: "create"; text: qsTr("Create contact") }
            Action { operation: "add"; text: qsTr("Add to existing") }
        }
        EmailButton {
            objectName: "emailContactDone"
            Layout.alignment: Qt.AlignRight
            text: qsTr("Done")
            onClicked: root.close()
        }
    }
}
