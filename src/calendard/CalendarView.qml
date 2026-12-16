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
    readonly property int rangeDays: viewMode === "day" ? 1 : viewMode === "week" ? 7 : 42
    readonly property date rangeEnd: CalendarLayout.addDays(rangeStart, rangeDays)
    readonly property string rangeTitle: viewMode === "month" ? displayedMonth.toLocaleDateString(locale, "MMMM yyyy")
        : viewMode === "day" ? dateFromKey(selectedDate).toLocaleDateString(locale, "ddd d MMMM")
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

    function dateFromKey(key) {
        const parts = key.split("-").map(Number);
        const value = new Date(2000, 0, 1, 12);
        value.setFullYear(parts[0], parts[1] - 1, parts[2]);
        return value;
    }
    function selectDay(key) {
        const date = dateFromKey(key);
        if (date.getFullYear() < 1900 || date.getFullYear() > 9999)
            return;
        selectedDate = key;
        if (date.getMonth() !== displayedMonth.getMonth() || date.getFullYear() !== displayedMonth.getFullYear())
            displayedMonth = date;
    }
    function applyRequestedDate() {
        if (!requestedDate || lifecycleBlocked || editor.visible || preferencesDialog.visible || closeDialog.visible)
            return;
        const day = requestedDate;
        requestedDate = "";
        searchField.clear();
        searchDelay.stop();
        searchQuery = "";
        drawer.close();
        selectDay(day);
        setView("day");
    }
    onRequestedDateChanged: applyRequestedDate()
    onLifecycleBlockedChanged: if (!lifecycleBlocked) Qt.callLater(applyRequestedDate)

    function moveMonth(offset) {
        const date = new Date(displayedMonth);
        date.setDate(1);
        date.setMonth(date.getMonth() + offset);
        if (date.getFullYear() >= 1900 && date.getFullYear() <= 9999)
            selectDay(monthView.dateKey(date));
    }
    function setView(mode) {
        if (["month", "week", "day", "agenda"].indexOf(mode) >= 0 && !lifecycleBlocked)
            viewMode = mode;
    }
    function moveRange(offset) {
        if (viewMode === "month")
            moveMonth(offset);
        else
            selectDay(CalendarLayout.dateKey(CalendarLayout.addDays(dateFromKey(selectedDate), offset * rangeDays)));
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
            spacing: 20
            Label {
                text: qsTr("Calendard")
                font.pixelSize: 24
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                text: root.displayedMonth.toLocaleDateString(root.locale, "MMMM yyyy")
                font.pixelSize: 13
                color: ShellTheme.onSurfaceMuted
            }
            CalendarMonth {
                Layout.fillWidth: true
                Layout.preferredHeight: 214
                visible: root.height >= 660
                miniature: true
                month: root.displayedMonth
                selectedDate: root.selectedDate
                today: monthView.dateKey(root.currentDate)
                firstDayOfWeek: root.firstDayOfWeek
                onDaySelected: date => { root.selectDay(date); drawer.close(); }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            ScrollView {
                id: sourcesScroll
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

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: 248
            Layout.fillHeight: true
            color: ShellTheme.well
            Loader { anchors.fill: parent; anchors.margins: 22; sourceComponent: sidebarContent }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: root.narrow ? 14 : 24
            spacing: 14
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
                    font.pixelSize: root.narrow ? 23 : 30
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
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
                    model: [qsTr("Month"), qsTr("Week"), qsTr("Day"), qsTr("Agenda")]
                    currentIndex: ["month", "week", "day", "agenda"].indexOf(root.viewMode)
                    enabled: !root.lifecycleBlocked
                    Accessible.name: qsTr("Calendar view")
                    onActivated: index => root.setView(["month", "week", "day", "agenda"][index])
                }
                Item { Layout.fillWidth: true }
                BusyIndicator { running: root.calendar.busy; visible: running; implicitWidth: 28; implicitHeight: 28 }
                CalendarButton {
                    objectName: "calendarRefresh"
                    text: qsTr("Refresh")
                    implicitHeight: 44
                    enabled: root.calendar.ready && !root.calendar.busy && !root.lifecycleBlocked
                    onClicked: root.refresh()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                ShellTextField {
                    id: searchField
                    objectName: "calendarSearch"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 256
                    placeholderText: qsTr("Search titles, places or calendars in this range")
                    Accessible.name: placeholderText
                    enabled: !root.lifecycleBlocked
                    onTextChanged: searchDelay.restart()
                    Keys.onEscapePressed: text = ""
                }
                CalendarButton {
                    objectName: "calendarClearSearch"
                    text: qsTr("Clear")
                    visible: searchField.text.length > 0
                    onClicked: { searchField.clear(); root.searchQuery = ""; searchField.forceActiveFocus(); }
                }
            }
            Timer { id: searchDelay; interval: 200; onTriggered: root.searchQuery = searchField.text.trim() }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: statusRow.implicitHeight + 20
                visible: !!root.calendar.errorMessage || !root.calendar.ready || root.lifecycleBlocked
                    || !root.preferences.available || !!root.preferences.errorMessage || !!root.calendar.notice
                radius: 12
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
            ScrollView {
                id: canvasScroll
                objectName: "calendarCanvasScroll"
                anchors.fill: parent
                visible: root.viewMode === "month" && !root.searchQuery.length
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: canvasScroll.availableWidth
                    spacing: 22
                    CalendarMonth {
                        id: monthView
                        objectName: "calendarMonth"
                        Layout.fillWidth: true
                        Layout.preferredHeight: root.narrow ? 450 : Math.max(450, Math.min(580, canvasScroll.availableHeight * 0.7))
                        month: root.displayedMonth
                        selectedDate: root.selectedDate
                        today: dateKey(root.currentDate)
                        firstDayOfWeek: root.firstDayOfWeek
                        events: root.calendar.events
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
                        spacing: 10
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
                            Label { text: qsTr("%1 events").arg(root.dayEvents.length); color: ShellTheme.onSurfaceMuted; font.pixelSize: 12 }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 76
                            visible: root.dayEvents.length === 0 && root.calendar.ready
                            color: ShellTheme.card
                            radius: 14
                            Label {
                                anchors.fill: parent; anchors.margins: 18
                                text: qsTr("A little room in your day. Add an event when you’re ready.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.WordWrap
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        Repeater {
                            model: root.dayEvents.slice(0, 100)
                            ShellItemDelegate {
                                id: eventRow
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: Math.max(72, eventContent.implicitHeight + 24)
                                objectName: "calendarEvent-" + modelData.key
                                enabled: !root.lifecycleBlocked && !root.calendar.busy
                                padding: 12
                                Accessible.name: modelData.title + " · " + modelData.sourceName + " · " + (modelData.allDay ? qsTr("All day") : ShellTime.formatAccessibleTime(modelData.start, false))
                                background: Rectangle {
                                    radius: ControlMetrics.fieldRadius
                                    color: eventRow.hovered ? ShellTheme.surfaceHover : ShellTheme.card
                                    border.width: eventRow.activeFocus || (ControlMetrics.precise && eventRow.hovered) ? 1 : 0
                                    border.color: ShellTheme.primary
                                }
                                contentItem: RowLayout {
                                    id: eventContent
                                    spacing: 14
                                    Rectangle { Layout.preferredWidth: 3; Layout.fillHeight: true; radius: 2; color: eventRow.modelData.color || ShellTheme.primary }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label { Layout.fillWidth: true; text: eventRow.modelData.title; textFormat: Text.PlainText; color: ShellTheme.onSurface; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                        Label { Layout.fillWidth: true; text: eventRow.modelData.sourceName; textFormat: Text.PlainText; color: ShellTheme.onSurfaceMuted; font.pixelSize: 11; elide: Text.ElideRight }
                                        Label {
                                            Layout.fillWidth: true
                                            text: eventRow.modelData.allDay ? qsTr("All day")
                                                : ShellTime.formatTime(eventRow.modelData.start, false) + " – " + ShellTime.formatTime(eventRow.modelData.end, false)
                                            color: ShellTheme.onSurfaceMuted
                                            font.pixelSize: 12
                                            wrapMode: Text.WordWrap
                                        }
                                        Label { Layout.fillWidth: true; visible: !!eventRow.modelData.location; text: eventRow.modelData.location || ""; textFormat: Text.PlainText; color: ShellTheme.onSurfaceMuted; font.pixelSize: 12; elide: Text.ElideRight }
                                    }
                                    Label { text: eventRow.modelData.editable === false ? qsTr("Read only") : "›"; color: ShellTheme.onSurfaceMuted; font.pixelSize: 12 }
                                }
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
                dayCount: root.viewMode === "day" ? 1 : 7
                selectedDate: root.selectedDate
                currentDate: root.currentDate
                interactionEnabled: !root.lifecycleBlocked && !root.calendar.busy
                canCreate: root.calendar.ready && root.hasWritableCalendar && root.preferences.available
                onDaySelected: key => root.selectDay(key)
                onCreateRequested: (key, minute, allDay) => root.newEventAt(key, minute, allDay)
                onEventSelected: event => root.openEvent(event)
                onChangeRequested: (event, changes) => root.stageChange(event, changes)
                onOverflowRequested: root.setView("agenda")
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
                onDaySelected: key => { root.selectDay(key); root.setView("day"); }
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
    ShellDialog {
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
