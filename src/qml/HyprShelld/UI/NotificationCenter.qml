pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var entries
    required property bool available
    property var historyEntries: null
    property bool historyEnabled: false
    readonly property bool canShowHistory: available && historyEnabled
    property bool showingHistory: false

    onCanShowHistoryChanged: {
        if (!canShowHistory && showingHistory) {
            showingHistory = false;
            if (activeFocus)
                closeButton.forceActiveFocus();
        }
    }

    signal lockPrivacyRequested()
    signal clearHistoryRequested()
    signal dismissRequested(string key)
    signal actionRequested(string token, int index)
    signal closeRequested()

    implicitWidth: FrameGeometry.notificationCenterWidth
    implicitHeight: FrameGeometry.notificationCenterHeight
    focus: true
    clip: true
    Keys.onEscapePressed: closeRequested()

    component ActionButton: AbstractButton {
        id: button

        property string actionName: text
        text: "×"
        width: Math.max(30, label.implicitWidth + 12)
        height: 30
        padding: 0
        hoverEnabled: true
        Accessible.name: actionName
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Text {
            id: label
            text: button.text
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.family: ShellTheme.fontFamily
            font.pixelSize: button.text === "×" ? 21 : 13
            color: !button.enabled ? ShellTheme.onSurfaceDisabled
                : button.text === "×" ? ShellTheme.onSurface : ShellTheme.accentText
        }
        background: ControlSurface {
            flat: true
            pressed: button.down
            hovered: button.hovered
            focused: button.visualFocus
        }
    }

    Item {
        id: centerHeading

        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 12 }
        height: Math.min(30, Math.max(0, root.height - 24))
        BarPanelHeading {
            compact: true
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: Math.max(0, actions.x - 6)
            text: root.showingHistory ? qsTr("Session history") : qsTr("Notifications")
        }
        Row {
            id: actions

            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 2
            ActionButton {
                id: historyButton

                objectName: "notificationHistoryButton"
                visible: root.canShowHistory
                text: root.showingHistory ? qsTr("Active") : qsTr("History")
                actionName: root.showingHistory ? qsTr("Show active notifications") : qsTr("Show session history")
                KeyNavigation.tab: clearButton.enabled && clearButton.visible ? clearButton : list.visible ? list : privacyButton
                KeyNavigation.backtab: closeButton
                onClicked: {
                    root.showingHistory = !root.showingHistory;
                    forceActiveFocus();
                }
            }
            ActionButton {
                id: clearButton

                objectName: "clearNotificationHistory"
                text: qsTr("Clear")
                actionName: qsTr("Clear notification history")
                visible: root.showingHistory
                enabled: visible && list.count > 0
                KeyNavigation.tab: list.visible ? list : privacyButton
                KeyNavigation.backtab: historyButton
                onClicked: {
                    historyButton.forceActiveFocus();
                    root.clearHistoryRequested();
                }
            }
            ActionButton {
                id: privacyButton

                objectName: "notificationCenterPrivacy"
                text: qsTr("Privacy")
                actionName: qsTr("Lock screen privacy")
                KeyNavigation.tab: closeButton
                KeyNavigation.backtab: list.visible ? list : historyButton.visible ? historyButton : closeButton
                onClicked: root.lockPrivacyRequested()
            }
            ActionButton {
                id: closeButton

                objectName: "closeNotificationCenter"
                actionName: qsTr("Close notification center")
                focus: true
                KeyNavigation.tab: historyButton.visible ? historyButton : list.visible ? list : privacyButton
                KeyNavigation.backtab: privacyButton
                onClicked: root.closeRequested()
            }
        }
    }

    ListView {
        id: list

        objectName: root.showingHistory ? "notificationHistoryList" : "activeNotificationList"
        anchors { top: centerHeading.bottom; topMargin: 6; left: parent.left; leftMargin: 12
            right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 12 }
        model: root.showingHistory ? root.historyEntries : root.entries
        visible: root.available && count > 0
        clip: true
        spacing: ControlMetrics.panelGap / 2
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        keyNavigationWraps: false
        activeFocusOnTab: visible
        Accessible.role: Accessible.List
        Accessible.name: root.showingHistory ? qsTr("Notification history") : qsTr("Active notifications")
        Accessible.description: root.showingHistory ? qsTr("Use the arrow keys to read notification history.")
            : qsTr("Use the arrow keys to select a notification and Delete to dismiss it.")
        KeyNavigation.tab: (currentItem as NoticeRow)?.firstAction ?? privacyButton
        KeyNavigation.backtab: clearButton.enabled && clearButton.visible ? clearButton
            : historyButton.visible ? historyButton : closeButton

        // Swapping to an empty model leaves the current index unset when its first row arrives.
        onCountChanged: {
            if (count > 0 && currentIndex < 0)
                currentIndex = 0;
        }

        function requestDismiss(row: NoticeRow) {
            if (!root.available || root.showingHistory || !row || !row.entryKey.length)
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
        Keys.onDeletePressed: event => {
            event.accepted = !root.showingHistory;
            if (event.accepted)
                requestDismiss(currentItem as NoticeRow);
        }
        onVisibleChanged: {
            if (!visible && root.activeFocus)
                (root.showingHistory ? historyButton : closeButton).forceActiveFocus();
        }

        ScrollBar.vertical: ShellScrollBar {
            id: scrollbar
            policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }
        delegate: NoticeRow {
            // Wrapped rows determine whether the scrollbar is needed. Keep its
            // gutter stable so showing the scrollbar cannot change that decision.
            width: Math.max(0, list.width - scrollbar.width - 2)
        }
    }

    component NoticeRow: Item {
        id: row

        required property int index
        required property var model
        readonly property Item firstAction: choices.visible ? choices.firstButton : null
        required property string entryKey
        required property string entryAppName
        required property string entrySummary
        required property string entryBody
        objectName: (root.showingHistory ? "notificationHistoryRow-" : "notificationRow-") + entryKey
        height: Math.max(details.implicitHeight, dismiss.visible ? dismiss.height : 0) + 12
        Accessible.role: Accessible.ListItem
        Accessible.name: [entryAppName, entrySummary, entryBody].filter(part => part.length).join(". ")

        BarPanelCard {
            anchors.fill: parent
            focused: list.activeFocus && list.currentIndex === row.index
        }
        Image {
            id: appMark
            source: ShellTheme.notificationIcon(row.entryAppName)
            visible: status === Image.Ready && row.width >= 240
            width: 32
            height: width
            mipmap: true
            x: 10
            y: 8
        }
        Column {
            id: details
            anchors { left: parent.left; leftMargin: appMark.visible ? 51 : 10; top: parent.top; topMargin: 6 }
            width: Math.max(0, (dismiss.visible ? dismiss.x - 4 : row.width - 10) - x)
            clip: true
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
            NotificationActions {
                id: choices

                token: root.showingHistory ? "" : (row.model?.entryActionToken ?? "")
                labels: root.showingHistory ? [] : (row.model?.entryActionLabels ?? [])
                width: parent.width
                previousFocus: list
                nextFocus: privacyButton
                onInvoked: (token, index) => {
                    list.currentIndex = row.index;
                    list.forceActiveFocus();
                    root.actionRequested(token, index);
                }
            }
        }
        ActionButton {
            id: dismiss
            visible: !root.showingHistory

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
        text: !root.available ? qsTr("Notifications unavailable")
            : root.showingHistory ? qsTr("No notification history") : qsTr("No active notifications")
        textFormat: Text.PlainText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        color: ShellTheme.onSurfaceMuted
    }
}
