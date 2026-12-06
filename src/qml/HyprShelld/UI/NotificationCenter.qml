pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var entries
    required property bool available

    signal dismissRequested(string key)
    signal closeRequested()

    implicitWidth: FrameGeometry.notificationCenterWidth
    implicitHeight: FrameGeometry.notificationCenterHeight
    focus: true
    clip: true
    Keys.onEscapePressed: closeRequested()

    component CloseButton: AbstractButton {
        id: button

        required property string actionName
        width: 30
        height: 30
        padding: 0
        hoverEnabled: true
        Accessible.name: actionName
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Text {
            text: "×"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.family: ShellTheme.fontFamily
            font.pixelSize: 21
            color: ShellTheme.onSurface
        }
        background: Rectangle {
            radius: 7
            color: button.down ? ShellTheme.surfacePressed : button.hovered ? ShellTheme.surfaceHover : "transparent"
            border.color: ShellTheme.primary
            border.width: button.visualFocus ? 1 : 0
        }
    }

    Item {
        id: centerHeading

        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 12 }
        height: Math.min(30, Math.max(0, root.height - 24))
        Text {
            anchors { left: parent.left; right: closeButton.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
            text: qsTr("Notifications")
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
            font.pixelSize: 17
            color: ShellTheme.onSurface
            elide: Text.ElideRight
            Accessible.role: Accessible.Heading
        }
        CloseButton {
            id: closeButton

            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            objectName: "closeNotificationCenter"
            actionName: qsTr("Close notification center")
            focus: true
            KeyNavigation.tab: list.visible ? list : closeButton
            KeyNavigation.backtab: list.visible ? list : closeButton
            onClicked: root.closeRequested()
        }
    }

    ListView {
        id: list

        objectName: "activeNotificationList"
        anchors { top: centerHeading.bottom; topMargin: 6; left: parent.left; leftMargin: 12
            right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 12 }
        model: root.entries
        visible: root.available && count > 0
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        keyNavigationWraps: false
        activeFocusOnTab: visible
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Active notifications")
        Accessible.description: qsTr("Use the arrow keys to select a notification and Delete to dismiss it.")
        KeyNavigation.tab: closeButton
        KeyNavigation.backtab: closeButton

        function requestDismiss(row: NoticeRow) {
            if (!root.available || !row || !row.entryKey.length)
                return;
            // Keep keyboard focus on a surviving object even if this request
            // synchronously removes the delegate or lands on the final row.
            currentIndex = row.index;
            forceActiveFocus();
            root.dismissRequested(row.entryKey);
        }
        function scrollPage(direction: int) {
            const maximum = originY + Math.max(0, contentHeight - height);
            contentY = Math.max(originY, Math.min(maximum, contentY + direction * height));
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp) {
                scrollPage(event.key === Qt.Key_PageDown ? 1 : -1);
                event.accepted = true;
            }
        }
        Keys.onDeletePressed: requestDismiss(currentItem as NoticeRow)
        onVisibleChanged: {
            if (!visible && root.activeFocus)
                closeButton.forceActiveFocus();
        }

        ScrollBar.vertical: ScrollBar {
            id: scrollbar
            policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }
        delegate: NoticeRow {
            width: Math.max(0, list.width - (scrollbar.visible ? scrollbar.width + 2 : 0))
        }
    }

    component NoticeRow: Item {
        id: row

        required property int index
        required property string entryKey
        required property string entryAppName
        required property string entrySummary
        required property string entryBody
        objectName: "notificationRow-" + entryKey
        height: Math.max(details.implicitHeight, dismiss.height) + 12
        Accessible.role: Accessible.ListItem
        Accessible.name: [entryAppName, entrySummary, entryBody].filter(part => part.length).join(". ")

        Rectangle {
            anchors.fill: parent
            color: ShellTheme.well
            radius: 8
            border.color: ShellTheme.primary
            border.width: list.activeFocus && list.currentIndex === row.index ? 1 : 0
        }
        Column {
            id: details
            anchors { left: parent.left; leftMargin: 10; right: dismiss.left; rightMargin: 4; top: parent.top; topMargin: 6 }
            spacing: 2

            Text {
                width: parent.width
                objectName: "entryAppName"
                text: row.entryAppName
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                font.family: ShellTheme.fontFamily
                font.pixelSize: 12
                wrapMode: Text.Wrap
                visible: text.length > 0
            }
            Text {
                width: parent.width
                objectName: "entrySummary"
                text: row.entrySummary
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                visible: text.length > 0
            }
            Text {
                width: parent.width
                objectName: "entryBody"
                text: row.entryBody
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 13
                wrapMode: Text.Wrap
                visible: text.length > 0
            }
        }
        CloseButton {
            id: dismiss

            anchors { top: parent.top; right: parent.right; margins: 6 }
            objectName: "dismissNotification-" + row.entryKey
            actionName: qsTr("Dismiss %1").arg(row.entrySummary || row.entryAppName || qsTr("notification"))
            focusPolicy: Qt.NoFocus
            onClicked: list.requestDismiss(row)
        }
    }

    Text {
        objectName: "notificationCenterState"
        anchors { top: centerHeading.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
        visible: !list.visible
        text: root.available ? qsTr("No active notifications") : qsTr("Notifications unavailable")
        textFormat: Text.PlainText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        color: ShellTheme.onSurfaceMuted
    }
}
