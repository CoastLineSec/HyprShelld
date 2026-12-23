pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property bool active
    property string weekStart: "follow-region"
    property date currentTime: clock.now
    property date selection: currentTime
    property date browsedMonth: currentTime
    property BarClockSummary clockSummary: null
    property bool initialClock: false
    property bool showingClock: false
    readonly property bool canShowClock: !!clockSummary?.service
    property bool showingAgenda: false
    property string agendaStatus: "idle"
    property bool agendaCached: false
    property bool localEventsVisible: true
    property var occupiedDays: []
    property var events: []
    property string calendarAppRoute: ""
    property var calendarApps: []
    property bool handoffBusy: false
    property string handoffError: ""
    property bool choosingApp: false
    property bool quickWritable: false
    property bool mutationBusy: false
    property string mutationError: ""
    property bool quickOpen: false
    property var quickEntry: null
    readonly property bool canEditDay: active && showingAgenda && localEventsVisible && quickWritable
        && agendaStatus !== "no-calendars" && calendarAppRoute === "calendard"
    readonly property string selectedDate: grid.dateKey(selection)
    readonly property string today: grid.dateKey(currentTime)
    readonly property string firstDate: !active ? "" : grid.firstCell.getFullYear() < 1900
        ? "1900-01-01" : grid.dateKey(grid.firstCell)
    readonly property string lastDate: !active ? "" : grid.cellDate(41).getFullYear() > 9999
        ? "9999-12-31" : grid.dateKey(grid.cellDate(41))
    readonly property string agendaDate: active && showingAgenda ? selectedDate : ""
    readonly property var regionalLocale: Qt.locale(ShellTime.localeName)
    readonly property bool canGoBack: browsedMonth.getFullYear() > 1900 || browsedMonth.getMonth() > 0
    readonly property bool canGoForward: browsedMonth.getFullYear() < 9999 || browsedMonth.getMonth() < 11
    signal timeSettingsRequested()
    signal openDayRequested(string date)
    signal appChoicesRequested()
    signal defaultAppRequested(string desktopId)
    signal addEventRequested(string day, string title, bool allDay, string startTime, string endTime)
    signal deleteEventRequested(string day, var event, string scope)
    signal resetMutationErrorRequested()

    objectName: "barCalendarMonth"
    implicitWidth: FrameGeometry.calendarPanelWidth
    implicitHeight: FrameGeometry.calendarPanelHeight
    clip: true
    focus: true
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function focusCurrentPage() {
        if (!active || !enabled || !visible)
            return;
        if (showingClock)
            (clockPage.item as Item)?.forceActiveFocus(Qt.OtherFocusReason);
        else if (showingAgenda)
            (agendaPage.item as Item)?.forceActiveFocus(Qt.OtherFocusReason);
        else
            grid.focusSelectedDay();
    }
    function canDelete(entry) {
        return canEditDay && !!entry?.deleteToken && !entry.sourceId;
    }
    function editEvent(entry) {
        if (!canEditDay || mutationBusy || (entry && !canDelete(entry)))
            return;
        resetMutationErrorRequested();
        quickEntry = entry;
        quickOpen = true;
    }
    function finishMutation() {
        quickOpen = false;
        quickEntry = null;
    }
    onAgendaDateChanged: finishMutation()
    onLocalEventsVisibleChanged: { if (quickEntry && !localEventsVisible) finishMutation(); }
    onAgendaStatusChanged: { if (quickEntry && agendaStatus === "no-calendars") finishMutation(); }
    function finishChoosingApp() {
        if (choosingApp)
            choosingApp = false;
    }
    onShowingAgendaChanged: { if (!showingAgenda) choosingApp = false; }
    onCalendarAppRouteChanged: {
        if (calendarAppRoute !== "choose") finishChoosingApp();
        if (quickEntry && calendarAppRoute !== "calendard") finishMutation();
    }
    function resetToToday() {
        showingAgenda = false;
        browsedMonth = currentTime;
        selection = currentTime;
        Qt.callLater(focusCurrentPage);
    }
    function resetForOpening() {
        showingClock = initialClock && canShowClock;
        resetToToday();
    }
    function shiftMonth(offset) {
        if ((offset < 0 && !canGoBack) || (offset > 0 && !canGoForward))
            return;
        const target = new Date(browsedMonth.getFullYear(), browsedMonth.getMonth() + offset + 1, 0, 12);
        target.setDate(Math.min(selection.getDate(), target.getDate()));
        browsedMonth = target;
        selection = target;
        Qt.callLater(focusCurrentPage);
    }
    function selectDay(key, openAgenda) {
        // Parse the local civil date without interpreting an ISO date-only string as UTC.
        const parts = key.split("-").map(Number);
        selection = new Date(parts[0], parts[1] - 1, parts[2], 12);
        if (openAgenda)
            showingAgenda = true;
        else
            browsedMonth = selection;
        Qt.callLater(focusCurrentPage);
    }
    function backToMonth() {
        showingAgenda = false;
        Qt.callLater(focusCurrentPage);
    }
    onCanShowClockChanged: if (!canShowClock) showingClock = false
    onShowingClockChanged: Qt.callLater(focusCurrentPage)
    onActiveChanged: {
        if (active)
            resetForOpening();
        else {
            showingClock = false;
            showingAgenda = false;
        }
    }
    // The host enables the controls when its opening animation finishes.
    onEnabledChanged: { if (active && enabled) Qt.callLater(focusCurrentPage); }
    Component.onCompleted: { if (active) resetForOpening(); }

    TimeClock {
        id: clock
        running: root.active && root.visible
    }

    Keys.onPressed: event => {
        if (!root.active || root.showingAgenda || root.showingClock || event.modifiers !== Qt.NoModifier)
            return;
        switch (event.key) {
        case Qt.Key_PageUp: root.shiftMonth(-1); break;
        case Qt.Key_PageDown: root.shiftMonth(1); break;
        case Qt.Key_T: root.resetToToday(); break;
        default: return;
        }
        event.accepted = true;
    }

    ShellScrollView {
        id: viewport
        objectName: "calendarMonthScroll"
        visible: !root.showingAgenda && !root.showingClock
        anchors.fill: parent
        padding: 10
        clip: true
        contentWidth: availableWidth
        contentHeight: body.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        stableGutter: true

        ColumnLayout {
            id: body
            width: viewport.availableWidth
            height: Math.max(header.implicitHeight + grid.implicitHeight + footer.implicitHeight + 2 * spacing
                + (monthStatus.visible ? monthStatus.implicitHeight + spacing : 0),
                root.height - viewport.topPadding - viewport.bottomPadding)
            spacing: ControlMetrics.panelGap / 2

            RowLayout {
                id: header
                Layout.fillWidth: true
                spacing: 4
                BarCalendarAction {
                    objectName: "calendarPreviousMonth"
                    text: root.LayoutMirroring.enabled ? "›" : "‹"
                    arrow: true
                    actionName: qsTr("Previous month")
                    enabled: root.canGoBack
                    onClicked: root.shiftMonth(-1)
                }
                BarPanelHeading {
                    objectName: "calendarMonthTitle"
                    text: root.browsedMonth.toLocaleDateString(root.regionalLocale, "MMMM yyyy")
                    horizontalAlignment: Text.AlignHCenter
                }
                BarCalendarAction {
                    objectName: "calendarNextMonth"
                    text: root.LayoutMirroring.enabled ? "‹" : "›"
                    arrow: true
                    actionName: qsTr("Next month")
                    enabled: root.canGoForward
                    onClicked: root.shiftMonth(1)
                }
            }

            CalendarMonth {
                id: grid
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: implicitHeight
                month: root.browsedMonth
                occupiedDays: root.active ? root.occupiedDays : []
                selectedDate: root.selectedDate
                today: root.today
                firstDayOfWeek: root.weekStart === "monday" ? Locale.Monday
                    : root.weekStart === "sunday" ? Locale.Sunday : root.regionalLocale.firstDayOfWeek
                miniature: true
                panelStyle: true
                singleTabStop: true
                singleClickActivates: true
                weekdayFontSize: ControlMetrics.precise ? 11 : 12
                dayFontSize: ControlMetrics.precise ? 13 : 14
                onDaySelected: key => root.selectDay(key, false)
                onDayActivated: key => root.selectDay(key, true)
            }
            Label {
                id: monthStatus
                objectName: "calendarMonthStatus"
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.agendaStatus === "partial" ? qsTr("Some event dots may be missing")
                    : root.agendaStatus === "unavailable" ? qsTr("Calendar unavailable")
                    : root.agendaCached ? qsTr("Includes cached calendar data") : ""
                font.family: ShellTheme.fontFamily
                font.pixelSize: 12
                color: ShellTheme.onSurfaceMuted
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            RowLayout {
                id: footer
                Layout.fillWidth: true
                BarCalendarAction {
                    objectName: "calendarToday"
                    text: qsTr("Today")
                    enabled: root.selectedDate !== root.today
                    onClicked: root.resetToToday()
                }
                BarCalendarAction {
                    objectName: "calendarClock"
                    visible: root.canShowClock
                    text: qsTr("Clock")
                    onClicked: root.showingClock = true
                }
                Item { Layout.fillWidth: true }
                BarCalendarAction {
                    objectName: "calendarTimeSettings"
                    text: qsTr("Time settings")
                    onClicked: root.timeSettingsRequested()
                }
            }
        }
    }

    Loader {
        id: clockPage
        anchors.fill: parent
        anchors.margins: 10
        active: root.active && root.showingClock && root.canShowClock
        sourceComponent: BarClockPanel {
            summary: root.clockSummary
            onBackRequested: root.showingClock = false
        }
    }

    Loader {
        id: agendaPage
        anchors.fill: parent
        anchors.margins: 10
        active: root.active && root.showingAgenda
        visible: !root.quickOpen
        sourceComponent: FocusScope {
            id: dayPage
            property bool returnToEntries: false
            Connections {
                target: root
                function onQuickOpenChanged() {
                    if (root.quickOpen)
                        dayPage.returnToEntries = !!root.quickEntry;
                    else if (root.showingAgenda)
                        Qt.callLater(dayPage.restoreFocus);
                }
            }
            function restoreFocus() {
                if (!root.active || !root.showingAgenda || root.quickOpen)
                    return;
                const target = returnToEntries && agendaList.count && agendaList.currentIndex >= 0 ? agendaList
                    : addEvent.visible ? addEvent : agendaBack;
                target.forceActiveFocus(Qt.OtherFocusReason);
            }
            Connections {
                target: root
                function onChoosingAppChanged() {
                    if (root.choosingApp)
                        agendaBack.forceActiveFocus(Qt.OtherFocusReason);
                    else if (root.showingAgenda)
                        openCalendar.forceActiveFocus(Qt.OtherFocusReason);
                }
            }
            ColumnLayout {
                anchors.fill: parent
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    BarCalendarAction {
                        id: agendaBack
                        objectName: "calendarAgendaBack"
                        text: qsTr("Back")
                        focus: true
                        onClicked: {
                            if (root.choosingApp)
                                root.finishChoosingApp();
                            else
                                root.backToMonth();
                        }
                    }
                    BarPanelHeading {
                        compact: true
                        text: root.choosingApp ? qsTr("Choose default calendar")
                            : root.selection.toLocaleDateString(root.regionalLocale, Locale.LongFormat)
                        wrapMode: Text.Wrap
                    }
                }
                Label {
                    objectName: "calendarAgendaStatus"
                    Layout.fillWidth: true
                    visible: !root.choosingApp && text.length > 0
                    text: {
                        switch (root.agendaStatus) {
                        case "ready":
                            if (root.events.length) return ""
                            return root.agendaCached ? qsTr("No events found in saved data") : qsTr("No events on this day")
                        case "no-calendars": return qsTr("No calendars selected")
                        case "no-source": return qsTr("No local calendar yet")
                        case "unavailable": return qsTr("Calendar unavailable")
                        case "partial": return qsTr("Some events may be missing")
                        default: return qsTr("Loading events…")
                        }
                    }
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 14
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                ListView {
                    id: agendaList
                    objectName: "calendarDayEvents"
                    visible: !root.choosingApp
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: root.agendaStatus === "ready" || root.agendaStatus === "partial" ? root.events : []
                    spacing: 4
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    activeFocusOnTab: true
                    enabled: count > 0
                    keyNavigationEnabled: true
                    highlightMoveDuration: 0
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Day’s events")
                    ScrollBar.vertical: ShellScrollBar { id: scrollbar; policy: ScrollBar.AsNeeded }
                    Keys.onReturnPressed: openCurrent()
                    Keys.onEnterPressed: openCurrent()
                    Keys.onSpacePressed: openCurrent()
                    function openCurrent() {
                        if (currentIndex >= 0 && currentIndex < count)
                            root.editEvent(root.events[currentIndex]);
                    }
                    delegate: BarPanelCard {
                        id: row
                        required property int index
                        required property var modelData
                        width: Math.max(0, agendaList.width - scrollbar.implicitWidth - 4)
                        height: details.implicitHeight + 12
                        hovered: eventMouse.containsMouse
                        focused: agendaList.activeFocus && ListView.isCurrentItem
                        readonly property bool editable: root.canDelete(modelData)
                        readonly property bool shared: !!modelData.sourceId
                        Accessible.role: editable ? Accessible.Button : Accessible.ListItem
                        Accessible.onPressAction: openEntry()
                        function openEntry() {
                            if (editable) {
                                agendaList.currentIndex = index;
                                root.editEvent(modelData);
                            }
                        }
                        MouseArea {
                            id: eventMouse
                            anchors.fill: parent
                            enabled: row.editable
                            hoverEnabled: true
                            onClicked: row.openEntry()
                        }
                        Accessible.name: eventTime.text + " · " + eventTitle.text
                            + (shared ? " · " + eventSource.text + (cachedLabel.visible ? " · " + cachedLabel.text : "") : "")
                        Column {
                            id: details
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.margins: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Label {
                                id: eventTitle
                                width: parent.width
                                text: row.modelData.title
                                textFormat: Text.PlainText
                                font.family: ShellTheme.fontFamily
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                                color: ShellTheme.onSurface
                                wrapMode: Text.Wrap
                            }
                            RowLayout {
                                width: parent.width
                                spacing: 5
                                Label {
                                    id: eventTime
                                    text: root.eventTimeLabel(row.modelData)
                                    textFormat: Text.PlainText
                                    font.family: ShellTheme.fontFamily
                                    font.pixelSize: 12
                                    color: ShellTheme.onSurfaceMuted
                                    wrapMode: Text.Wrap
                                    Layout.maximumWidth: row.shared ? parent.width * 0.55 : parent.width
                                }
                                Rectangle {
                                    visible: row.shared
                                    implicitWidth: 7
                                    implicitHeight: 7
                                    radius: 4
                                    color: row.modelData.color || ShellTheme.primary
                                }
                                Label {
                                    id: eventSource
                                    objectName: "calendarEventSource"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    visible: row.shared
                                    text: row.modelData.sourceName ?? ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.family: ShellTheme.fontFamily
                                    font.pixelSize: 12
                                    color: ShellTheme.onSurfaceMuted
                                }
                                Label {
                                    id: cachedLabel
                                    objectName: "calendarEventCached"
                                    visible: row.shared && row.modelData.cached === true
                                    text: qsTr("Cached")
                                    font.family: ShellTheme.fontFamily
                                    font.pixelSize: 12
                                    color: ShellTheme.onSurfaceMuted
                                }
                            }
                        }
                    }
                }
                ListView {
                    id: candidates
                    objectName: "calendarAppChoices"
                    visible: root.choosingApp
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: visible ? root.calendarApps : []
                    activeFocusOnTab: true
                    enabled: count > 0
                    keyNavigationEnabled: true
                    boundsBehavior: Flickable.StopAtBounds
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Calendar applications")
                    ScrollBar.vertical: ShellScrollBar { id: choiceScroll }
                    Keys.onReturnPressed: chooseCurrent()
                    Keys.onEnterPressed: chooseCurrent()
                    Keys.onSpacePressed: chooseCurrent()
                    function chooseCurrent() {
                        if (currentIndex >= 0 && currentIndex < count && !root.handoffBusy)
                            root.defaultAppRequested(root.calendarApps[currentIndex].id);
                    }
                    delegate: BarCalendarAction {
                        id: candidate
                        required property var modelData
                        required property int index
                        width: Math.max(0, candidates.width - choiceScroll.implicitWidth)
                        text: modelData.name
                        actionName: qsTr("Use %1 as default calendar").arg(text)
                        activeFocusOnTab: false
                        enabled: !root.handoffBusy
                        onClicked: root.defaultAppRequested(modelData.id)
                        background: ControlSurface {
                            flat: true
                            pressed: candidate.down
                            hovered: candidate.hovered
                            focused: candidates.activeFocus && candidates.currentIndex === candidate.index
                        }
                    }
                    Label {
                        anchors.fill: parent
                        visible: candidates.count === 0
                        text: qsTr("No calendar apps are available to choose. Install an app that opens calendar files.")
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
                Label {
                    objectName: "calendarAppError"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.handoffError
                    textFormat: Text.PlainText
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 13
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: !root.choosingApp
                    spacing: 4
                    BarCalendarAction {
                        id: addEvent
                        objectName: "calendarAddEvent"
                        visible: root.canEditDay
                        enabled: !root.mutationBusy && !root.handoffBusy
                        text: qsTr("Add event")
                        onClicked: root.editEvent(null)
                    }
                    Item { Layout.fillWidth: true }
                    BarCalendarAction {
                        id: openCalendar
                        objectName: "calendarOpenApp"
                        visible: !root.choosingApp && root.calendarAppRoute !== ""
                        enabled: !root.handoffBusy
                        text: root.handoffBusy ? qsTr("Opening calendar…")
                            : root.calendarAppRoute === "calendard" ? qsTr("More details")
                            : root.calendarAppRoute === "external" ? qsTr("Open in default calendar")
                            : qsTr("Choose calendar app")
                        onClicked: {
                            if (root.calendarAppRoute === "choose") {
                                root.appChoicesRequested();
                                root.choosingApp = root.calendarAppRoute === "choose";
                            } else {
                                root.openDayRequested(root.agendaDate);
                            }
                        }
                    }
                }
            }
        }
    }

    Loader {
        anchors.fill: parent
        anchors.margins: 10
        active: root.active && root.showingAgenda && root.quickOpen
        sourceComponent: BarCalendarQuickEvent {
            dayLabel: root.selection.toLocaleDateString(root.regionalLocale, Locale.LongFormat)
            entry: root.quickEntry
            entryTime: entry ? root.eventTimeLabel(entry) : ""
            writable: root.canEditDay
            busy: root.mutationBusy
            errorText: root.calendarAppRoute !== "calendard" ? qsTr("Choose Calendard as your default calendar to save here.")
                : !root.localEventsVisible || root.agendaStatus === "no-calendars" ? qsTr("Show local calendar events to save here.")
                : root.mutationError
            onBackRequested: root.finishMutation()
            onAddRequested: (title, allDay, start, end) => {
                if (root.canEditDay && !busy)
                    root.addEventRequested(root.agendaDate, title, allDay, start, end);
            }
            onRemoveRequested: scope => {
                if (!busy && root.canDelete(root.quickEntry))
                    root.deleteEventRequested(root.agendaDate, root.quickEntry, scope);
            }
        }
    }

    function eventTimeLabel(entry) {
        return entry.allDay ? qsTr("All day") : qsTr("%1 – %2").arg(timeLabel(entry.start)).arg(timeLabel(entry.end));
    }
    function timeLabel(instant) {
        const value = new Date(instant);
        const time = ShellTime.formatTime(value, false);
        return grid.dateKey(value) === selectedDate ? time
            : qsTr("%1 %2").arg(value.toLocaleDateString(regionalLocale, Locale.ShortFormat)).arg(time);
    }
}
