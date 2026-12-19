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
        id: sidebarContent
        ColumnLayout {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            spacing: ControlMetrics.panelGap + 6
            Label {
                text: qsTr("Calendard")
                Layout.fillWidth: true
                font.pixelSize: ControlMetrics.precise ? 20 : 24
                horizontalAlignment: ControlMetrics.fluid ? Text.AlignHCenter : Text.AlignLeft
                Accessible.role: Accessible.Heading
                leftPadding: ControlMetrics.structured ? 12 : 0
                Rectangle {
                    visible: ControlMetrics.structured
                    width: 4
                    height: 22
                    radius: 2
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.primary
                }
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                visible: root.height >= 660
                text: root.displayedMonth.toLocaleDateString(root.locale, "MMMM yyyy")
                font.pixelSize: 13
                color: ShellTheme.onSurfaceMuted
            }
            CalendarMonth {
                Layout.fillWidth: true
                Layout.preferredHeight: 214
                visible: root.height >= 660
                miniature: true
                singleTabStop: true
                applicationStyle: true
                month: root.displayedMonth
                selectedDate: root.selectedDate
                today: monthView.dateKey(root.currentDate)
                firstDayOfWeek: root.firstDayOfWeek
                onDaySelected: date => { root.selectDay(date); drawer.close(); }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            ShellScrollView {
                id: sourcesScroll
                stableGutter: true
                revealFocus: true
                objectName: "calendarSourcesScroll"
                Layout.fillWidth: true
                Layout.fillHeight: true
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
                                    Rectangle {
                                        objectName: "calendarSourceIndicator-" + sourceRow.modelData.sourceId
                                        Layout.alignment: Qt.AlignTop
                                        Layout.topMargin: 4
                                        implicitWidth: 10; implicitHeight: 10; radius: 5
                                        color: sourceRow.modelData.color || ShellTheme.primary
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
            CalendarButton {
                objectName: "calendarAccountsButton"
                Layout.fillWidth: true
                text: qsTr("Online Accounts")
                implicitHeight: 44
                enabled: !root.lifecycleBlocked
                onClicked: { drawer.close(); root.preferences.openAccountsSettings(); }
            }
            CalendarButton {
                objectName: "calendarPreferencesButton"
                Layout.fillWidth: true
                text: qsTr("Preferences")
                implicitHeight: 44
                enabled: !root.lifecycleBlocked && !editor.visible
                onClicked: { drawer.close(); preferencesDialog.showPreferences(); }
            }
        }
    }

    ShellSearchField {
        id: searchField
        parent: root.narrow ? compactSearch : wideSearch
        anchors.fill: parent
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

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: ControlMetrics.precise ? 230 : 248
            Layout.fillHeight: true
            color: ControlMetrics.fluid && !ControlMetrics.highContrast
                ? ShellTheme.overlay(ShellTheme.primary, 0.065, ShellTheme.well) : ShellTheme.well
            Rectangle {
                anchors.right: parent.right
                height: parent.height
                width: 1
                visible: ControlMetrics.precise || ControlMetrics.structured || ControlMetrics.highContrast
                color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
            }
            Loader { anchors.fill: parent; anchors.margins: root.inset; sourceComponent: sidebarContent }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: root.inset
            spacing: ControlMetrics.panelGap + 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                CalendarButton {
                    objectName: "calendarSidebarButton"
                    visible: root.compact
                    text: "☰"
                    implicitWidth: 44
                    implicitHeight: 44
                    Accessible.name: qsTr("Open calendar sidebar")
                    enabled: !root.lifecycleBlocked
                    onClicked: drawer.open()
                }
                Label {
                    Layout.fillWidth: true
                    text: root.rangeTitle
                    color: ShellTheme.onBackground
                    objectName: "calendarRangeTitle"
                    font.pixelSize: root.narrow ? 20 : ControlMetrics.precise ? 24 : 28
                    font.weight: ControlMetrics.simple ? Font.Bold : Font.DemiBold
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 16
                    Accessible.role: Accessible.Heading
                    elide: Text.ElideRight
                }
                ShellTabBar {
                    id: views
                    objectName: "calendarViewTabs"
                    visible: root.width >= 1060
                    enabled: !root.lifecycleBlocked
                    Layout.preferredWidth: 336
                    Layout.rightMargin: 8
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
                            text: modelData
                            objectName: "calendarMode-" + root.modes[index]
                            onClicked: root.setView(root.modes[index])
                        }
                    }
                }
                CalendarButton {
                    objectName: "calendarNewEvent"
                    text: qsTr("New event")
                    implicitHeight: 44
                    highlighted: true
                    enabled: root.calendar.ready && root.hasWritableCalendar && !root.calendar.busy && root.preferences.available && !root.lifecycleBlocked
                    onClicked: root.newEvent()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                CalendarButton {
                    objectName: "calendarPreviousMonth"
                    text: "‹"
                    implicitWidth: 44; implicitHeight: 44
                    Accessible.name: root.viewMode === "month" ? qsTr("Previous month") : qsTr("Previous date range")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.moveRange(-1)
                }
                CalendarButton {
                    objectName: "calendarToday"
                    text: qsTr("Today")
                    implicitHeight: 44
                    enabled: !root.lifecycleBlocked
                    onClicked: root.today()
                }
                CalendarButton {
                    objectName: "calendarNextMonth"
                    text: "›"
                    implicitWidth: 44; implicitHeight: 44
                    Accessible.name: root.viewMode === "month" ? qsTr("Next month") : qsTr("Next date range")
                    enabled: !root.lifecycleBlocked
                    onClicked: root.moveRange(1)
                }
                ShellComboBox {
                    objectName: "calendarViewSelector"
                    implicitHeight: 44
                    Layout.preferredWidth: root.narrow ? 108 : 130
                    visible: !views.visible
                    model: root.viewLabels
                    currentIndex: root.viewIndex
                    enabled: !root.lifecycleBlocked
                    Accessible.name: qsTr("Calendar view")
                    onActivated: index => root.setView(root.modes[index])
                }
                Item { visible: root.narrow; Layout.fillWidth: true }
                BusyIndicator { running: root.calendar.busy; visible: running; implicitWidth: 24; implicitHeight: 24 }
                CalendarButton {
                    objectName: "calendarRefresh"
                    text: qsTr("Refresh")
                    enabled: root.calendar.ready && !root.calendar.busy && !root.lifecycleBlocked
                    onClicked: root.refresh()
                }
                // On compact screens the field gets a row of its own.
                Item { id: wideSearch; visible: !root.narrow; Layout.fillWidth: true; Layout.preferredHeight: 44 }
            }
            Item {
                id: compactSearch
                visible: root.narrow
                Layout.fillWidth: true
                Layout.preferredHeight: 44
            }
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
                stableGutter: true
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
                        Layout.preferredHeight: Math.max(root.narrow ? 338 : 410, Math.min(580, canvasScroll.availableHeight * 0.64))
                        month: root.displayedMonth
                        selectedDate: root.selectedDate
                        today: dateKey(root.currentDate)
                        firstDayOfWeek: root.firstDayOfWeek
                        events: canvasScroll.visible ? root.calendar.events : []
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
                    ColumnLayout {
                        id: dayAgenda
                        Layout.fillWidth: true
                        spacing: ControlMetrics.panelGap
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: root.dateFromKey(root.selectedDate).toLocaleDateString(root.locale, Locale.LongFormat)
                                color: ShellTheme.onBackground
                                font.pixelSize: 18
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                            }
                            Label { text: root.dayEvents.length === 1 ? qsTr("1 event") : qsTr("%1 events").arg(root.dayEvents.length); color: ShellTheme.onSurfaceMuted; font.pixelSize: 12 }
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
            }
            CalendarTimeline {
                id: timeline
                objectName: "calendarTimeline"
                anchors.fill: parent
                visible: (root.viewMode === "day" || root.viewMode === "week") && !root.searchQuery.length
                events: visible ? root.calendar.events : []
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
                events: visible ? root.calendar.events : []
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
    }
    Drawer {
        id: drawer
        objectName: "calendarSidebar"
        width: Math.min(290, root.width - 48)
        height: root.height
        edge: root.LayoutMirroring.enabled ? Qt.RightEdge : Qt.LeftEdge
        background: Rectangle { color: ShellTheme.well }
        Loader { anchors.fill: parent; anchors.margins: 24; sourceComponent: sidebarContent }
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
    Shortcut { sequences: [StandardKey.Find]; enabled: root.visible && !editor.visible && !preferencesDialog.visible; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "Alt+Left"; enabled: root.visible && !editor.visible && !preferencesDialog.visible && !timeline.visible; onActivated: root.moveRange(root.LayoutMirroring.enabled ? 1 : -1) }
    Shortcut { sequence: "Alt+Right"; enabled: root.visible && !editor.visible && !preferencesDialog.visible && !timeline.visible; onActivated: root.moveRange(root.LayoutMirroring.enabled ? -1 : 1) }
}
