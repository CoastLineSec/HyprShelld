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
            readonly property string countLabel: root.rows.length === 1 ? qsTr("1 event") : qsTr("%1 events").arg(root.rows.length)
            text: root.query.length ? qsTr("Matching events · %1 – %2 · %3")
                .arg(root.startDate.toLocaleDateString(root.displayLocale, Locale.ShortFormat))
                .arg(CalendarLayout.addDays(root.startDate, root.dayCount - 1).toLocaleDateString(root.displayLocale, Locale.ShortFormat))
                .arg(countLabel) : countLabel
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
            spacing: ControlMetrics.panelGap
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            cacheBuffer: 200
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            highlightResizeDuration: 0
            highlight: Rectangle { z: 2; radius: ControlMetrics.fieldRadius; color: "transparent"; border.width: list.activeFocus ? ControlMetrics.focusWidth : 0; border.color: ControlMetrics.focusColor }
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Calendar agenda")
            Accessible.description: qsTr("Use Up and Down to choose an event, then Enter to open it.")
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            Keys.onReturnPressed: if (root.interactionEnabled && currentIndex >= 0 && currentIndex < count) root.eventSelected(root.rows[currentIndex].event)
            Keys.onEnterPressed: if (root.interactionEnabled && currentIndex >= 0 && currentIndex < count) root.eventSelected(root.rows[currentIndex].event)
            ScrollBar.vertical: ShellScrollBar { id: scroll; policy: ScrollBar.AsNeeded }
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
                width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                spacing: 8
                CalendarButton {
                    objectName: "calendarAgendaDay-" + row.modelData.key
                    Layout.fillWidth: true
                    visible: row.modelData.heading
                    flat: !ControlMetrics.precise
                    font.weight: Font.DemiBold
                    text: CalendarLayout.dateFromKey(row.modelData.key).toLocaleDateString(root.displayLocale, Locale.LongFormat)
                    enabled: root.interactionEnabled
                    onClicked: root.daySelected(row.modelData.key)
                }
                CalendarEventRow {
                    objectName: "calendarAgendaEvent-" + event.key
                    event: row.modelData.event
                    enabled: root.interactionEnabled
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
}
