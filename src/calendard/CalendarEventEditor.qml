pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Dialog {
    id: root
    required property var calendar
    property bool lifecycleBlocked: false
    property bool configurationAvailable: true
    property bool mirroredLayout: false
    property var original: ({})
    property var draft: ({sourceId: "", title: "", location: "", notes: "", allDay: false,
        startDate: "2026-01-01", endDate: "2026-01-01", startTime: "09:00", endTime: "10:00",
        timeZone: "", editScope: "series", recurrence: {frequency: "none", interval: 1, weekdays: [], end: "never", count: 1, until: "2026-01-01"}})
    property string baseline: ""
    property bool awaitingSave: false
    property bool awaitingDelete: false
    property string pendingScope: ""
    property string deleteScope: "occurrence"
    property string stagedMessage: ""
    property var stagedTiming: ({})
    readonly property var activeRecord: original.recurring && draft.editScope === "series" ? original.seriesDraft || original : original
    readonly property bool recurring: original.recurring === true
    readonly property bool scopeAvailable: recurring && !!original.seriesDraft
    readonly property bool readOnly: original.editable === false || activeRecord.editable === false
    readonly property bool scopeEditable: original.editable !== false && !working && !lifecycleBlocked
        && calendar.ready && configurationAvailable
    readonly property bool seriesHasExceptions: recurring && draft.editScope === "series" && activeRecord.hasExceptions === true
    readonly property bool scheduleEditable: editable && !seriesHasExceptions
    readonly property bool repeatEditable: scheduleEditable && (!recurring || draft.editScope === "series")
        && activeRecord.recurrenceEditable !== false
    readonly property var frequencyChoices: [
        {value: "none", name: qsTr("Does not repeat")}, {value: "daily", name: qsTr("Daily")},
        {value: "weekly", name: qsTr("Weekly")}, {value: "monthly", name: qsTr("Monthly")},
        {value: "yearly", name: qsTr("Yearly")}]
    readonly property var endingChoices: [{value: "never", name: qsTr("Never")},
        {value: "count", name: qsTr("After a number of events")}, {value: "until", name: qsTr("On a date")}]
    readonly property var zoneChoices: {
        const available = calendar.timeZones || [];
        const result = Array.from(available);
        if (draft.timeZone && result.indexOf(draft.timeZone) < 0)
            result.unshift(draft.timeZone);
        return result.filter(zone => zone.replace(/_/g, " ").toLowerCase().indexOf(zoneSearch.text.trim().replace(/_/g, " ").toLowerCase()) >= 0);
    }
    readonly property var sources: calendar.calendars.filter(source => source.writable === true)
    readonly property var sourceChoices: sources.map(source => ({name: sourceLabel(source), sourceId: source.sourceId}))
    readonly property var selectedSource: calendar.calendars.find(source => source.sourceId === draft.sourceId) || null
    readonly property bool sourceWritable: selectedSource !== null && selectedSource.writable === true
    readonly property string sourceMessage: !selectedSource ? qsTr("This calendar is unavailable. Your draft is retained.")
        : !sourceWritable ? selectedSource.error || qsTr("This calendar is not writable. Your draft is retained.")
        : !selectedSource.local ? selectedSource.online
            ? qsTr("Save sends the change to the calendar service. Provider upload is not confirmed by this window.")
            : qsTr("Changes are saved to the downloaded calendar while offline or paused. They can upload when sharing resumes; they are not confirmed at the provider yet.") : ""
    readonly property bool dirty: visible && !readOnly && JSON.stringify(draft) !== baseline
    readonly property bool working: awaitingSave || awaitingDelete || calendar.busy
    readonly property bool editable: !readOnly && !working && !lifecycleBlocked && calendar.ready && configurationAvailable
    readonly property bool canSave: editable && sourceWritable
    readonly property bool preservesPreciseTiming: !!original.uid && !original.allDay && !draft.allDay
        && draft.startDate === (activeRecord.eventStartDate || activeRecord.startDate)
        && draft.endDate === (activeRecord.eventEndDate || activeRecord.endDate)
        && draft.startTime === (activeRecord.eventStartTime || activeRecord.startTime)
        && draft.endTime === (activeRecord.eventEndTime || activeRecord.endTime)
        && draft.timeZone === (activeRecord.timeZone || calendar.systemTimeZone || "")
        && new Date(activeRecord.end).getTime() > new Date(activeRecord.start).getTime()
    readonly property bool preservesStagedTiming: !draft.allDay && !!draft.exactStart && !!draft.exactEnd
        && draft.startDate === stagedTiming.startDate && draft.endDate === stagedTiming.endDate
        && draft.startTime === stagedTiming.startTime && draft.endTime === stagedTiming.endTime
        && draft.timeZone === stagedTiming.timeZone
        && new Date(draft.exactEnd).getTime() > new Date(draft.exactStart).getTime()
    readonly property bool recurrenceValid: draft.recurrence.frequency === "none"
        || ((!repeatEditable || draft.recurrence.frequency !== "weekly" || draft.recurrence.weekdays.length > 0)
            && (draft.recurrence.end !== "until" || draft.recurrence.until >= draft.startDate))
    readonly property bool valid: draft.title.trim().length > 0 && draft.title.length <= 512
        && recurrenceValid
        && (draft.allDay ? draft.endDate >= draft.startDate
            : preservesPreciseTiming || preservesStagedTiming || draft.endDate + "T" + draft.endTime > draft.startDate + "T" + draft.startTime)
    readonly property string validationMessage: !draft.title.trim().length ? qsTr("Give this event a title.")
        : !recurrenceValid ? qsTr("Choose at least one repeat day and an ending date on or after the first event.")
        : !valid ? qsTr("The end must be after the start.") : ""
    signal discardConfirmed()
    objectName: "calendarEventEditor"
    modal: true
    closePolicy: Popup.NoAutoClose
    width: Math.min(520, parent ? parent.width - 24 : 520)
    height: Math.min(740, parent ? parent.height - 24 : 740)
    x: parent && parent.width >= 900 ? (mirroredLayout ? 12 : parent.width - width - 12) : Math.max(12, (parent.width - width) / 2)
    y: Math.max(12, (parent.height - height) / 2)
    padding: 20
    title: readOnly ? qsTr("Event details") : original.uid ? qsTr("Edit event") : qsTr("New event")
    background: Rectangle { color: ShellTheme.floating; radius: 20; border.color: ShellTheme.outline; border.width: 1 }
    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 8
        font.pixelSize: 22
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        horizontalAlignment: root.mirroredLayout ? Text.AlignRight : Text.AlignLeft
    }

    function dayOffset(key, amount) {
        const parts = key.split("-").map(Number);
        const value = new Date(2000, 0, 1, 12);
        value.setFullYear(parts[0], parts[1] - 1, parts[2] + amount);
        return String(value.getFullYear()).padStart(4, "0") + "-" + String(value.getMonth() + 1).padStart(2, "0") + "-" + String(value.getDate()).padStart(2, "0");
    }
    function sourceLabel(source) {
        return source.name + " · " + (source.local ? qsTr("On this computer") : source.accountName || qsTr("Retained calendars"));
    }
    function setField(name, value) {
        const next = Object.assign({}, draft);
        next[name] = value;
        draft = next;
    }
    function defaultRecurrence(key) {
        return {frequency: "none", interval: 1, weekdays: [], end: "never", count: 1, until: key};
    }
    function setRepeatField(name, value) {
        const repeat = Object.assign({}, draft.recurrence);
        repeat[name] = value;
        if (name === "frequency" && value === "weekly" && !repeat.weekdays.length) {
            const parts = draft.startDate.split("-").map(Number);
            const date = new Date(2000, 0, 1, 12);
            date.setFullYear(parts[0], parts[1] - 1, parts[2]);
            repeat.weekdays = [date.getDay() || 7];
        }
        setField("recurrence", repeat);
    }
    function setRepeatDay(day, selected) {
        const days = draft.recurrence.weekdays.filter(value => value !== day);
        if (selected) days.push(day);
        days.sort((a, b) => a - b);
        setRepeatField("weekdays", days);
    }
    function minuteText(minute) {
        return String(Math.floor(minute % 1440 / 60)).padStart(2, "0") + ":" + String(minute % 60).padStart(2, "0");
    }
    function createForDate(key, duration, startMinutes, allDay) {
        if (visible && dirty) return false;
        original = {};
        const source = sources.find(candidate => candidate.local) || sources[0];
        const firstMinute = startMinutes === undefined ? 540 : Math.max(0, Math.min(1439, Math.floor(startMinutes)));
        const endMinute = firstMinute + duration;
        draft = {sourceId: source ? source.sourceId : "", title: "", location: "", notes: "", allDay: allDay === true, startDate: key,
            endDate: allDay ? key : dayOffset(key, Math.floor(endMinute / 1440)), startTime: minuteText(firstMinute),
            endTime: minuteText(endMinute), timeZone: calendar.systemTimeZone || "", editScope: "series", recurrence: defaultRecurrence(key)};
        showDraft();
        return true;
    }
    function recordDraft(event, scope) {
        const first = event.eventStartDate || event.startDate;
        const last = event.eventEndDate || event.endDate;
        return {sourceId: event.sourceId || original.sourceId, title: event.title, location: event.location || "", notes: event.notes || "", allDay: event.allDay,
            startDate: first, endDate: event.allDay ? dayOffset(last, -1) : last,
            startTime: event.eventStartTime || event.startTime || "09:00", endTime: event.eventEndTime || event.endTime || "10:00",
            timeZone: event.timeZone || calendar.systemTimeZone || "", editScope: scope,
            recurrence: Object.assign(defaultRecurrence(first), JSON.parse(JSON.stringify(event.recurrence || {})))};
    }
    function edit(event) {
        if (visible && dirty) return false;
        original = Object.assign({}, event);
        draft = recordDraft(event, event.recurring ? "occurrence" : "series");
        showDraft();
        return true;
    }
    function selectScope(scope) {
        if (!scopeAvailable || !scopeEditable || scope === draft.editScope) return;
        if (dirty) {
            pendingScope = scope;
            scopeDialog.open();
            return;
        }
        applyScope(scope);
    }
    function applyScope(scope) {
        draft = recordDraft(scope === "series" ? original.seriesDraft : original, scope);
        baseline = JSON.stringify(draft);
        stagedMessage = "";
        stagedTiming = {};
        zoneSearch.text = "";
    }
    function stageEventChanges(event, changes) {
        if ((visible && dirty) || event.editable === false) return false;
        let proposed = event;
        if (!event.allDay) {
            proposed = calendar.draftForTimes(event, changes.start, changes.end);
            if (!proposed || !proposed.eventStartDate) return false;
        }
        if (!edit(event)) return false;
        if (event.allDay) {
            setField("startDate", changes.startDate);
            setField("endDate", dayOffset(changes.endDate, -1));
        } else {
            const next = recordDraft(proposed, event.recurring ? "occurrence" : "series");
            next.exactStart = proposed.exactStart;
            next.exactEnd = proposed.exactEnd;
            draft = next;
            stagedTiming = Object.assign({}, next);
        }
        stagedMessage = qsTr("Review the proposed time change, then Save. Nothing has changed in your calendar yet.");
        return true;
    }
    function showDraft() {
        baseline = JSON.stringify(draft);
        awaitingSave = false;
        awaitingDelete = false;
        pendingScope = "";
        stagedMessage = "";
        stagedTiming = {};
        zoneSearch.text = "";
        calendar.clearError();
        open();
        Qt.callLater(() => titleInput.forceActiveFocus());
    }
    function requestClose() {
        if (working || lifecycleBlocked)
            return;
        if (dirty)
            discardDialog.open();
        else
            close();
    }
    function save() {
        if (!canSave || !valid || (!!original.uid && !dirty))
            return;
        const event = Object.assign({}, draft);
        event.uid = original.uid || "";
        event.revision = activeRecord.revision || original.revision || "";
        event.key = original.key || "";
        event.recurrenceId = original.recurrenceId || "";
        if (event.allDay)
            event.endDate = dayOffset(event.endDate, 1);
        event.eventStartDate = event.startDate;
        event.eventEndDate = event.endDate;
        event.eventStartTime = event.startTime;
        event.eventEndTime = event.endTime;
        awaitingSave = true;
        calendar.saveEvent(event);
        if (!calendar.busy && calendar.errorMessage.length)
            awaitingSave = false;
    }
    Connections {
        target: root.calendar
        function onEventSaved(uid) {
            if (root.awaitingSave) {
                root.awaitingSave = false;
                root.close();
            }
        }
        function onEventDeleted(uid) {
            if (root.awaitingDelete && root.original.uid === uid) {
                root.awaitingDelete = false;
                root.close();
            }
        }
        function onErrorMessageChanged() {
            if (root.calendar.errorMessage.length) {
                root.awaitingSave = false;
                root.awaitingDelete = false;
            }
        }
    }

    contentItem: ScrollView {
        id: scroll
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        objectName: "calendarEventScroll"
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 10
            Label {
                Layout.fillWidth: true
                visible: !!root.original.uid
                text: root.selectedSource ? root.sourceLabel(root.selectedSource) : root.original.sourceName || qsTr("Calendar unavailable")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            Label { visible: !root.original.uid; text: qsTr("Calendar"); color: ShellTheme.onSurface }
            ComboBox {
                id: sourceSelector
                objectName: "calendarEventSource"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: !root.original.uid
                enabled: root.editable && root.sources.length > 0
                model: root.sourceChoices
                textRole: "name"
                currentIndex: root.sources.findIndex(source => source.sourceId === root.draft.sourceId)
                displayText: root.selectedSource ? root.sourceLabel(root.selectedSource) : qsTr("Choose a writable calendar")
                Accessible.name: qsTr("Event calendar")
                onActivated: index => root.setField("sourceId", root.sources[index].sourceId)
            }
            Label {
                Layout.fillWidth: true
                visible: !root.readOnly && root.sourceMessage.length > 0
                text: root.sourceMessage
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: root.sourceWritable ? ShellTheme.onSurfaceMuted : ShellTheme.error
                font.pixelSize: 12
            }
            Label {
                Layout.fillWidth: true
                visible: root.stagedMessage.length > 0
                text: root.stagedMessage
                wrapMode: Text.WordWrap
                color: ShellTheme.primary
            }
            Label { visible: root.scopeAvailable; text: qsTr("Edit"); color: ShellTheme.onSurface }
            ComboBox {
                objectName: "calendarEventScope"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: root.scopeAvailable
                enabled: root.scopeEditable
                model: [qsTr("Only this occurrence"), qsTr("The entire series")]
                currentIndex: root.draft.editScope === "series" ? 1 : 0
                Accessible.name: qsTr("Which repeating events to edit")
                onActivated: index => {
                    root.selectScope(index === 1 ? "series" : "occurrence");
                    currentIndex = Qt.binding(() => root.draft.editScope === "series" ? 1 : 0);
                }
            }
            Label {
                Layout.fillWidth: true
                visible: root.recurring
                text: root.seriesHasExceptions
                    ? qsTr("Existing exceptions are kept. Change the series title, location or notes here, or edit individual occurrences. Its schedule and repeat pattern stay unchanged.")
                    : root.draft.editScope === "series"
                    ? qsTr("You are editing the series starting on its original date. Existing exceptions are retained.")
                    : qsTr("Only this occurrence will change. Choose the entire series to change its repeat pattern.")
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            Label { text: qsTr("Title"); color: ShellTheme.onSurface }
            TextField {
                id: titleInput
                objectName: "calendarEventTitle"
                Layout.fillWidth: true
                implicitHeight: 44
                text: root.draft.title
                maximumLength: 512
                enabled: root.editable
                placeholderText: qsTr("What are you planning?")
                Accessible.name: qsTr("Event title")
                onTextEdited: root.setField("title", text)
            }
            Switch {
                objectName: "calendarEventAllDay"
                text: qsTr("All day")
                checked: root.draft.allDay
                enabled: root.scheduleEditable
                implicitHeight: 44
                onToggled: root.setField("allDay", checked)
            }
            Label { text: qsTr("Starts"); color: ShellTheme.onSurface }
            CalendarDateInput {
                objectName: "calendarEventStartDate"
                Layout.fillWidth: true
                value: root.draft.startDate
                accessibleLabel: qsTr("Start date")
                enabled: root.scheduleEditable
                onEdited: value => root.setField("startDate", value)
            }
            TimeInput {
                objectName: "calendarEventStartTime"
                Layout.fillWidth: true
                visible: !root.draft.allDay
                text: root.draft.startTime
                accessibleLabel: qsTr("Start time")
                enabled: root.scheduleEditable
                onTextEdited: canonical => root.setField("startTime", canonical)
            }
            Label { text: root.draft.allDay ? qsTr("Last day") : qsTr("Ends"); color: ShellTheme.onSurface }
            CalendarDateInput {
                objectName: "calendarEventEndDate"
                Layout.fillWidth: true
                value: root.draft.endDate
                accessibleLabel: root.draft.allDay ? qsTr("Last day") : qsTr("End date")
                enabled: root.scheduleEditable
                onEdited: value => root.setField("endDate", value)
            }
            TimeInput {
                objectName: "calendarEventEndTime"
                Layout.fillWidth: true
                visible: !root.draft.allDay
                text: root.draft.endTime
                accessibleLabel: qsTr("End time")
                enabled: root.scheduleEditable
                onTextEdited: canonical => root.setField("endTime", canonical)
            }
            Label {
                Layout.fillWidth: true
                text: root.draft.allDay ? qsTr("Includes every day from the start through the last day.")
                    : qsTr("Enter times in the event’s time zone. Calendar views use the computer’s zone; display format follows Settings → Time.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            Label { visible: !root.draft.allDay; text: qsTr("Event time zone"); color: ShellTheme.onSurface }
            TextField {
                id: zoneSearch
                objectName: "calendarEventTimeZoneSearch"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: !root.draft.allDay && !root.readOnly
                enabled: root.scheduleEditable
                placeholderText: qsTr("Find a city or time zone…")
                Accessible.name: qsTr("Find an event time zone")
                maximumLength: 128
            }
            ComboBox {
                id: zoneSelector
                objectName: "calendarEventTimeZone"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: !root.draft.allDay
                enabled: root.scheduleEditable && root.zoneChoices.length > 0
                model: root.zoneChoices
                currentIndex: root.zoneChoices.indexOf(root.draft.timeZone)
                displayText: root.draft.timeZone === "floating" ? qsTr("Floating local time")
                    : root.draft.timeZone.replace(/_/g, " ") || qsTr("Computer time zone")
                Accessible.name: qsTr("Event time zone")
                delegate: ItemDelegate {
                    required property string modelData
                    required property int index
                    width: parent ? parent.width : 200
                    text: modelData === "floating" ? qsTr("Floating local time") : modelData.replace(/_/g, " ")
                    highlighted: zoneSelector.highlightedIndex === index
                }
                onActivated: index => root.setField("timeZone", root.zoneChoices[index])
            }
            Label {
                Layout.fillWidth: true
                visible: !root.draft.allDay && zoneSearch.text.length > 0 && root.zoneChoices.length === 0
                text: qsTr("No matching time zones. Try a city, region or UTC.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.WordWrap
            }
            Label { text: qsTr("Repeat"); color: ShellTheme.onSurface }
            ComboBox {
                objectName: "calendarEventRepeat"
                Layout.fillWidth: true
                implicitHeight: 44
                model: root.frequencyChoices
                textRole: "name"
                currentIndex: root.frequencyChoices.findIndex(choice => choice.value === root.draft.recurrence.frequency)
                displayText: currentIndex < 0 ? qsTr("Custom repeat pattern") : root.frequencyChoices[currentIndex].name
                enabled: root.repeatEditable
                Accessible.name: qsTr("Event repeat pattern")
                onActivated: index => root.setRepeatField("frequency", root.frequencyChoices[index].value)
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.frequency !== "custom"
                Label { text: qsTr("Every"); color: ShellTheme.onSurface }
                SpinBox {
                    objectName: "calendarEventRepeatInterval"
                    Layout.preferredWidth: 120
                    implicitHeight: 44
                    from: 1; to: 99
                    value: root.draft.recurrence.interval
                    editable: true
                    enabled: root.repeatEditable
                    Accessible.name: qsTr("Repeat interval")
                    onValueModified: root.setRepeatField("interval", value)
                }
                Label {
                    Layout.fillWidth: true
                    text: root.draft.recurrence.frequency === "daily" ? qsTr("day(s)")
                        : root.draft.recurrence.frequency === "weekly" ? qsTr("week(s)")
                        : root.draft.recurrence.frequency === "monthly" ? qsTr("month(s)") : qsTr("year(s)")
                    wrapMode: Text.WordWrap
                    color: ShellTheme.onSurfaceMuted
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 2
                visible: root.draft.recurrence.frequency === "weekly"
                Repeater {
                    model: [1, 2, 3, 4, 5, 6, 7]
                    CheckBox {
                        required property int modelData
                        objectName: "calendarEventRepeatDay" + modelData
                        text: Qt.locale(ShellTime.localeName).dayName(modelData % 7, Locale.ShortFormat)
                        implicitHeight: 44
                        checked: root.draft.recurrence.weekdays.indexOf(modelData) >= 0
                        enabled: root.repeatEditable
                        Accessible.name: qsTr("Repeat on %1").arg(Qt.locale(ShellTime.localeName).dayName(modelData % 7, Locale.LongFormat))
                        onToggled: root.setRepeatDay(modelData, checked)
                    }
                }
            }
            Label {
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.frequency !== "custom"
                text: qsTr("Repeat ends")
                color: ShellTheme.onSurface
            }
            ComboBox {
                objectName: "calendarEventRepeatEnd"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.frequency !== "custom"
                model: root.endingChoices
                textRole: "name"
                currentIndex: root.endingChoices.findIndex(choice => choice.value === root.draft.recurrence.end)
                enabled: root.repeatEditable
                Accessible.name: qsTr("When the event stops repeating")
                onActivated: index => root.setRepeatField("end", root.endingChoices[index].value)
            }
            SpinBox {
                objectName: "calendarEventRepeatCount"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.end === "count"
                from: 1; to: 999
                value: root.draft.recurrence.count
                editable: true
                enabled: root.repeatEditable
                Accessible.name: qsTr("Total number of occurrences")
                onValueModified: root.setRepeatField("count", value)
            }
            CalendarDateInput {
                objectName: "calendarEventRepeatUntil"
                Layout.fillWidth: true
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.end === "until"
                value: root.draft.recurrence.until
                enabled: root.repeatEditable
                accessibleLabel: qsTr("Last repeat date")
                onEdited: value => root.setRepeatField("until", value)
            }
            Label { text: qsTr("Location"); color: ShellTheme.onSurface }
            TextField {
                objectName: "calendarEventLocation"
                Layout.fillWidth: true
                implicitHeight: 44
                text: root.draft.location
                enabled: root.editable
                maximumLength: 4096
                Accessible.name: qsTr("Event location")
                onTextEdited: root.setField("location", text)
            }
            Label { text: qsTr("Notes"); color: ShellTheme.onSurface }
            TextArea {
                objectName: "calendarEventNotes"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(100, implicitHeight)
                text: root.draft.notes
                textFormat: TextEdit.PlainText
                enabled: root.editable
                wrapMode: TextEdit.Wrap
                Accessible.name: qsTr("Event notes")
                onTextChanged: if (activeFocus && root.editable) root.setField("notes", text)
                background: Rectangle { color: ShellTheme.card; radius: 8; border.color: ShellTheme.outline }
            }
            Label {
                Layout.fillWidth: true
                visible: root.readOnly
                text: root.activeRecord.readOnlyReason || root.original.readOnlyReason || qsTr("This event cannot be changed here.")
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
            }
        }
    }
    footer: ColumnLayout {
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        spacing: 10
        Label {
            objectName: "calendarEventError"
            Layout.fillWidth: true
            Layout.leftMargin: 20; Layout.rightMargin: 20
            visible: text.length > 0
            text: root.calendar.errorMessage || (!root.configurationAvailable
                ? qsTr("Calendard preferences are unavailable. Your draft is retained; saving is paused until the connection returns.")
                : !root.readOnly ? root.validationMessage : "")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: root.calendar.errorMessage ? ShellTheme.error : ShellTheme.onSurfaceMuted
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            spacing: 8
            CalendarButton {
                objectName: "calendarEventDelete"
                visible: !!root.original.uid && !root.readOnly
                text: qsTr("Delete")
                implicitHeight: 44
                enabled: root.canSave
                onClicked: { root.deleteScope = root.draft.editScope; deleteDialog.open(); }
            }
            Item { Layout.fillWidth: true }
            CalendarButton {
                objectName: "calendarEventCancel"
                text: root.readOnly ? qsTr("Close") : qsTr("Cancel")
                implicitHeight: 44
                enabled: !root.working && !root.lifecycleBlocked
                onClicked: root.requestClose()
            }
            CalendarButton {
                objectName: "calendarEventSave"
                visible: !root.readOnly
                text: root.awaitingSave ? qsTr("Saving…") : qsTr("Save")
                implicitHeight: 44
                highlighted: true
                enabled: root.canSave && root.valid && (!root.original.uid || root.dirty)
                onClicked: root.save()
            }
        }
    }
    Shortcut { sequence: "Escape"; enabled: root.visible && !discardDialog.visible && !deleteDialog.visible && !scopeDialog.visible; onActivated: root.requestClose() }
    Shortcut { sequence: "Ctrl+Return"; enabled: root.visible && !discardDialog.visible && !deleteDialog.visible && !scopeDialog.visible; onActivated: root.save() }
    Dialog {
        id: scopeDialog
        objectName: "calendarEventScopeDialog"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(380, parent.width - 24)
        height: Math.min(250, parent.height - 24)
        modal: true
        title: qsTr("Discard changes and switch scope?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        contentItem: Label {
            text: qsTr("Your current unsaved changes will be lost when you switch between this occurrence and the entire series.")
            wrapMode: Text.WordWrap
            color: ShellTheme.onSurface
        }
        onDiscarded: { root.applyScope(root.pendingScope); root.pendingScope = ""; }
        onRejected: root.pendingScope = ""
    }
    Dialog {
        id: discardDialog
        objectName: "calendarDiscardDialog"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        height: Math.min(220, parent.height - 24)
        modal: true
        title: qsTr("Discard event changes?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        contentItem: Label { text: qsTr("Your unsaved changes will be lost."); wrapMode: Text.WordWrap; color: ShellTheme.onSurface }
        onDiscarded: { root.close(); root.discardConfirmed(); }
    }
    Dialog {
        id: deleteDialog
        objectName: "calendarDeleteDialog"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        height: Math.min(root.recurring ? 370 : 300, parent.height - 24)
        modal: true
        title: root.recurring && root.deleteScope === "series" ? qsTr("Delete the entire series?") : qsTr("Delete this event?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Yes
        contentItem: ColumnLayout {
            ComboBox {
                objectName: "calendarEventDeleteScope"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: root.scopeAvailable
                model: [qsTr("Only this occurrence"), qsTr("The entire series")]
                currentIndex: root.deleteScope === "series" ? 1 : 0
                Accessible.name: qsTr("Which repeating events to delete")
                onActivated: index => root.deleteScope = index === 1 ? "series" : "occurrence"
            }
            Label {
                Layout.fillWidth: true
                text: root.recurring && root.deleteScope === "series" ? qsTr("This removes every event in the series, including its exceptions.")
                    : root.recurring ? qsTr("This occurrence will be removed. The rest of the series stays in your calendar.")
                    : qsTr("This removes the event from this calendar.")
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                visible: root.selectedSource !== null && !root.selectedSource.local
                text: qsTr("An offline change can reach the provider when sharing resumes. A failed response may leave the remote outcome uncertain.")
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
            }
            Item { Layout.fillHeight: true }
        }
        onAccepted: {
            if (root.canSave) {
                root.awaitingDelete = true;
                if (root.recurring) {
                    const target = Object.assign({}, root.original);
                    target.editScope = root.deleteScope;
                    target.revision = root.deleteScope === "series" && root.original.seriesDraft
                        ? root.original.seriesDraft.revision : root.original.revision;
                    root.calendar.deleteEvent(target);
                } else {
                    root.calendar.deleteEvent(root.original.sourceId, root.original.uid, root.original.revision);
                }
                if (!root.calendar.busy && root.calendar.errorMessage.length)
                    root.awaitingDelete = false;
            }
        }
    }
}
