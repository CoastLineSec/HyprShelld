pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "CalendarLayout.js" as CalendarLayout

Item {
    id: root
    property var events: []
    property date startDate: new Date()
    property int dayCount: 7
    property string selectedDate: CalendarLayout.dateKey(startDate)
    property date currentDate: new Date()
    property bool interactionEnabled: true
    property bool canCreate: true
    property int selectedMinute: 540
    property int selectedDay: 0
    property string interactionMessage: ""
    readonly property bool mirrored: LayoutMirroring.enabled
    readonly property int gutter: 68
    readonly property real hourHeight: 72
    readonly property real minuteHeight: hourHeight / 60
    readonly property var locale: Qt.locale(ShellTime.localeName)
    readonly property var rangeEvents: CalendarLayout.eventsInRange(events, startDate, dayCount)
    readonly property var timedRangeEvents: rangeEvents.filter(event => !event.allDay)
    readonly property var allDayRangeEvents: rangeEvents.filter(event => event.allDay)
    readonly property var timedSegments: CalendarLayout.timedSegments(timedRangeEvents.slice(0, 200), startDate, dayCount, 44 / minuteHeight)
    // Keep simultaneous appointments legible. Agenda can show the whole range
    // when a cluster is too dense, without making the timeline unbounded.
    readonly property int columnLimit: Math.max(1, Math.floor(dayWidth / 54))
    readonly property var timedEvents: timedSegments.filter(segment => segment.column < columnLimit).slice(0, 200)
    readonly property var allDayEvents: CalendarLayout.allDaySegments(allDayRangeEvents.slice(0, 200), startDate, dayCount)
    readonly property bool overflow: timedRangeEvents.length > 200 || allDayRangeEvents.length > 200 || timedSegments.length > 200
        || timedSegments.some(segment => segment.column >= columnLimit)
    readonly property int allDayLanes: allDayEvents.reduce((count, event) => Math.max(count, event.lane + 1), 0)
    readonly property real dayWidth: (viewport.contentWidth - scrollGutter) / dayCount
    readonly property int scrollGutter: 14
    readonly property alias timelineFlickable: times
    signal eventSelected(var event)
    signal daySelected(string key)
    signal createRequested(string key, int minute, bool allDay)
    signal changeRequested(var event, var changes)
    signal overflowRequested()

    component EventSurface: Rectangle {
        id: surface

        required property color accent
        required property bool focused
        required property bool hovered
        radius: ControlMetrics.fieldRadius
        color: ControlMetrics.highContrast ? ShellTheme.card
            : ShellTheme.overlay(accent, hovered ? 0.25 : ControlMetrics.structured ? 0.10 : 0.15, ShellTheme.card)
        border.width: focused ? ControlMetrics.focusWidth : ControlMetrics.structured && !ControlMetrics.highContrast ? 0 : 1
        border.color: focused ? ControlMetrics.focusColor : ControlMetrics.highContrast ? ShellTheme.onSurface
            : ControlMetrics.precise ? (hovered ? ShellTheme.primary : accent) : ShellTheme.overlay(accent, 0.5, ShellTheme.card)
        gradient: ControlMetrics.fluid && !ControlMetrics.highContrast ? wash : null
        Gradient {
            id: wash
            GradientStop { position: 0; color: ShellTheme.overlay(surface.accent, 0.13, surface.color) }
            GradientStop { position: 1; color: surface.color }
        }
        Rectangle {
            visible: ControlMetrics.structured && !surface.focused
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: Math.max(0, parent.height - 6)
            radius: 1
            color: ControlMetrics.highContrast ? ShellTheme.onSurface : surface.accent
        }
    }

    function dayX(day) {
        return mirrored ? scrollGutter + (dayCount - day - 1) * dayWidth : day * dayWidth;
    }
    function dayKey(day) { return CalendarLayout.dateKey(CalendarLayout.addDays(startDate, day)); }
    function timeAt(minute) {
        // Axis labels represent wall-clock slots even on a day with a skipped hour.
        const date = new Date(2000, 0, 15);
        date.setHours(Math.floor(minute / 60), minute % 60, 0, 0);
        return date;
    }
    function selectSlot(day, minute) {
        selectedDay = Math.max(0, Math.min(dayCount - 1, day));
        selectedMinute = Math.max(0, Math.min(1425, Math.round(minute / 15) * 15));
        daySelected(dayKey(selectedDay));
        times.forceActiveFocus();
    }
    function showSelection() {
        const top = selectedMinute * minuteHeight;
        if (top < times.contentY)
            times.contentY = top;
        else if (top + 44 > times.contentY + times.height)
            times.contentY = Math.max(0, Math.min(times.contentHeight, top + 44) - times.height);
        const left = dayX(selectedDay);
        if (left < viewport.contentX)
            viewport.contentX = left;
        else if (left + dayWidth > viewport.contentX + viewport.width)
            viewport.contentX = left + dayWidth - viewport.width;
    }
    function syncDay() {
        const day = Array.from({length: dayCount}, (_, index) => dayKey(index)).indexOf(selectedDate);
        if (day < 0 || day === selectedDay)
            return;
        selectedDay = day;
        const left = dayX(day);
        if (left < viewport.contentX || left + dayWidth > viewport.contentX + viewport.width)
            viewport.contentX = Math.max(0, Math.min(viewport.contentWidth - viewport.width,
                left - (viewport.width - dayWidth) / 2));
    }
    function resetScroll() {
        syncDay();
        let minute = 480;
        const todayKey = CalendarLayout.dateKey(currentDate);
        if (Array.from({length: dayCount}, (_, day) => dayKey(day)).indexOf(todayKey) >= 0)
            minute = Math.max(0, currentDate.getHours() * 60 - 60);
        else if (timedEvents.length)
            minute = Math.max(0, Math.min(480, timedEvents[0].startMinute - 30));
        times.contentY = Math.max(0, Math.min(minute * minuteHeight, times.contentHeight - times.height));
        viewport.contentX = Math.max(0, Math.min(viewport.contentWidth - viewport.width,
            dayX(selectedDay) - (viewport.width - dayWidth) / 2));
    }
    function proposeTimed(event, days, minutes, resize) {
        if (!interactionEnabled || event.editable === false || !days && !minutes)
            return;
        // Preserve the instant duration across a move. Native code converts these instants back to the event's zone.
        const start = new Date(event.start);
        const end = new Date(event.end);
        interactionMessage = "";
        const anchor = CalendarLayout.shiftedWallTime(resize ? end : start, days, minutes);
        if (anchor === null) {
            interactionMessage = qsTr("That time is missing or occurs twice because the clocks change. Open the event to choose an unambiguous time.");
            return;
        }
        if (resize) {
            if (anchor > start)
                changeRequested(event, {start: start, end: anchor});
        } else {
            changeRequested(event, {start: anchor, end: new Date(anchor.getTime() + end.getTime() - start.getTime())});
        }
    }
    function proposeAllDay(event, days) {
        if (!interactionEnabled || event.editable === false || !days)
            return;
        changeRequested(event, {
            startDate: CalendarLayout.dateKey(CalendarLayout.addDays(CalendarLayout.dateFromKey(event.startDate), days)),
            endDate: CalendarLayout.dateKey(CalendarLayout.addDays(CalendarLayout.dateFromKey(event.endDate), days))
        });
    }
    onSelectedDateChanged: syncDay()
    onStartDateChanged: {
        interactionMessage = "";
        Qt.callLater(resetScroll);
    }
    onDayCountChanged: Qt.callLater(resetScroll)
    onVisibleChanged: if (visible) Qt.callLater(resetScroll)
    Component.onCompleted: Qt.callLater(resetScroll)

    Label {
        id: interactionNotice
        objectName: "calendarTimelineInteractionNotice"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        visible: root.interactionMessage.length > 0
        text: root.interactionMessage
        wrapMode: Text.WordWrap
        color: ShellTheme.error
        padding: 8
    }
    CalendarButton {
        id: overflowNotice
        objectName: "calendarTimelineOverflow"
        anchors.top: interactionNotice.visible ? interactionNotice.bottom : parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        visible: root.overflow
        text: qsTr("Busy calendar · view all events in Agenda")
        enabled: root.interactionEnabled
        onClicked: root.overflowRequested()
    }
    Flickable {
        id: viewport
        objectName: "calendarTimelineHorizontal"
        anchors.top: root.overflow ? overflowNotice.bottom : interactionNotice.visible ? interactionNotice.bottom : parent.top
        anchors.bottom: parent.bottom
        x: root.mirrored ? 0 : root.gutter
        width: Math.max(1, root.width - root.gutter)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        contentWidth: Math.max(width, root.dayCount * 112 + root.scrollGutter)
        contentHeight: height
        ScrollBar.horizontal: ShellScrollBar { policy: viewport.contentWidth > viewport.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        Column {
            width: viewport.contentWidth
            height: viewport.height - (viewport.contentWidth > viewport.width ? 14 : 0)
            spacing: 0
            Item {
                id: headers
                width: parent.width
                height: 58
                Repeater {
                    model: root.dayCount
                    CalendarButton {
                        required property int index
                        readonly property date date: CalendarLayout.addDays(root.startDate, index)
                        x: root.dayX(index) + 2
                        width: root.dayWidth - 4
                        height: 52
                        objectName: "calendarTimelineDay-" + root.dayKey(index)
                        text: date.toLocaleDateString(root.locale, root.dayCount === 1 ? "dddd d MMMM" : "ddd d")
                        highlighted: root.dayKey(index) === CalendarLayout.dateKey(root.currentDate)
                        enabled: root.interactionEnabled
                        Accessible.name: date.toLocaleDateString(root.locale, Locale.LongFormat)
                        onClicked: root.daySelected(root.dayKey(index))
                    }
                }
            }
            Item {
                id: allDayArea
                width: parent.width
                height: Math.max(44, Math.min(160, parent.height - headers.height - 64, root.allDayLanes * 46 + 4))
                Flickable {
                    id: allDays
                    anchors.fill: parent
                    clip: true
                    contentWidth: width
                    contentHeight: Math.max(44, root.allDayLanes * 46)
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.VerticalFlick
                    ScrollBar.vertical: ShellScrollBar { policy: ScrollBar.AsNeeded }
                    Repeater {
                        model: root.allDayLanes ? 0 : root.dayCount
                        CalendarButton {
                            required property int index
                            objectName: "calendarAllDayCreate-" + root.dayKey(index)
                            x: root.dayX(index) + 2
                            width: root.dayWidth - 4
                            height: 44
                            text: "+"
                            flat: true
                            opacity: hovered || activeFocus ? 1 : 0.35
                            enabled: root.interactionEnabled && root.canCreate
                            Accessible.name: qsTr("New all-day event on %1").arg(CalendarLayout.addDays(root.startDate, index).toLocaleDateString(root.locale, Locale.LongFormat))
                            onClicked: root.createRequested(root.dayKey(index), 540, true)
                        }
                    }
                    Repeater {
                        model: root.allDayEvents
                        ShellItemDelegate {
                            id: allDayEvent
                            required property var modelData
                            readonly property color sourceColor: modelData.event.color || ShellTheme.primary
                            x: root.dayX(root.mirrored ? modelData.day + modelData.span - 1 : modelData.day) + 2
                            y: modelData.lane * 46
                            width: modelData.span * root.dayWidth - 4
                            height: 44
                            objectName: "calendarAllDayEvent-" + modelData.event.key
                            enabled: root.interactionEnabled
                            padding: 10
                            text: (modelData.continuesBefore ? "‹ " : "") + modelData.event.title + (modelData.continuesAfter ? " ›" : "")
                            Accessible.name: modelData.event.title + " · " + qsTr("All day") + " · " + modelData.event.sourceName
                            Accessible.description: qsTr("Open to edit. Alt+Left or Alt+Right moves by one day, then review and save.")
                            background: EventSurface {
                                accent: allDayEvent.sourceColor
                                focused: allDayEvent.activeFocus
                                hovered: allDayEvent.hovered
                            }
                            contentItem: Label { text: allDayEvent.text; textFormat: Text.PlainText; elide: Text.ElideRight; color: ShellTheme.onSurface; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                            onClicked: root.eventSelected(modelData.event)
                            Keys.onPressed: event => {
                                if ((event.modifiers & Qt.AltModifier) && (event.key === Qt.Key_Left || event.key === Qt.Key_Right)) {
                                    root.proposeAllDay(modelData.event, (event.key === Qt.Key_Right ? 1 : -1) * (root.mirrored ? -1 : 1));
                                    event.accepted = true;
                                }
                            }
                            DragHandler {
                                target: null
                                enabled: root.interactionEnabled && allDayEvent.modelData.event.editable !== false
                                yAxis.enabled: false
                                onActiveChanged: {
                                    if (active)
                                        persistentTranslation = Qt.vector2d(0, 0);
                                    else
                                        root.proposeAllDay(allDayEvent.modelData.event, Math.round(persistentTranslation.x / root.dayWidth) * (root.mirrored ? -1 : 1));
                                }
                            }
                        }
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: ShellTheme.outline }
            Flickable {
                id: times
                objectName: "calendarTimelineScroll"
                width: parent.width
                height: Math.max(44, parent.height - headers.height - allDayArea.height - 1)
                contentWidth: width
                contentHeight: 24 * root.hourHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.VerticalFlick
                activeFocusOnTab: true
                Accessible.role: Accessible.Table
                Accessible.name: qsTr("Calendar timeline")
                Accessible.description: qsTr("Arrow keys choose a day and time. Enter creates an event. Open an event to change its exact date and time.")
                ScrollBar.vertical: ShellScrollBar { policy: ScrollBar.AlwaysOn }
                Keys.onPressed: event => {
                    if (event.modifiers !== Qt.NoModifier)
                        return;
                    if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                        root.selectSlot(root.selectedDay, root.selectedMinute + (event.key === Qt.Key_Up ? -30 : 30));
                    } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                        root.selectSlot(root.selectedDay + (event.key === Qt.Key_Right ? 1 : -1) * (root.mirrored ? -1 : 1), root.selectedMinute);
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        if (root.interactionEnabled && root.canCreate)
                            root.createRequested(root.dayKey(root.selectedDay), root.selectedMinute, false);
                    } else {
                        return;
                    }
                    root.showSelection();
                    event.accepted = true;
                }
                Repeater {
                    model: 24
                    Item {
                        id: hourRow
                        required property int index
                        width: times.width
                        height: root.hourHeight
                        y: index * root.hourHeight
                        Rectangle { width: parent.width; height: 1; color: ShellTheme.outline }
                        Rectangle { width: parent.width; y: root.hourHeight / 2; height: 1; color: ShellTheme.outline; opacity: 0.35 }
                    }
                }
                Repeater {
                    model: root.dayCount
                    Item {
                        id: column
                        required property int index
                        x: root.dayX(index)
                        width: root.dayWidth
                        height: times.contentHeight
                        Rectangle { width: 1; height: parent.height; color: ShellTheme.outline; opacity: 0.65 }
                        MouseArea {
                            objectName: "calendarTimeSlots-" + root.dayKey(column.index)
                            anchors.fill: parent
                            enabled: root.interactionEnabled
                            onClicked: mouse => root.selectSlot(column.index, mouse.y / root.minuteHeight)
                            onDoubleClicked: mouse => {
                                root.selectSlot(column.index, mouse.y / root.minuteHeight);
                                if (root.canCreate)
                                    root.createRequested(root.dayKey(column.index), root.selectedMinute, false);
                            }
                        }
                    }
                }
                Rectangle {
                    x: root.dayX(root.selectedDay) + 2
                    y: root.selectedMinute * root.minuteHeight
                    width: root.dayWidth - 4
                    height: Math.min(44, times.contentHeight - y)
                    visible: times.activeFocus
                    color: "transparent"
                    border.color: ControlMetrics.focusColor
                    border.width: ControlMetrics.focusWidth
                    radius: ControlMetrics.fieldRadius
                }
                Repeater {
                    model: root.timedEvents
                    ShellItemDelegate {
                        id: timedEvent
                        required property var modelData
                        readonly property color sourceColor: modelData.event.color || ShellTheme.primary
                        readonly property int columns: Math.min(modelData.columns, root.columnLimit)
                        readonly property int visualColumn: root.mirrored ? columns - modelData.column - 1 : modelData.column
                        objectName: "calendarTimedEvent-" + modelData.day + "-" + modelData.event.key
                        x: root.dayX(modelData.day) + visualColumn * root.dayWidth / columns + 2
                        y: modelData.visualStart * root.minuteHeight
                        width: Math.max(4, root.dayWidth / columns - 4)
                        height: (modelData.visualEnd - modelData.visualStart) * root.minuteHeight
                        padding: Math.min(7, width / 5)
                        enabled: root.interactionEnabled
                        clip: true
                        Accessible.name: modelData.event.title + " · " + modelData.event.sourceName + " · "
                            + ShellTime.formatAccessibleTime(modelData.event.start, false) + " – " + ShellTime.formatAccessibleTime(modelData.event.end, false)
                        Accessible.description: qsTr("Open to edit. Alt+arrows moves; Alt+Shift+Up or Down changes the end. Changes open for review before saving.")
                        ToolTip {
                            visible: timedEvent.hovered
                            delay: 600
                            contentItem: Label {
                                text: timedEvent.Accessible.name
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurface
                            }
                            width: Math.min(340, root.width)
                            background: ShellSectionBackground { border.width: 1 }
                        }
                        background: EventSurface {
                            accent: timedEvent.sourceColor
                            focused: timedEvent.activeFocus
                            hovered: timedEvent.hovered
                        }
                        contentItem: Column {
                            spacing: 2
                            Label { width: parent.width; text: timedEvent.modelData.event.title; textFormat: Text.PlainText; color: ShellTheme.onSurface; font.pixelSize: 11; font.weight: Font.DemiBold; elide: Text.ElideRight }
                            Label {
                                width: parent.width
                                visible: timedEvent.height >= 50
                                text: (timedEvent.modelData.continuesBefore ? "‹ " : "") + ShellTime.formatTime(timedEvent.modelData.event.start, false)
                                    + (timedEvent.modelData.continuesAfter ? " ›" : "")
                                font.pixelSize: 10
                                color: ShellTheme.onSurfaceMuted
                                elide: Text.ElideRight
                            }
                        }
                        onClicked: root.eventSelected(modelData.event)
                        Keys.onPressed: event => {
                            if (!(event.modifiers & Qt.AltModifier))
                                return;
                            const resize = !!(event.modifiers & Qt.ShiftModifier);
                            if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                                root.proposeTimed(modelData.event, 0, event.key === Qt.Key_Down ? 15 : -15, resize);
                                event.accepted = true;
                            } else if (!resize && (event.key === Qt.Key_Left || event.key === Qt.Key_Right)) {
                                root.proposeTimed(modelData.event, (event.key === Qt.Key_Right ? 1 : -1) * (root.mirrored ? -1 : 1), 0, false);
                                event.accepted = true;
                            }
                        }
                        DragHandler {
                            id: moveDrag
                            objectName: "calendarMoveDrag"
                            target: null
                            enabled: root.interactionEnabled && timedEvent.modelData.event.editable !== false && !resizeDrag.active
                            onActiveChanged: {
                                if (active)
                                    persistentTranslation = Qt.vector2d(0, 0);
                                else
                                    root.proposeTimed(timedEvent.modelData.event, Math.round(persistentTranslation.x / root.dayWidth) * (root.mirrored ? -1 : 1),
                                        Math.round(persistentTranslation.y / root.minuteHeight / 15) * 15, false);
                            }
                        }
                        Item {
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width
                            height: 10
                            visible: timedEvent.modelData.event.editable !== false
                            Rectangle { anchors.centerIn: parent; width: Math.min(18, parent.width / 2); height: 2; radius: 1; color: ShellTheme.onSurfaceMuted; opacity: timedEvent.hovered || resizeDrag.active ? 0.7 : 0 }
                            DragHandler {
                                id: resizeDrag
                                objectName: "calendarResizeDrag"
                                target: null
                                xAxis.enabled: false
                                enabled: root.interactionEnabled
                                onActiveChanged: {
                                    if (active)
                                        persistentTranslation = Qt.vector2d(0, 0);
                                    else
                                        root.proposeTimed(timedEvent.modelData.event, 0, Math.round(persistentTranslation.y / root.minuteHeight / 15) * 15, true);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Item {
        id: timeGutter
        objectName: "calendarPinnedTimeGutter"
        x: root.mirrored ? root.width - root.gutter : 0
        y: viewport.y
        width: root.gutter
        height: viewport.height
        Label {
            objectName: "calendarPinnedTimeHeading"
            width: parent.width
            height: headers.height
            text: qsTr("Time")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 11
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        Label {
            objectName: "calendarPinnedAllDayHeading"
            y: headers.height
            width: parent.width
            height: 44
            text: qsTr("All day")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 11
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
        }
        Item {
            y: times.y
            width: parent.width
            height: times.height
            clip: true
            Repeater {
                model: 24
                Label {
                    required property int index
                    objectName: "calendarPinnedHour-" + index
                    y: index * root.hourHeight - times.contentY
                    width: timeGutter.width
                    height: 24
                    text: ShellTime.formatTime(root.timeAt(index * 60), false)
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
