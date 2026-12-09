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
    property bool showingAgenda: false
    property string agendaStatus: "idle"
    property var occupiedDays: []
    property var events: []
    property string calendarAppRoute: ""
    property var calendarApps: []
    property bool handoffBusy: false
    property string handoffError: ""
    property bool choosingApp: false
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
        if (showingAgenda)
            (agendaPage.item as Item)?.forceActiveFocus(Qt.OtherFocusReason);
        else
            grid.focusSelectedDay();
    }
    function finishChoosingApp() {
        if (choosingApp)
            choosingApp = false;
    }
    onShowingAgendaChanged: { if (!showingAgenda) choosingApp = false; }
    onCalendarAppRouteChanged: { if (calendarAppRoute !== "choose") finishChoosingApp(); }
    function resetToToday() {
        showingAgenda = false;
        browsedMonth = currentTime;
        selection = currentTime;
        Qt.callLater(focusCurrentPage);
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
    onActiveChanged: {
        if (active)
            resetToToday();
        else
            showingAgenda = false;
    }
    // The host enables the controls when its opening animation finishes.
    onEnabledChanged: { if (active && enabled) Qt.callLater(focusCurrentPage); }
    Component.onCompleted: { if (active) resetToToday(); }

    TimeClock {
        id: clock
        running: root.active && root.visible
    }

    Keys.onPressed: event => {
        if (!root.active || root.showingAgenda || event.modifiers !== Qt.NoModifier)
            return;
        switch (event.key) {
        case Qt.Key_PageUp: root.shiftMonth(-1); break;
        case Qt.Key_PageDown: root.shiftMonth(1); break;
        case Qt.Key_T: root.resetToToday(); break;
        default: return;
        }
        event.accepted = true;
    }

    component CalendarAction: AbstractButton {
        id: action
        property string actionName: text
        property bool arrow: false
        implicitWidth: Math.max(34, actionLabel.implicitWidth + 16)
        implicitHeight: 34
        hoverEnabled: true
        Accessible.name: actionName
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Text {
            id: actionLabel
            text: action.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: action.arrow ? 22 : 13
            color: !action.enabled ? ShellTheme.onSurfaceDisabled : ShellTheme.primary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 8
            color: action.down ? ShellTheme.surfacePressed : action.hovered ? ShellTheme.surfaceHover : "transparent"
            border.width: action.visualFocus ? 1 : 0
            border.color: ShellTheme.primary
        }
    }

    ScrollView {
        id: viewport
        visible: !root.showingAgenda
        anchors.fill: parent
        padding: 10
        clip: true
        contentWidth: availableWidth
        contentHeight: body.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: body
            width: viewport.availableWidth
            height: Math.max(header.implicitHeight + grid.implicitHeight + footer.implicitHeight + 2 * spacing
                + (monthStatus.visible ? monthStatus.implicitHeight + spacing : 0),
                root.height - viewport.topPadding - viewport.bottomPadding)
            spacing: 4

            RowLayout {
                id: header
                Layout.fillWidth: true
                spacing: 4
                CalendarAction {
                    objectName: "calendarPreviousMonth"
                    text: root.LayoutMirroring.enabled ? "›" : "‹"
                    arrow: true
                    actionName: qsTr("Previous month")
                    enabled: root.canGoBack
                    onClicked: root.shiftMonth(-1)
                }
                Label {
                    objectName: "calendarMonthTitle"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.browsedMonth.toLocaleDateString(root.regionalLocale, "MMMM yyyy")
                    textFormat: Text.PlainText
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    Accessible.role: Accessible.Heading
                }
                CalendarAction {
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
                singleTabStop: true
                singleClickActivates: true
                weekdayFontSize: 12
                dayFontSize: 14
                onDaySelected: key => root.selectDay(key, false)
                onDayActivated: key => root.selectDay(key, true)
            }
            Label {
                id: monthStatus
                objectName: "calendarMonthStatus"
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.agendaStatus === "partial" ? qsTr("Some event dots may be missing")
                    : root.agendaStatus === "unavailable" ? qsTr("Calendar unavailable") : ""
                font.family: ShellTheme.fontFamily
                font.pixelSize: 12
                color: ShellTheme.onSurfaceMuted
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            RowLayout {
                id: footer
                Layout.fillWidth: true
                CalendarAction {
                    objectName: "calendarToday"
                    text: qsTr("Today")
                    enabled: root.selectedDate !== root.today
                    onClicked: root.resetToToday()
                }
                Item { Layout.fillWidth: true }
                CalendarAction {
                    objectName: "calendarTimeSettings"
                    text: qsTr("Time settings")
                    onClicked: root.timeSettingsRequested()
                }
            }
        }
    }

    Loader {
        id: agendaPage
        anchors.fill: parent
        anchors.margins: 10
        active: root.active && root.showingAgenda
        sourceComponent: FocusScope {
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
                    CalendarAction {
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
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.choosingApp ? qsTr("Choose default calendar")
                            : root.selection.toLocaleDateString(root.regionalLocale, Locale.LongFormat)
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                    }
                }
                Label {
                    objectName: "calendarAgendaStatus"
                    Layout.fillWidth: true
                    visible: !root.choosingApp && text.length > 0
                    text: {
                        switch (root.agendaStatus) {
                        case "ready": return root.events.length ? "" : qsTr("No events on this day")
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
                    activeFocusOnTab: count > 0
                    keyNavigationEnabled: true
                    highlightMoveDuration: 0
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Day’s events")
                    ScrollBar.vertical: ScrollBar { id: scrollbar; policy: ScrollBar.AsNeeded }
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        width: Math.max(0, agendaList.width - scrollbar.implicitWidth - 4)
                        height: details.implicitHeight + 12
                        radius: 8
                        color: ShellTheme.card
                        border.color: ShellTheme.primary
                        border.width: agendaList.activeFocus && ListView.isCurrentItem ? 1 : 0
                        Accessible.role: Accessible.ListItem
                        Accessible.name: eventTime.text + " · " + eventTitle.text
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
                            Label {
                                id: eventTime
                                width: parent.width
                                text: row.modelData.allDay ? qsTr("All day") :
                                    qsTr("%1 – %2").arg(root.timeLabel(row.modelData.start)).arg(root.timeLabel(row.modelData.end))
                                textFormat: Text.PlainText
                                font.family: ShellTheme.fontFamily
                                font.pixelSize: 12
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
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
                    ScrollBar.vertical: ScrollBar { id: choiceScroll }
                    Keys.onReturnPressed: chooseCurrent()
                    Keys.onEnterPressed: chooseCurrent()
                    Keys.onSpacePressed: chooseCurrent()
                    function chooseCurrent() {
                        if (currentIndex >= 0 && currentIndex < count && !root.handoffBusy)
                            root.defaultAppRequested(root.calendarApps[currentIndex].id);
                    }
                    delegate: CalendarAction {
                        id: candidate
                        required property var modelData
                        required property int index
                        width: Math.max(0, candidates.width - choiceScroll.implicitWidth)
                        text: modelData.name
                        actionName: qsTr("Use %1 as default calendar").arg(text)
                        activeFocusOnTab: false
                        enabled: !root.handoffBusy
                        onClicked: root.defaultAppRequested(modelData.id)
                        background: Rectangle {
                            radius: 8
                            color: candidate.hovered || candidate.down ? ShellTheme.surfaceHover : "transparent"
                            border.color: ShellTheme.primary
                            border.width: candidates.activeFocus && candidates.currentIndex === candidate.index ? 1 : 0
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
                CalendarAction {
                    id: openCalendar
                    objectName: "calendarOpenApp"
                    Layout.alignment: Qt.AlignRight
                    Layout.maximumWidth: parent.width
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

    function timeLabel(instant) {
        const value = new Date(instant);
        const time = ShellTime.formatTime(value, false);
        return grid.dateKey(value) === selectedDate ? time
            : qsTr("%1 %2").arg(value.toLocaleDateString(regionalLocale, Locale.ShortFormat)).arg(time);
    }
}
