pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "CalendarLayout.js" as CalendarLayout

ShellItemDelegate {
    id: row

    required property var event
    property bool inSidebar: false
    property date currentDate
    readonly property bool inProgress: inSidebar && !event.allDay
        && new Date(event.start) <= currentDate && currentDate < new Date(event.end)
    readonly property color sourceColor: event.color || ShellTheme.primary
    readonly property var displayLocale: Qt.locale(ShellTime.localeName)
    readonly property string whenText: timeLabel(event)
    readonly property bool stacked: width < 520 || whenText.length > 29
    Layout.fillWidth: true
    implicitHeight: Math.max(44, details.implicitHeight + topPadding + bottomPadding)
    horizontalPadding: inSidebar ? 0 : ControlMetrics.precise ? 9 : 12
    verticalPadding: ControlMetrics.precise ? 7 : ControlMetrics.fluid ? 11 : 9
    Accessible.name: event.title + " · " + whenText + " · " + event.sourceName
        + (event.location ? " · " + event.location : "")
        + (event.editable === false ? " · " + qsTr("Read only") : "")

    background: ShellSectionBackground {
        color: row.hovered ? ShellTheme.surfaceHover : row.inSidebar ? "transparent" : ShellTheme.card
        emphasis: row.activeFocus ? ControlMetrics.focusColor
            : ControlMetrics.precise && row.hovered ? ShellTheme.primary : "transparent"
        border.width: row.activeFocus ? ControlMetrics.focusWidth : ControlMetrics.simple && !ControlMetrics.highContrast ? 0 : 1
    }

    contentItem: RowLayout {
        id: details
        spacing: 12
        Rectangle {
            Layout.preferredWidth: ControlMetrics.fluid && !row.inSidebar ? 9 : 3
            Layout.preferredHeight: 9
            Layout.fillHeight: row.inSidebar || !ControlMetrics.fluid
            radius: ControlMetrics.fluid ? 5 : ControlMetrics.simple ? 2 : 0
            color: row.sourceColor
            border.width: ControlMetrics.highContrast ? 1 : 0
            border.color: ShellTheme.onSurface
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: row.inSidebar ? 5 : 2
            RowLayout {
                Layout.fillWidth: true
                visible: row.stacked
                spacing: 8
                Label {
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.max(0, row.width - 95)
                    text: row.whenText
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                    color: ShellTheme.onSurfaceMuted
                }
                Label {
                    visible: row.inProgress
                    text: qsTr("Now")
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
                    font.pixelSize: 11
                    color: row.sourceColor
                    background: Rectangle {
                        color: ShellTheme.selection(row.sourceColor)
                        radius: 6
                    }
                }
                Item { Layout.fillWidth: true }
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: row.event.title
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: row.inSidebar ? 15 : 14
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !row.inSidebar || !!row.event.location
                ShellGlyph {
                    visible: row.inSidebar
                    name: "map-pin"
                    color: ShellTheme.onSurfaceMuted
                    size: 13
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: row.inSidebar ? row.event.location || "" :
                        row.event.sourceName + (row.event.location ? " · " + row.event.location : "")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    elide: Text.ElideRight
                    font.pixelSize: 12
                }
            }
        }
        Label {
            visible: !row.stacked
            text: row.whenText
            color: ShellTheme.onSurface
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        Label {
            visible: !row.inSidebar || row.event.editable === false
            text: row.event.editable === false ? qsTr("Read only") : row.mirrored ? "‹" : "›"
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: row.event.editable === false ? 11 : 17
        }
    }

    function timeLabel(record) {
        if (record.allDay) {
            const last = CalendarLayout.dateKey(CalendarLayout.addDays(CalendarLayout.dateFromKey(record.endDate), -1));
            return record.startDate === last ? qsTr("All day") : qsTr("All day · %1 – %2")
                .arg(CalendarLayout.dateFromKey(record.startDate).toLocaleDateString(displayLocale, Locale.ShortFormat))
                .arg(CalendarLayout.dateFromKey(last).toLocaleDateString(displayLocale, Locale.ShortFormat));
        }
        const start = new Date(record.start);
        const end = new Date(record.end);
        const multipleDays = CalendarLayout.dateKey(start) !== CalendarLayout.dateKey(end);
        return (multipleDays ? start.toLocaleDateString(displayLocale, Locale.ShortFormat) + " " : "")
            + ShellTime.formatTime(start, false) + " – "
            + (multipleDays ? end.toLocaleDateString(displayLocale, Locale.ShortFormat) + " " : "") + ShellTime.formatTime(end, false);
    }
}
