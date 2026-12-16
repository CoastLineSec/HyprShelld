pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "CalendarLayout.js" as CalendarLayout

ShellItemDelegate {
    id: row

    required property var event
    readonly property color sourceColor: event.color || ShellTheme.primary
    readonly property var displayLocale: Qt.locale(ShellTime.localeName)
    readonly property string whenText: timeLabel(event)
    readonly property bool stacked: width < 520 || whenText.length > 29
    Layout.fillWidth: true
    implicitHeight: Math.max(44, details.implicitHeight + topPadding + bottomPadding)
    horizontalPadding: ControlMetrics.precise ? 9 : 12
    verticalPadding: ControlMetrics.precise ? 7 : ControlMetrics.fluid ? 11 : 9
    Accessible.name: event.title + " · " + whenText + " · " + event.sourceName
        + (event.location ? " · " + event.location : "")
        + (event.editable === false ? " · " + qsTr("Read only") : "")

    background: ShellSectionBackground {
        color: row.hovered ? ShellTheme.surfaceHover : ShellTheme.card
        emphasis: row.activeFocus ? ControlMetrics.focusColor
            : ControlMetrics.precise && row.hovered ? ShellTheme.primary : "transparent"
        border.width: row.activeFocus ? ControlMetrics.focusWidth : ControlMetrics.simple && !ControlMetrics.highContrast ? 0 : 1
    }

    contentItem: RowLayout {
        id: details
        spacing: 12
        Rectangle {
            Layout.preferredWidth: ControlMetrics.fluid ? 9 : 3
            Layout.preferredHeight: 9
            Layout.fillHeight: !ControlMetrics.fluid
            radius: ControlMetrics.fluid ? 5 : ControlMetrics.simple ? 2 : 0
            color: row.sourceColor
            border.width: ControlMetrics.highContrast ? 1 : 0
            border.color: ShellTheme.onSurface
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                Layout.fillWidth: true
                text: row.event.title
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                visible: row.stacked
                text: row.whenText
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                text: row.event.sourceName + (row.event.location ? " · " + row.event.location : "")
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                elide: Text.ElideRight
                font.pixelSize: 12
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
