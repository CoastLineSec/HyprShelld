pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "CalendarLayout.js" as CalendarLayout

Item {
    id: root
    property var events: []
    property date startDate: new Date()
    property int dayCount: 42
    property string query: ""
    property bool interactionEnabled: true
    property bool ready: true
    readonly property var displayLocale: Qt.locale(ShellTime.localeName)
    readonly property var rows: CalendarLayout.agendaRows(events, startDate, dayCount, query)
    readonly property alias eventList: list
    signal eventSelected(var event)
    signal daySelected(string key)

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        Label {
            objectName: "calendarAgendaRange"
            Layout.fillWidth: true
            text: (root.query.length ? qsTr("Matching events · %1 – %2") : qsTr("%1 – %2"))
                .arg(root.startDate.toLocaleDateString(root.displayLocale, Locale.ShortFormat))
                .arg(CalendarLayout.addDays(root.startDate, root.dayCount - 1).toLocaleDateString(root.displayLocale, Locale.ShortFormat))
                + qsTr(" · %1 events").arg(root.rows.length)
            wrapMode: Text.WordWrap
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        ListView {
            id: list
            objectName: "calendarAgendaList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: root.rows
            clip: true
            spacing: 10
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            cacheBuffer: 200
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            highlightResizeDuration: 0
            highlight: Rectangle { radius: ControlMetrics.fieldRadius; color: "transparent"; border.width: list.activeFocus ? 2 : 0; border.color: ShellTheme.primary }
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Calendar agenda")
            Accessible.description: qsTr("Use Up and Down to choose an event, then Enter to open it.")
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            Keys.onReturnPressed: if (root.interactionEnabled && currentIndex >= 0 && currentIndex < count) root.eventSelected(root.rows[currentIndex].event)
            Keys.onEnterPressed: if (root.interactionEnabled && currentIndex >= 0 && currentIndex < count) root.eventSelected(root.rows[currentIndex].event)
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            Label {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: root.ready && root.rows.length === 0
                text: root.query.length ? qsTr("No matching events in this date range. Try another search or browse a different range.")
                    : qsTr("A little room ahead. Add an event when you’re ready.")
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
            }
            delegate: ColumnLayout {
                id: row
                required property var modelData
                required property int index
                width: list.width
                spacing: 8
                CalendarButton {
                    objectName: "calendarAgendaDay-" + row.modelData.key
                    Layout.fillWidth: true
                    visible: row.modelData.heading
                    text: CalendarLayout.dateFromKey(row.modelData.key).toLocaleDateString(root.displayLocale, Locale.LongFormat)
                    enabled: root.interactionEnabled
                    onClicked: root.daySelected(row.modelData.key)
                }
                ShellItemDelegate {
                    id: eventRow
                    readonly property var event: row.modelData.event
                    readonly property color sourceColor: event.color || ShellTheme.primary
                    objectName: "calendarAgendaEvent-" + event.key
                    Layout.fillWidth: true
                    implicitHeight: Math.max(80, content.implicitHeight + 24)
                    padding: 12
                    enabled: root.interactionEnabled
                    Accessible.name: event.title + " · " + event.sourceName + " · "
                        + (event.allDay ? qsTr("All day") : ShellTime.formatAccessibleTime(event.start, false))
                    background: Rectangle {
                        radius: ControlMetrics.fieldRadius
                        color: eventRow.hovered ? ShellTheme.surfaceHover : ShellTheme.card
                        border.width: eventRow.activeFocus ? 2
                            : ControlMetrics.precise && eventRow.hovered ? 1 : 0
                        border.color: ShellTheme.primary
                    }
                    contentItem: RowLayout {
                        id: content
                        spacing: 14
                        Rectangle { Layout.preferredWidth: 3; Layout.fillHeight: true; radius: 2; color: eventRow.sourceColor }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label { Layout.fillWidth: true; text: eventRow.event.title; textFormat: Text.PlainText; font.weight: Font.DemiBold; color: ShellTheme.onSurface; wrapMode: Text.WrapAnywhere }
                            Label { Layout.fillWidth: true; text: root.timeLabel(eventRow.event); color: ShellTheme.onSurfaceMuted; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                            Label {
                                Layout.fillWidth: true
                                text: eventRow.event.sourceName + (eventRow.event.location ? " · " + eventRow.event.location : "")
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                elide: Text.ElideRight
                                font.pixelSize: 11
                            }
                        }
                        Label { text: eventRow.event.editable === false ? qsTr("Read only") : "›"; color: ShellTheme.onSurfaceMuted; font.pixelSize: 11 }
                    }
                    onActiveFocusChanged: if (activeFocus) {
                        list.currentIndex = row.index;
                        list.positionViewAtIndex(row.index, ListView.Contain);
                    }
                    Keys.onUpPressed: { list.currentIndex = Math.max(0, row.index - 1); list.forceActiveFocus(); }
                    Keys.onDownPressed: { list.currentIndex = Math.min(list.count - 1, row.index + 1); list.forceActiveFocus(); }
                    onClicked: { list.currentIndex = row.index; root.eventSelected(event); }
                }
            }
        }
    }

    function timeLabel(event) {
        if (event.allDay) {
            const last = CalendarLayout.dateKey(CalendarLayout.addDays(CalendarLayout.dateFromKey(event.endDate), -1));
            return event.startDate === last ? qsTr("All day") : qsTr("All day · %1 – %2")
                .arg(CalendarLayout.dateFromKey(event.startDate).toLocaleDateString(displayLocale, Locale.ShortFormat))
                .arg(CalendarLayout.dateFromKey(last).toLocaleDateString(displayLocale, Locale.ShortFormat));
        }
        const start = new Date(event.start);
        const end = new Date(event.end);
        const multipleDays = CalendarLayout.dateKey(start) !== CalendarLayout.dateKey(end);
        return (multipleDays ? start.toLocaleDateString(displayLocale, Locale.ShortFormat) + " " : "")
            + ShellTime.formatTime(start, false) + " – "
            + (multipleDays ? end.toLocaleDateString(displayLocale, Locale.ShortFormat) + " " : "") + ShellTime.formatTime(end, false);
    }
}
