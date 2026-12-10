pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Pane {
    id: root

    required property string dayLabel
    required property var entry
    required property string entryTime
    required property bool writable
    required property bool busy
    required property string errorText
    readonly property bool creating: !entry
    property bool confirming: false
    readonly property bool recurring: entry?.recurring === true
    readonly property bool validTime: allDay.checked || end.minuteOfDay > start.minuteOfDay
    readonly property string deleteScope: !recurring ? "series" : occurrence.checked ? "occurrence"
        : series.checked ? "series" : ""
    signal backRequested()
    signal addRequested(string title, bool allDay, string startTime, string endTime)
    signal removeRequested(string scope)

    padding: 0
    background: null
    font.family: ShellTheme.fontFamily
    palette.text: ShellTheme.onSurface
    palette.windowText: ShellTheme.onSurface
    palette.buttonText: ShellTheme.onSurface
    palette.button: ShellTheme.floating
    palette.dark: ShellTheme.onSurfaceMuted
    palette.mid: ShellTheme.outlineStrong
    palette.base: ShellTheme.well
    palette.window: ShellTheme.canvas
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    function focusPage() {
        (creating ? title : back).forceActiveFocus(Qt.OtherFocusReason);
    }
    function reveal(item) {
        Qt.callLater(() => {
            if (!item || !item.visible)
                return;
            body.ensurePolished();
            const view = scroll.contentItem as Flickable;
            if (!view)
                return;
            const y = item.mapToItem(view.contentItem, 0, 0).y;
            if (y < view.contentY)
                view.contentY = y;
            else if (y + item.height > view.contentY + view.height)
                view.contentY = Math.max(0, Math.min(y, y + item.height - view.height));
        });
    }
    function goBack() {
        if (busy)
            return;
        if (confirming) {
            confirming = false;
            occurrence.checked = false;
            series.checked = false;
            commit.forceActiveFocus(Qt.OtherFocusReason);
        } else {
            backRequested();
        }
    }
    Keys.onEscapePressed: goBack()
    Component.onCompleted: Qt.callLater(focusPage)

    ColumnLayout {
        anchors.fill: parent
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            BarCalendarAction {
                id: back
                objectName: "calendarQuickBack"
                text: qsTr("Back")
                enabled: !root.busy
                onClicked: root.goBack()
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.dayLabel
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: 16
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
        }
        ScrollView {
            id: scroll
            objectName: "calendarQuickScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            contentHeight: body.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: body
                width: Math.max(0, scroll.availableWidth - scroll.effectiveScrollBarWidth)
                spacing: 5
                Label {
                    Layout.fillWidth: true
                    text: root.creating ? qsTr("New event") : String(root.entry?.title ?? "")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                TextField {
                    id: title
                    onActiveFocusChanged: { if (activeFocus) root.reveal(title); }
                    objectName: "calendarQuickTitle"
                    visible: root.creating
                    Layout.fillWidth: true
                    enabled: !root.busy
                    maximumLength: 1024
                    placeholderText: qsTr("Event title")
                    Accessible.name: placeholderText
                    selectByMouse: true
                    color: ShellTheme.onSurface
                    placeholderTextColor: ShellTheme.onSurfaceMuted
                    background: Rectangle {
                        radius: 6
                        color: ShellTheme.well
                        border.color: title.activeFocus ? ShellTheme.primary : ShellTheme.outlineStrong
                    }
                }
                CheckBox {
                    id: allDay
                    onActiveFocusChanged: { if (activeFocus) root.reveal(allDay); }
                    objectName: "calendarQuickAllDay"
                    visible: root.creating
                    enabled: !root.busy
                    checked: true
                    text: qsTr("All day")
                }
                GridLayout {
                    Layout.fillWidth: true
                    visible: root.creating && !allDay.checked
                    enabled: !root.busy
                    columns: 2
                    columnSpacing: 6
                    rowSpacing: 2
                    Label { text: qsTr("Starts"); color: ShellTheme.onSurface }
                    TimeInput {
                        id: start
                        onActiveFocusChanged: { if (activeFocus) root.reveal(start); }
                        objectName: "calendarQuickStart"
                        Layout.fillWidth: true
                        text: "09:00"
                        accessibleLabel: qsTr("Start time")
                    }
                    Label { text: qsTr("Ends"); color: ShellTheme.onSurface }
                    TimeInput {
                        id: end
                        onActiveFocusChanged: { if (activeFocus) root.reveal(end); }
                        objectName: "calendarQuickEnd"
                        Layout.fillWidth: true
                        text: "10:00"
                        accessibleLabel: qsTr("End time")
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.creating
                    text: root.entryTime
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.confirming
                    text: root.recurring ? qsTr("Which events do you want to delete?")
                        : qsTr("Delete this event from your calendar?")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                RadioButton {
                    id: occurrence
                    onActiveFocusChanged: { if (activeFocus) root.reveal(occurrence); }
                    objectName: "calendarDeleteOccurrence"
                    visible: root.confirming && root.recurring
                    enabled: !root.busy
                    text: qsTr("Only this occurrence")
                }
                RadioButton {
                    id: series
                    onActiveFocusChanged: { if (activeFocus) root.reveal(series); }
                    objectName: "calendarDeleteSeries"
                    visible: root.confirming && root.recurring
                    enabled: !root.busy
                    text: qsTr("Entire series")
                }
                Label {
                    id: status
                    objectName: "calendarQuickError"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.errorText || (!root.writable ? qsTr("This calendar is unavailable for editing.")
                        : root.creating && !root.validTime ? qsTr("Choose an end time after the start.") : "")
                    textFormat: Text.PlainText
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                    onTextChanged: { if (status.text) root.reveal(status); }
                    Accessible.role: Accessible.AlertMessage
                }
            }
        }
        BarCalendarAction {
            id: commit
            objectName: "calendarQuickCommit"
            Layout.alignment: Qt.AlignRight
            destructive: !root.creating
            text: root.creating ? (root.busy ? qsTr("Saving…") : qsTr("Save event"))
                : root.busy ? qsTr("Deleting…")
                : !root.confirming ? qsTr("Delete event")
                : root.recurring && series.checked ? qsTr("Delete entire series")
                : root.recurring && occurrence.checked ? qsTr("Delete occurrence") : qsTr("Confirm deletion")
            enabled: root.writable && !root.busy && (root.creating ? title.text.trim().length > 0 && root.validTime
                : !root.confirming || root.deleteScope !== "")
            onClicked: {
                if (root.creating) {
                    root.addRequested(title.text.trim(), allDay.checked,
                        allDay.checked ? "" : start.draftText, allDay.checked ? "" : end.draftText);
                } else if (!root.confirming) {
                    root.confirming = true;
                    // Put focus away from the destructive action before a second press.
                    (root.recurring ? occurrence : back).forceActiveFocus(Qt.OtherFocusReason);
                } else {
                    root.removeRequested(root.deleteScope);
                }
            }
        }
    }
}
