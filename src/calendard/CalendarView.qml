pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "CalendarLayout.js" as CalendarLayout

Item {
    id: root
    required property var calendar
    required property var preferences
    property bool lifecycleBlocked: false
    property date currentDate: new Date()
    property string selectedDate: monthView.dateKey(currentDate)
    property date displayedMonth: dateFromKey(selectedDate)
    property string viewMode: preferences.defaultView || "month"
    property string searchQuery: ""
    property string requestedDate: ""
    property var requestedMailEvent: ({})
    property bool reviewingMailEvent: false
    readonly property bool mailEditorAvailable: calendar.ready && preferences.available && !preferences.busy
        && !lifecycleBlocked && !editor.visible && !preferencesDialog.visible && !closeDialog.visible
    readonly property bool mailReviewReady: !!requestedMailEvent?.mailKey && !reviewingMailEvent
        && mailEditorAvailable && !calendar.busy
    readonly property var modes: ["month", "week", "day", "agenda"]
    readonly property var viewLabels: [qsTr("Month"), qsTr("Week"), qsTr("Day"), qsTr("Agenda")]
    readonly property int viewIndex: modes.indexOf(viewMode)
    readonly property int inset: narrow ? 12 : ControlMetrics.precise ? 16 : ControlMetrics.fluid ? 24 : 20
    readonly property color accent: ShellTheme.appAccent("Calendard")
    property bool searching: false
    property var hiddenCalendars: []
    readonly property var displayedEvents: hiddenCalendars.length
        ? calendar.events.filter(event => !hiddenCalendars.includes(event.sourceId)) : calendar.events
    readonly property bool compact: width < 900
    readonly property bool narrow: width < 660
    readonly property bool unsavedChanges: editor.dirty || preferencesDialog.dirty
    readonly property bool editorOpen: editor.visible
    readonly property var locale: Qt.locale(ShellTime.localeName)
    readonly property int firstDayOfWeek: preferences.weekStart === "monday" ? 1
        : preferences.weekStart === "sunday" ? 7 : locale.firstDayOfWeek
    readonly property var dayEvents: monthView.eventsForDay(selectedDate)
    readonly property var calendarGroups: groupedCalendars()
    readonly property bool hasWritableCalendar: calendar.calendars.some(source => source.writable === true)
    readonly property alias eventEditor: editor
    readonly property alias preferencesEditor: preferencesDialog
    readonly property alias monthCalendar: monthView
    readonly property alias timelineCalendar: timeline
    readonly property alias agendaCalendar: agenda
    readonly property date rangeStart: {
        let date = viewMode === "month" ? new Date(monthView.firstCell)
            : viewMode === "week" ? CalendarLayout.weekStart(dateFromKey(selectedDate), firstDayOfWeek)
            : dateFromKey(selectedDate);
        date = CalendarLayout.midnight(date);
        if (date.getFullYear() < 1900)
            date.setFullYear(1900, 0, 1);
        return date;
    }
    readonly property int rangeDays: {
        const count = viewMode === "day" ? 1 : viewMode === "week" ? 7 : 42;
        if (rangeStart.getFullYear() !== 9999)
            return count;
        const start = Date.UTC(9999, rangeStart.getMonth(), rangeStart.getDate());
        return Math.min(count, (Date.UTC(10000, 0, 1) - start) / 86400000);
    }
    readonly property date rangeEnd: CalendarLayout.addDays(rangeStart, rangeDays)
    readonly property string rangeTitle: viewMode === "month" ? displayedMonth.toLocaleDateString(locale, "MMMM yyyy")
        : viewMode === "day" ? dateFromKey(selectedDate).toLocaleDateString(locale, "ddd d MMMM yyyy")
        : rangeStart.toLocaleDateString(locale, "d MMM") + " – " + CalendarLayout.addDays(rangeEnd, -1).toLocaleDateString(locale, "d MMM yyyy")
    signal closeRequested()

    function groupedCalendars() {
        const groups = [];
        for (const source of calendar.calendars) {
            const id = source.local ? "local" : source.accountId;
            let group = groups.find(candidate => candidate.id === id);
            if (!group) {
                group = {id: id, name: source.local ? qsTr("On this computer")
                    : source.accountName || qsTr("Retained calendars"), sources: []};
                groups.push(group);
            }
            group.sources.push(source);
        }
        return groups;
    }
    function sourceStatus(source) {
        switch (source.status) {
        case "local": return qsTr("Local calendar");
        case "online": return source.readOnly ? qsTr("Online · read only") : qsTr("Online");
        case "offline": return qsTr("Offline · downloaded events retained");
        case "paused": return qsTr("Sharing paused · downloaded events retained");
        case "pause-unconfirmed": return qsTr("Pause not confirmed");
        case "locked": return qsTr("Keyring locked");
        case "reconnect-required": return qsTr("Reconnect in Online Accounts");
        case "source-changed": return qsTr("Calendar connection changed");
        default: return qsTr("Calendar unavailable");
        }
    }

    function dateFromKey(key) { return CalendarLayout.dateFromKey(key); }
    function validDay(key) {
        const date = dateFromKey(key);
        return date.getFullYear() >= 1900 && date.getFullYear() <= 9999 && CalendarLayout.dateKey(date) === key;
    }
    function selectDay(key) {
        if (!validDay(key))
            return;
        const date = dateFromKey(key);
        selectedDate = key;
        if (date.getMonth() !== displayedMonth.getMonth() || date.getFullYear() !== displayedMonth.getFullYear())
            displayedMonth = date;
    }
    function applyRequestedDate() {
        if (!requestedDate || lifecycleBlocked || editor.visible || preferencesDialog.visible || closeDialog.visible)
            return;
        const day = requestedDate;
        requestedDate = "";
        if (!validDay(day))
            return;
        searchField.clear();
        searchDelay.stop();
        searchQuery = "";
        drawer.close();
        selectDay(day);
        setView("day");
    }
    onRequestedDateChanged: applyRequestedDate()
    onLifecycleBlockedChanged: if (!lifecycleBlocked) Qt.callLater(applyRequestedDate)

    // Keep the request pending while a user works on another draft. Check
    // the saved calendars only when we are ready to present the result.
    onMailReviewReadyChanged: if (mailReviewReady) Qt.callLater(reviewMailEvent)
    function reviewMailEvent() {
        if (!mailReviewReady)
            return;
        reviewingMailEvent = true;
        calendar.reviewMailEvent(requestedMailEvent);
    }
    function presentMailEvent(draft, existing) {
        if (!reviewingMailEvent)
            return;
        reviewingMailEvent = false;
        if (!draft.mailKey) {
            requestedMailEvent = {};
            return;
        }
        // A dialog may have opened during the lookup. Recheck after it
        // closes so we never replace edits or open a stale event.
        if (!mailEditorAvailable || draft.mailKey !== requestedMailEvent.mailKey)
            return;
        requestedMailEvent = {};
        requestedDate = existing.uid && draft.action !== "update" ? existing.startDate : draft.displayDate;
        editor.reviewMailEvent(draft, existing, preferences.mailCalendarDestination?.() || "local");
    }

    function moveMonth(offset) {
        const date = new Date(displayedMonth);
        date.setDate(1);
        date.setMonth(date.getMonth() + offset);
        if (date.getFullYear() >= 1900 && date.getFullYear() <= 9999)
            selectDay(monthView.dateKey(date));
    }
    function setView(mode) {
        if (modes.includes(mode) && !lifecycleBlocked)
            viewMode = mode;
    }
    function moveRange(offset) {
        if (viewMode === "month")
            moveMonth(offset);
        else
            selectDay(CalendarLayout.dateKey(CalendarLayout.addDays(dateFromKey(selectedDate), offset * (viewMode === "week" ? 7 : viewMode === "agenda" ? 42 : 1))));
    }
    function today() { selectDay(monthView.dateKey(currentDate)); }
    function refresh() {
        if (!calendar.ready || lifecycleBlocked)
            return;
        calendar.refreshRange(rangeStart, rangeEnd);
    }
    function newEventAt(key, minute, allDay) {
        if (!calendar.ready || calendar.busy || !hasWritableCalendar || !preferences.available || lifecycleBlocked || editor.visible || preferencesDialog.visible)
            return;
        if (!validDay(key))
            return;
        editor.createForDate(key, preferences.defaultDurationMinutes, minute, allDay);
    }
    function newEvent() { newEventAt(selectedDate, 540, false); }
    function openEvent(event) {
        if (!lifecycleBlocked && !calendar.busy && !editor.visible && !preferencesDialog.visible)
            editor.edit(event);
    }
    function stageChange(event, changes) {
        if (!lifecycleBlocked && !calendar.busy && calendar.ready && preferences.available
                && event.editable !== false && !editor.visible && !preferencesDialog.visible)
            editor.stageEventChanges(event, changes);
    }
    function requestClose() {
        if (calendar.busy || preferences.busy || lifecycleBlocked)
            return false;
        if (unsavedChanges) {
            closeDialog.open();
            return false;
        }
        return true;
    }
    onRangeStartChanged: Qt.callLater(refresh)
    onRangeDaysChanged: Qt.callLater(refresh)
    Component.onCompleted: Qt.callLater(refresh)
    Connections {
        target: root.calendar
        function onReadyChanged() { if (root.calendar.ready) root.refresh(); }
        function onMailEventReviewed(draft, existing) { root.presentMailEvent(draft, existing); }
    }
    Timer {
        interval: 30000
        running: root.visible
        repeat: true
        onTriggered: root.currentDate = new Date()
    }

    Component {
        id: agendaContent
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                visible: root.selectedDate === monthView.dateKey(root.currentDate)
                text: qsTr("Today")
                color: root.accent
                font.weight: Font.DemiBold
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.dateFromKey(root.selectedDate).toLocaleDateString(root.locale, "dddd, MMMM d")
                color: ShellTheme.onSurface
                font.pixelSize: 20
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                Layout.bottomMargin: 7
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 76
                visible: root.dayEvents.length === 0 && root.calendar.ready
                color: ShellTheme.card
                radius: ControlMetrics.menuRadius
                Label {
                    anchors.fill: parent; anchors.margins: 18
                    text: qsTr("A little room in your day. Add an event when you’re ready.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Repeater {
                model: canvasScroll.visible ? root.dayEvents.slice(0, 100) : []
                CalendarEventRow {
                    required property var modelData
                    event: modelData
                    inSidebar: !root.compact
                    currentDate: root.currentDate
                    objectName: "calendarEvent-" + modelData.key
                    enabled: !root.lifecycleBlocked && !root.calendar.busy
                    onClicked: root.openEvent(modelData)
                }
            }
            CalendarButton {
                Layout.fillWidth: true
                visible: root.dayEvents.length > 100
                text: qsTr("View all %1 events in Agenda").arg(root.dayEvents.length)
                onClicked: root.setView("agenda")
            }
        }
    }

    Component {
        id: sidebarContent
        ColumnLayout {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            spacing: 10
            ShellScrollView {
                id: agendaScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 48
                visible: !root.compact && canvasScroll.visible && !drawer.visible
                revealFocus: true
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Loader {
                    width: agendaScroll.availableWidth
                    sourceComponent: agendaContent
                    active: agendaScroll.visible
                }
            }
            Label {
                Layout.fillWidth: true
                visible: !agendaScroll.visible && root.height >= 660
                text: root.displayedMonth.toLocaleDateString(root.locale, "MMMM yyyy")
                font.pixelSize: 13
                color: ShellTheme.onSurfaceMuted
            }
            CalendarMonth {
                Layout.fillWidth: true
                Layout.preferredHeight: 214
                visible: !agendaScroll.visible && root.height >= 660
                miniature: true
                singleTabStop: true
                applicationStyle: true
                month: root.displayedMonth
                selectedDate: root.selectedDate
                today: monthView.dateKey(root.currentDate)
                firstDayOfWeek: root.firstDayOfWeek
                onDaySelected: date => { root.selectDay(date); drawer.close(); }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: ShellTheme.divider
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: qsTr("Calendars")
                    Layout.fillWidth: true
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    Accessible.role: Accessible.Heading
                }
                ShellAction {
                    objectName: "calendarPreferencesButton"
                    glyph: "settings"
                    hint: qsTr("Preferences")
                    enabled: !root.lifecycleBlocked && !editor.visible
                    onClicked: { drawer.close(); preferencesDialog.showPreferences(); }
                }
                ShellAction {
                    objectName: "calendarAccountsButton"
                    glyph: "plus"
                    hint: qsTr("Online Accounts")
                    enabled: !root.lifecycleBlocked
                    onClicked: { drawer.close(); root.preferences.openAccountsSettings(); }
                }
            }
            ShellScrollView {
                id: sourcesScroll
                stableGutter: true
                Layout.preferredHeight: Math.min(180, Math.max(92, contentHeight))
                revealFocus: true
                objectName: "calendarSourcesScroll"
                Layout.fillWidth: true
                Layout.fillHeight: !agendaScroll.visible
                Layout.minimumHeight: 44
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: sourcesScroll.availableWidth
                    spacing: 18
                    Repeater {
                        model: root.calendarGroups
                        ColumnLayout {
                            id: sourceGroup
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.fillWidth: true
                                visible: sourceGroup.modelData.id !== "local" || root.calendarGroups.length > 1
                                text: sourceGroup.modelData.name
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Repeater {
                                model: sourceGroup.modelData.sources
                                RowLayout {
                                    id: sourceRow
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 10
                                    CheckBox {
                                        id: sourceCheck
                                        objectName: "calendarSourceIndicator-" + sourceRow.modelData.sourceId
                                        Layout.alignment: Qt.AlignTop
                                        padding: 1
                                        implicitWidth: 18
                                        implicitHeight: 18
                                        enabled: !root.lifecycleBlocked
                                        checked: !root.hiddenCalendars.includes(sourceRow.modelData.sourceId)
                                        Accessible.name: qsTr("Show %1").arg(sourceRow.modelData.name)
                                        onToggled: {
                                            const id = sourceRow.modelData.sourceId;
                                            root.hiddenCalendars = checked ? root.hiddenCalendars.filter(key => key !== id)
                                                : root.hiddenCalendars.concat([id]);
                                        }
                                        indicator: Rectangle {
                                            implicitWidth: 16
                                            implicitHeight: 16
                                            color: sourceCheck.checked ? (sourceRow.modelData.color || root.accent) : "transparent"
                                            border.width: sourceCheck.visualFocus ? 2 : !sourceCheck.checked || ControlMetrics.highContrast ? 1 : 0
                                            border.color: sourceCheck.visualFocus ? ControlMetrics.focusColor : ShellTheme.onSurfaceMuted
                                            radius: 4
                                            ShellGlyph {
                                                visible: sourceCheck.checked
                                                anchors.centerIn: parent
                                                name: "check"
                                                size: 13
                                                color: parent.color.hslLightness > 0.5 ? "black" : "white"
                                            }
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label {
                                            objectName: "calendarSourceName-" + sourceRow.modelData.sourceId
                                            Layout.fillWidth: true
                                            text: sourceRow.modelData.name
                                            textFormat: Text.PlainText
                                            wrapMode: Text.WrapAnywhere
                                            color: ShellTheme.onSurface
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            visible: sourceRow.modelData.status !== "local"
                                            text: root.sourceStatus(sourceRow.modelData)
                                            wrapMode: Text.WordWrap
                                            color: ShellTheme.onSurfaceMuted
                                            font.pixelSize: 11
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            visible: !!sourceRow.modelData.error
                                            text: sourceRow.modelData.error || ""
                                            textFormat: Text.PlainText
                                            wrapMode: Text.WrapAnywhere
                                            color: ShellTheme.error
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ShellAppHeader {
        id: titleBar
        width: parent.width
        appId: "Calendard"
        BusyIndicator {
            running: root.calendar.busy
            visible: running && !root.narrow
            implicitWidth: 24
            implicitHeight: 24
        }
        ShellAction {
            objectName: "calendarSidebarButton"
            visible: root.compact || root.height >= 660
            glyph: "panel-left"
            hint: qsTr("Open calendar sidebar")
            enabled: !root.lifecycleBlocked
            onClicked: drawer.open()
        }
        ShellAction {
            objectName: "calendarRefresh"
            glyph: "refresh-cw"
            hint: qsTr("Refresh")
            enabled: root.calendar.ready && !root.calendar.busy && !root.lifecycleBlocked
            onClicked: root.refresh()
        }
        ShellAction {
            visible: !root.narrow
            glyph: "search"
            hint: qsTr("Search this range")
            enabled: !root.lifecycleBlocked
            onClicked: {
                if (searchField.visible) {
                    searchField.clear();
                    root.searching = false;
                } else {
                    root.searching = true;
                    searchField.forceActiveFocus(Qt.ShortcutFocusReason);
                }
            }
        }
        ShellAction {
            objectName: "calendarNewEvent"
            glyph: "plus"
            text: root.narrow ? "" : hint
            hint: qsTr("New event")
            accent: root.accent
            enabled: root.calendar.ready && root.hasWritableCalendar && !root.calendar.busy && root.preferences.available && !root.lifecycleBlocked
            onClicked: root.newEvent()
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.topMargin: titleBar.height
        spacing: 0
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            Layout.margins: root.inset
            spacing: 16
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label {
                    Layout.fillWidth: root.narrow
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.max(100, parent.width - (views.visible ? 450 : 300))
                    Layout.rightMargin: 6
                    text: root.rangeTitle
                    color: ShellTheme.onSurface
                    objectName: "calendarRangeTitle"
                    font.pixelSize: root.narrow ? 20 : ControlMetrics.precise ? 22 : 25
                    font.weight: Font.DemiBold
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 16
                    Accessible.role: Accessible.Heading
                    elide: Text.ElideRight
                }
                ShellAction {
                    objectName: "calendarPreviousMonth"
                    glyph: "chevron-left"
                    hint: root.viewMode === "month" ? qsTr("Previous month") : qsTr("Previous date range")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.moveRange(-1)
                }
                ShellAction {
                    objectName: "calendarToday"
                    text: qsTr("Today")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.today()
                }
                ShellAction {
                    objectName: "calendarNextMonth"
                    glyph: "chevron-right"
                    hint: root.viewMode === "month" ? qsTr("Next month") : qsTr("Next date range")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.moveRange(1)
                }
                Item { Layout.fillWidth: true; visible: !root.narrow }
                ShellComboBox {
                    objectName: "calendarViewSelector"
                    Layout.preferredWidth: root.narrow ? 108 : 130
                    visible: !views.visible
                    model: root.viewLabels
                    currentIndex: root.viewIndex
                    enabled: !root.lifecycleBlocked
                    Accessible.name: qsTr("Calendar view")
                    onActivated: index => root.setView(root.modes[index])
                }
                ShellTabBar {
                    id: views
                    objectName: "calendarViewTabs"
                    visible: root.width >= 945 || (root.width >= 760 && root.compact)
                    enabled: !root.lifecycleBlocked
                    Layout.preferredWidth: 268
                    Layout.preferredHeight: 33
                    currentIndex: root.viewIndex
                    Accessible.name: qsTr("Calendar view")
                    // Selection follows both pointer clicks and TabBar's keyboard navigation.
                    onCurrentIndexChanged: if (visible && activeFocus && currentIndex >= 0 && currentIndex !== root.viewIndex)
                        root.setView(root.modes[currentIndex])
                    Repeater {
                        model: root.viewLabels
                        ShellTabButton {
                            required property string modelData
                            required property int index
                            implicitHeight: 33
                            font.pixelSize: 13
                            text: modelData
                            objectName: "calendarMode-" + root.modes[index]
                            onClicked: root.setView(root.modes[index])
                        }
                    }
                }
            }
            ShellSearchField {
                id: searchField
                visible: root.searching || !!text || root.narrow
                Layout.fillWidth: true
                objectName: "calendarSearch"
                maximumLength: 256
                placeholderText: qsTr("Search this range")
                Accessible.name: qsTr("Search titles, places or calendars in this range")
                enabled: !root.lifecycleBlocked
                onTextChanged: {
                    if (!text.trim().length) {
                        searchDelay.stop();
                        root.searchQuery = "";
                    } else {
                        searchDelay.restart();
                    }
                }
            }
            Timer { id: searchDelay; interval: 200; onTriggered: root.searchQuery = searchField.text.trim() }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: statusRow.implicitHeight + 20
                visible: !!root.calendar.errorMessage || !root.calendar.ready || root.lifecycleBlocked
                    || !root.preferences.available || !!root.preferences.errorMessage || !!root.calendar.notice
                radius: ControlMetrics.menuRadius
                color: root.calendar.errorMessage ? ShellTheme.errorContainer : ShellTheme.card
                RowLayout {
                    id: statusRow
                    anchors.fill: parent; anchors.margins: 10
                    Label {
                        objectName: "calendarStatusText"
                        Layout.fillWidth: true
                        text: root.calendar.errorMessage || root.preferences.errorMessage
                            || (root.lifecycleBlocked ? qsTr("Calendard is being disabled.")
                            : !root.preferences.available ? qsTr("Calendard preferences are unavailable. Saved events remain visible; changes are paused until the connection returns.")
                            : !root.calendar.ready ? qsTr("Opening your calendars…") : root.calendar.notice)
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: root.calendar.errorMessage ? ShellTheme.errorContainerForeground : ShellTheme.onSurfaceMuted
                    }
                    CalendarButton {
                        objectName: "calendarRetry"
                        visible: !!root.calendar.errorMessage
                        text: qsTr("Retry")
                        implicitHeight: 44
                        enabled: !root.calendar.busy && !root.lifecycleBlocked
                        onClicked: root.calendar.ready ? root.refresh() : root.calendar.initialize()
                    }
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ShellScrollView {
                    id: canvasScroll
                    revealFocus: true
                    stableGutter: root.compact
                    objectName: "calendarCanvasScroll"
                    anchors.fill: parent
                    visible: root.viewMode === "month" && !root.searchQuery.length
                    clip: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: canvasScroll.availableWidth
                        spacing: ControlMetrics.panelGap + 6
                        CalendarMonth {
                            id: monthView
                            applicationStyle: true
                            singleTabStop: true
                            objectName: "calendarMonth"
                            Layout.fillWidth: true
                            Layout.preferredHeight: root.compact ? Math.max(320, Math.min(580, canvasScroll.availableHeight * 0.64))
                                : Math.max(314, canvasScroll.availableHeight)
                            month: root.displayedMonth
                            selectedDate: root.selectedDate
                            today: dateKey(root.currentDate)
                            firstDayOfWeek: root.firstDayOfWeek
                            events: canvasScroll.visible ? root.displayedEvents : []
                            enabled: !root.lifecycleBlocked
                            onDayActivated: date => { root.selectDay(date); root.setView("day"); }
                            onDaySelected: date => {
                                root.selectDay(date);
                                if (root.narrow)
                                    Qt.callLater(() => {
                                        const viewport = canvasScroll.contentItem as Flickable;
                                        if (viewport)
                                            viewport.contentY = Math.max(0, Math.min(dayAgenda.y,
                                                viewport.contentHeight - canvasScroll.availableHeight));
                                    });
                            }
                        }
                        Loader {
                            id: dayAgenda
                            active: root.compact
                            visible: active
                            Layout.fillWidth: true
                            sourceComponent: agendaContent
                        }
                    }
                }
                CalendarTimeline {
                    id: timeline
                    objectName: "calendarTimeline"
                    anchors.fill: parent
                    visible: (root.viewMode === "day" || root.viewMode === "week") && !root.searchQuery.length
                    events: visible ? root.displayedEvents : []
                    startDate: root.rangeStart
                    dayCount: root.viewMode === "week" ? root.rangeDays : 1
                    selectedDate: root.selectedDate
                    currentDate: root.currentDate
                    interactionEnabled: !root.lifecycleBlocked && !root.calendar.busy
                    canCreate: root.calendar.ready && root.hasWritableCalendar && root.preferences.available
                    onDaySelected: key => root.selectDay(key)
                    onCreateRequested: (key, minute, allDay) => root.newEventAt(key, minute, allDay)
                    onEventSelected: event => root.openEvent(event)
                    onChangeRequested: (event, changes) => root.stageChange(event, changes)
                    onOverflowRequested: {
                        root.selectDay(CalendarLayout.dateKey(root.rangeStart));
                        root.setView("agenda");
                    }
                }
                CalendarAgenda {
                    id: agenda
                    objectName: "calendarAgenda"
                    anchors.fill: parent
                    visible: root.viewMode === "agenda" || root.searchQuery.length > 0
                    events: visible ? root.displayedEvents : []
                    startDate: root.rangeStart
                    dayCount: root.rangeDays
                    query: root.searchQuery
                    ready: root.calendar.ready
                    interactionEnabled: !root.lifecycleBlocked && !root.calendar.busy
                    onEventSelected: event => root.openEvent(event)
                    onDaySelected: key => root.requestedDate = key
                }
            }
        }
        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: Math.min(360, Math.round(root.width * 0.28))
            Layout.fillHeight: true
            color: ShellTheme.sidebar
            Rectangle { width: 1; height: parent.height; color: ShellTheme.divider }
            Loader {
                anchors.fill: parent
                anchors.margins: root.inset
                sourceComponent: sidebarContent
                active: parent.visible
            }
        }
    }
    Drawer {
        id: drawer
        objectName: "calendarSidebar"
        width: Math.min(290, root.width - 48)
        height: root.height
        edge: root.LayoutMirroring.enabled ? Qt.RightEdge : Qt.LeftEdge
        background: Rectangle { color: ShellTheme.well }
        Loader { anchors.fill: parent; anchors.margins: 24; sourceComponent: sidebarContent; active: drawer.visible }
    }
    CalendarEventEditor {
        id: editor
        onClosed: Qt.callLater(root.applyRequestedDate)
        parent: Overlay.overlay
        calendar: root.calendar
        lifecycleBlocked: root.lifecycleBlocked
        configurationAvailable: root.preferences.available
        mirroredLayout: root.LayoutMirroring.enabled
    }
    CalendarPreferences {
        id: preferencesDialog
        onClosed: Qt.callLater(root.applyRequestedDate)
        parent: Overlay.overlay
        preferences: root.preferences
        lifecycleBlocked: root.lifecycleBlocked
        mirroredLayout: root.LayoutMirroring.enabled
    }
    ShellAppDialog {
        id: closeDialog
        onClosed: Qt.callLater(root.applyRequestedDate)
        objectName: "calendarCloseDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(380, parent ? parent.width - 24 : 380)
        height: Math.min(220, parent ? parent.height - 24 : 220)
        title: qsTr("Close without saving?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        contentItem: Label { text: qsTr("Your unsaved changes will be lost. Saved events and preferences will be kept."); wrapMode: Text.WordWrap; color: ShellTheme.onSurface }
        onDiscarded: { editor.close(); preferencesDialog.close(); root.closeRequested(); }
    }
    Shortcut { sequences: [StandardKey.New]; enabled: root.visible && !editor.visible && !preferencesDialog.visible; onActivated: root.newEvent() }
    Shortcut { sequences: [StandardKey.Find]; enabled: root.visible && !editor.visible && !preferencesDialog.visible; onActivated: { root.searching = true; searchField.forceActiveFocus(); } }
    Shortcut { sequence: "Alt+Left"; enabled: root.visible && !editor.visible && !preferencesDialog.visible && !timeline.visible; onActivated: root.moveRange(root.LayoutMirroring.enabled ? 1 : -1) }
    Shortcut { sequence: "Alt+Right"; enabled: root.visible && !editor.visible && !preferencesDialog.visible && !timeline.visible; onActivated: root.moveRange(root.LayoutMirroring.enabled ? -1 : 1) }
}
