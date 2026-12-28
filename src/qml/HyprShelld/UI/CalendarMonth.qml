pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property date month: new Date()
    property string selectedDate: dateKey(new Date())
    property string today: dateKey(new Date())
    property int firstDayOfWeek: 1
    property var events: []
    property var occupiedDays: []
    property bool miniature: false
    property bool panelStyle: false
    property bool applicationStyle: false
    property bool singleTabStop: false
    property bool singleClickActivates: false
    readonly property bool fullMonth: applicationStyle && !miniature
    readonly property color accent: fullMonth ? ShellTheme.appAccent("Calendard") : ShellTheme.primary
    readonly property int weekCount: fullMonth && cellDate(35).getMonth() !== month.getMonth() ? 5 : 6
    property int weekdayFontSize: miniature ? 10 : fullMonth ? 13 : 11
    property int dayFontSize: miniature ? 11 : 13
    readonly property var locale: Qt.locale(ShellTime.localeName)
    readonly property date firstCell: {
        const date = new Date(2000, 0, 1, 12);
        date.setFullYear(month.getFullYear(), month.getMonth(), 1);
        date.setDate(1 - ((date.getDay() - (firstDayOfWeek % 7) + 7) % 7));
        return date;
    }
    readonly property int cellHeight: miniature ? 30 : Math.max(44, Math.floor((height - 40) / weekCount))
    signal daySelected(string date)
    signal dayActivated(string date)
    implicitWidth: miniature ? 210 : 540
    implicitHeight: miniature ? 206 : 450

    function dateKey(date) {
        return String(date.getFullYear()).padStart(4, "0") + "-"
            + String(date.getMonth() + 1).padStart(2, "0") + "-" + String(date.getDate()).padStart(2, "0");
    }
    function cellDate(index) {
        const value = new Date(firstCell);
        value.setDate(value.getDate() + index);
        return value;
    }
    function eventsForDay(key) {
        const day = key.split("-").map(Number);
        const start = new Date(2000, 0, 1);
        start.setFullYear(day[0], day[1] - 1, day[2]);
        const end = new Date(start);
        end.setDate(end.getDate() + 1);
        return events.filter(event => event.allDay
            ? event.startDate <= key && key < event.endDate
            : new Date(event.start).getTime() < end.getTime() && new Date(event.end).getTime() > start.getTime());
    }
    function moveSelection(index, offset) {
        const target = cellDate(index + offset);
        if (target.getFullYear() < 1900 || target.getFullYear() > 9999)
            return;
        const key = dateKey(target);
        daySelected(key);
        Qt.callLater(focusSelectedDay);
    }
    function focusSelectedDay() {
        if (!visible)
            return;
        for (let index = 0; index < days.count; ++index) {
            if (dateKey(cellDate(index)) === selectedDate) {
                const control = days.itemAt(index);
                if (control && control.enabled)
                    control.forceActiveFocus(Qt.OtherFocusReason);
                return;
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: root.fullMonth ? 12 : 4
        RowLayout {
            Layout.fillWidth: true
            spacing: root.fullMonth ? 0 : root.miniature ? 2 : 4
            Repeater {
                model: 7
                Label {
                    required property int index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    horizontalAlignment: root.fullMonth ? Text.AlignLeft : Text.AlignHCenter
                    leftPadding: root.fullMonth ? 10 : 0
                    text: root.locale.standaloneDayName((root.firstDayOfWeek + index) % 7, Locale.ShortFormat)
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: root.weekdayFontSize
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.fullMonth ? ShellTheme.divider : "transparent"
            radius: ControlMetrics.menuRadius
            GridLayout {
                anchors.fill: parent
                anchors.margins: root.fullMonth ? 1 : 0
                columns: 7
                columnSpacing: root.fullMonth ? 1 : root.miniature ? 2 : 4
                rowSpacing: columnSpacing
                Repeater {
                    id: days
                    model: root.weekCount * 7
                    ShellItemDelegate {
                        id: dayCell
                        required property int index
                        readonly property date cellDate: root.cellDate(index)
                        readonly property string key: root.dateKey(cellDate)
                        readonly property bool currentMonth: cellDate.getMonth() === root.month.getMonth()
                        readonly property bool selected: key === root.selectedDate
                        readonly property bool filled: !root.fullMonth && (root.panelStyle || root.applicationStyle) && selected && ControlMetrics.fluid && !ControlMetrics.highContrast
                        readonly property color selectedInk: filled ? ShellTheme.primaryForeground : ShellTheme.primaryContainerForeground
                        readonly property var dayEvents: root.miniature ? [] : root.eventsForDay(key)
                        // Keep the overflow count beside the date even when the row only fits one chip.
                        readonly property int chipLimit: root.fullMonth && availableHeight >= 77 && width >= 74 ? 3
                            : availableHeight >= (root.fullMonth ? 59 : 55) && width >= 74 ? 2 : availableHeight >= (root.fullMonth ? 40 : 36) ? 1 : 0
                        readonly property bool marked: root.occupiedDays.includes(key)
                        objectName: (root.miniature ? "miniDay-" : "calendarDay-") + key
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: root.cellHeight
                        padding: root.miniature ? 2 : ControlMetrics.precise ? 3 : 4
                        clip: !root.miniature
                        hoverEnabled: true
                        activeFocusOnTab: !root.singleTabStop || selected || activeFocus
                        enabled: cellDate.getFullYear() >= 1900 && cellDate.getFullYear() <= 9999
                        Accessible.name: cellDate.toLocaleDateString(root.locale, Locale.LongFormat)
                            + (key === root.today ? qsTr(" · Today") : "")
                            + (dayEvents.length ? qsTr(" · %1 events").arg(dayEvents.length) : "")
                            + (marked ? qsTr(" · Has events") : "")
                        Accessible.role: Accessible.Button
                        Accessible.selected: selected
                        background: Rectangle {
                            readonly property int corner: root.fullMonth ? ControlMetrics.menuRadius : radius
                            radius: root.fullMonth ? 0 : root.miniature ? ControlMetrics.radius(height) : ControlMetrics.menuRadius
                            topLeftRadius: root.fullMonth && dayCell.index === 0 ? corner : radius
                            topRightRadius: root.fullMonth && dayCell.index === 6 ? corner : radius
                            bottomLeftRadius: root.fullMonth && dayCell.index === days.count - 7 ? corner : radius
                            bottomRightRadius: root.fullMonth && dayCell.index === days.count - 1 ? corner : radius
                            color: root.fullMonth ? (dayCell.selected ? ShellTheme.overlay(root.accent, 0.055, ShellTheme.canvas)
                                : dayCell.hovered ? ShellTheme.surfaceHover : [0, 6].includes(dayCell.cellDate.getDay())
                                    ? ShellTheme.overlay(ShellTheme.onSurface, 0.025, ShellTheme.canvas) : ShellTheme.canvas)
                                : dayCell.filled ? ShellTheme.primary : dayCell.selected ? ShellTheme.primaryContainer
                                : dayCell.hovered ? ShellTheme.surfaceHover : root.panelStyle ? "transparent" : ShellTheme.card
                            border.width: (root.panelStyle || root.applicationStyle) && dayCell.activeFocus ? ControlMetrics.focusWidth
                                : dayCell.activeFocus || (!root.fullMonth && dayCell.key === root.today)
                                || (root.applicationStyle && !root.miniature && (ControlMetrics.precise || ControlMetrics.highContrast))
                                || (ControlMetrics.precise && dayCell.hovered) ? 1 : 0
                            border.color: root.applicationStyle && !dayCell.activeFocus && dayCell.key !== root.today && !dayCell.hovered
                                ? (ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline)
                                : !root.panelStyle && !root.applicationStyle ? ShellTheme.primary
                                : dayCell.filled ? dayCell.selectedInk : ControlMetrics.focusColor
                            opacity: root.fullMonth || dayCell.currentMonth ? 1 : 0.55
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: root.panelStyle ? 3 : 2
                                width: 4
                                height: 4
                                radius: 2
                                visible: dayCell.marked
                                color: dayCell.selected ? dayCell.selectedInk : ShellTheme.primary
                            }
                        }
                        contentItem: ColumnLayout {
                            spacing: 2
                            Label {
                                Layout.fillWidth: !root.fullMonth
                                Layout.preferredWidth: root.fullMonth ? Math.max(21, implicitWidth) : -1
                                Layout.preferredHeight: root.fullMonth ? 21 : -1
                                horizontalAlignment: root.miniature || root.fullMonth ? Text.AlignHCenter : Text.AlignLeft
                                verticalAlignment: Text.AlignVCenter
                                background: Rectangle {
                                    visible: root.fullMonth && dayCell.key === root.today
                                    color: root.accent
                                    radius: height / 2
                                }
                                text: Number(dayCell.cellDate.getDate()).toLocaleString(root.locale, "f", 0)
                                font.family: ShellTheme.fontFamily
                                font.pixelSize: root.dayFontSize
                                font.weight: dayCell.selected || dayCell.key === root.today ? Font.DemiBold : Font.Normal
                                color: root.fullMonth && dayCell.key === root.today ? ShellTheme.primaryForeground
                                    : dayCell.selected ? root.fullMonth ? root.accent : dayCell.selectedInk
                                    : dayCell.currentMonth ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                            }
                            Repeater {
                                model: root.miniature ? [] : dayCell.dayEvents.slice(0, dayCell.chipLimit)
                                Rectangle {
                                    id: eventChip
                                    required property var modelData
                                    readonly property color sourceColor: modelData.color || ShellTheme.primary
                                    objectName: "calendarChip-" + modelData.key
                                    Layout.fillWidth: true
                                    implicitHeight: root.fullMonth ? 16 : 17
                                    radius: ControlMetrics.fluid ? 8 : ControlMetrics.simple ? 4 : 2
                                    border.width: ControlMetrics.highContrast || ControlMetrics.precise ? 1 : 0
                                    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : sourceColor
                                    color: ShellTheme.overlay(sourceColor, 0.12, ShellTheme.card)
                                    Rectangle {
                                        visible: root.fullMonth || ControlMetrics.structured
                                        width: 3
                                        height: parent.height
                                        anchors.left: parent.left
                                        color: ControlMetrics.highContrast ? ShellTheme.onSurface : eventChip.sourceColor
                                    }
                                    Label {
                                        anchors.fill: parent
                                        anchors.leftMargin: root.fullMonth ? 7 : 4
                                        anchors.rightMargin: 4
                                        text: eventChip.modelData.title
                                        textFormat: Text.PlainText
                                        font.pixelSize: root.fullMonth ? 11 : 10
                                        elide: Text.ElideRight
                                        verticalAlignment: Text.AlignVCenter
                                        color: root.fullMonth && !ControlMetrics.highContrast
                                            ? ShellTheme.overlay(ShellTheme.onSurface, 0.22, eventChip.sourceColor) : ShellTheme.onSurface
                                    }
                                }
                            }
                            Item { Layout.fillHeight: true; visible: !root.miniature }
                        }
                        Label {
                            objectName: "calendarOverflow-" + dayCell.key
                            visible: !root.miniature && dayCell.dayEvents.length > dayCell.chipLimit
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: dayCell.padding
                            text: qsTr("+%1").arg(dayCell.dayEvents.length - dayCell.chipLimit)
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            color: dayCell.selected ? dayCell.selectedInk : ShellTheme.accentText
                            Accessible.ignored: true
                        }
                        onClicked: root.singleClickActivates ? root.dayActivated(key) : root.daySelected(key)
                        onDoubleClicked: if (!root.miniature) root.dayActivated(key)
                        Keys.onPressed: event => {
                            if (root.singleClickActivates && event.modifiers === Qt.NoModifier &&
                                (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                                root.dayActivated(key);
                                event.accepted = true;
                            }
                        }
                        Keys.onLeftPressed: root.moveSelection(index, root.LayoutMirroring.enabled ? 1 : -1)
                        Keys.onRightPressed: root.moveSelection(index, root.LayoutMirroring.enabled ? -1 : 1)
                        Keys.onUpPressed: root.moveSelection(index, -7)
                        Keys.onDownPressed: root.moveSelection(index, 7)
                    }
                }
            }
        }
    }
}
