pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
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
    property bool followWeekday: false
    property bool repeatEndEdited: false
    property int repeatSpan: 0
    property bool awaitingSave: false
    property bool awaitingDelete: false
    property string pendingScope: ""
    property string deleteScope: "occurrence"
    property string stagedMessage: ""
    property var stagedTiming: ({})
    property var mailProposal: null
    readonly property bool mailUpdate: mailProposal?.action === "update"
    readonly property bool mailCancellation: mailProposal?.action === "cancel"
    readonly property bool hasOriginalEmail: /^hs-mail-[0-9a-f]{64}$/.test(original.uid || "")
        && !!calendar.viewOriginalEmail
    readonly property string conflictMessage: {
        if (!mailProposal || mailCancellation)
            return "";
        if (draft.allDay !== mailProposal.allDay || draft.startDate !== mailProposal.startDate
                || draft.endDate !== mailProposal.endDate || draft.recurrence.frequency !== "none"
                || (!draft.allDay && (draft.startTime !== mailProposal.startTime || draft.endTime !== mailProposal.endTime
                                      || draft.timeZone !== mailProposal.timeZone)))
            return qsTr("Your changes affect the schedule. Check for overlaps before saving.");
        const count = mailProposal.conflictCount;
        if (count < 0)
            return qsTr("Couldn’t check every calendar. Review your schedule before saving.");
        if (count === 1)
            return qsTr("This time overlaps one other event.");
        return count > 1 ? qsTr("This time overlaps %1 other events.").arg(count) : "";
    }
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
    // Editing an unrelated field replaces the draft. Keep the time zone
    // model stable unless the selection or search actually changes.
    readonly property string selectedZone: draft.timeZone
    readonly property var zoneChoices: {
        const available = calendar.timeZones || [];
        const result = Array.from(available);
        if (selectedZone && result.indexOf(selectedZone) < 0)
            result.unshift(selectedZone);
        const query = zoneSearch.text.trim().replace(/_/g, " ").toLowerCase();
        return !query ? result : result.filter(zone => zone.replace(/_/g, " ").toLowerCase().includes(query));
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
    readonly property bool editable: !readOnly && scopeEditable && !mailCancellation
    readonly property bool canSave: editable && sourceWritable
    readonly property bool canDelete: !!original.uid && !mailUpdate && !readOnly && scopeEditable && sourceWritable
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
    // A detached occurrence can move beyond the final date of its parent series.
    readonly property bool weekdayMismatch: repeatEditable && draft.recurrence.frequency === "weekly"
        && !draft.recurrence.weekdays.includes(weekday(draft.startDate))
        && (activeRecord.recurrence?.frequency !== "weekly"
            || draft.startDate !== (activeRecord.eventStartDate || activeRecord.startDate)
            || JSON.stringify(draft.recurrence.weekdays) !== JSON.stringify(activeRecord.recurrence.weekdays))
    readonly property bool recurrenceValid: !repeatEditable || draft.recurrence.frequency === "none"
        || (!weekdayMismatch && (draft.recurrence.end !== "until"
            || (draft.recurrence.until.length === 10 && draft.recurrence.until >= draft.startDate)))
    readonly property bool numericInputValid: startDateInput.acceptableInput && endDateInput.acceptableInput
        && repeatUntil.acceptableInput && repeatInterval.acceptableInput && repeatCount.acceptableInput
    readonly property bool lastDayOverflow: draft.allDay && draft.endDate === "9999-12-31"
    readonly property bool valid: draft.title.trim().length > 0 && draft.title.length <= 1024
        && draft.location.length <= 4096 && draft.notes.length <= 65536
        && recurrenceValid && !lastDayOverflow && numericInputValid
        && (draft.allDay ? draft.endDate >= draft.startDate
            : preservesPreciseTiming || preservesStagedTiming || draft.endDate + "T" + draft.endTime > draft.startDate + "T" + draft.startTime)
    readonly property string validationMessage: !draft.title.trim().length ? qsTr("Give this event a title.")
        : draft.title.length > 1024 ? qsTr("Shorten the title to 1,024 characters or fewer.")
        : draft.location.length > 4096 ? qsTr("Shorten the location to 4,096 characters or fewer.")
        : draft.notes.length > 65536 ? qsTr("Shorten the notes to 65,536 characters or fewer.")
        : !numericInputValid ? qsTr("Complete the highlighted year or repeat number.")
        : lastDayOverflow ? qsTr("Choose an earlier last day or enter times on December 31, 9999.")
        : weekdayMismatch ? qsTr("Select the start weekday or choose a matching start date.")
        : !recurrenceValid ? qsTr("Choose a repeat end date from the start date through December 31, 9999.")
        : !valid ? qsTr("The end must be after the start.") : ""
    signal discardConfirmed()
    objectName: "calendarEventEditor"
    modal: true
    closePolicy: Popup.NoAutoClose
    width: Math.min(520, parent ? parent.width - 24 : 520)
    height: Math.min(740, parent ? parent.height - 24 : 740)
    x: parent && parent.width >= 900 ? (mirroredLayout ? 12 : parent.width - width - 12) : Math.max(12, (parent.width - width) / 2)
    y: Math.max(12, (parent.height - height) / 2)
    title: mailCancellation ? qsTr("Review cancellation") : mailUpdate ? qsTr("Review changes")
        : readOnly ? qsTr("Event details") : original.uid ? qsTr("Edit event") : qsTr("New event")
    component FieldLabel: Label {
        Layout.fillWidth: true
        color: ControlMetrics.highContrast || ControlMetrics.simple ? ShellTheme.onSurface
            : ControlMetrics.structured ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
        font.pixelSize: ControlMetrics.precise ? 12 : 13
        font.weight: ControlMetrics.structured ? Font.DemiBold : Font.Medium
        wrapMode: Text.Wrap
    }

    function dayOffset(key, amount, capRepeatEnd = false) {
        const value = new Date(civilDate(key) + amount * 86400000);
        if (capRepeatEnd && value.getUTCFullYear() > 9999)
            return "9999-12-31";
        return String(value.getUTCFullYear()).padStart(4, "0") + "-" + String(value.getUTCMonth() + 1).padStart(2, "0") + "-" + String(value.getUTCDate()).padStart(2, "0");
    }
    function sourceLabel(source) {
        return source.name + " · " + (source.local ? qsTr("On this computer") : source.accountName || qsTr("Retained calendars"));
    }
    // Count civil dates independently of the computer's clock changes.
    function civilDate(key) {
        const parts = key.split("-").map(Number);
        return Date.UTC(parts[0], parts[1] - 1, parts[2]);
    }
    function weekday(key) {
        return new Date(civilDate(key)).getUTCDay() || 7;
    }
    function resetRepeatEdits() {
        const repeat = draft.recurrence;
        followWeekday = repeat.frequency === "weekly" && repeat.weekdays.length === 1
            && repeat.weekdays[0] === weekday(draft.startDate);
        repeatEndEdited = false;
        repeatSpan = repeat.end === "until" ? (civilDate(repeat.until) - civilDate(draft.startDate)) / 86400000 : 0;
    }
    function setField(name, value) {
        const next = Object.assign({}, draft);
        next[name] = value;
        if (name === "startDate" && repeatEditable && draft.startDate !== value) {
            const repeat = Object.assign({}, draft.recurrence);
            if (followWeekday)
                repeat.weekdays = [weekday(value)];
            if (repeat.end === "until" && !repeatEndEdited
                    && (followWeekday || repeat.frequency === "monthly" || repeat.frequency === "yearly"))
                repeat.until = dayOffset(value, repeatSpan, activeRecord.recurrence?.until?.startsWith("9999-"));
            next.recurrence = repeat;
        }
        draft = next;
    }
    function setAllDay(allDay) {
        // Timed events ending at midnight exclude the following day. The
        // all-day editor displays the last included day instead.
        const next = Object.assign({}, draft, {allDay: allDay});
        if (draft.endTime === "00:00") {
            const precise = draft.exactEnd || activeRecord.end;
            const subMinute = precise && !activeRecord.allDay && new Date(precise).getSeconds() > 0
                && draft.endDate === (stagedTiming.endDate || activeRecord.eventEndDate)
                && draft.endTime === (stagedTiming.endTime || activeRecord.eventEndTime);
            if (!subMinute && allDay && draft.endDate > draft.startDate)
                next.endDate = dayOffset(draft.endDate, -1);
            else if (!subMinute && !allDay && draft.endDate < "9999-12-31")
                next.endDate = dayOffset(draft.endDate, 1);
        }
        draft = next;
    }
    function defaultRecurrence(key) {
        return {frequency: "none", interval: 1, weekdays: [], end: "never", count: 1, until: key};
    }
    function setRepeatField(name, value) {
        const repeat = Object.assign({}, draft.recurrence);
        repeat[name] = value;
        if (name === "end" && value === "until" && !repeat.until)
            repeat.until = draft.startDate;
        if (name === "until" || name === "end")
            repeatEndEdited = true;
        if (name === "weekdays")
            followWeekday = false;
        if (name === "frequency" && value !== draft.recurrence.frequency) {
            followWeekday = value === "weekly";
            repeat.weekdays = followWeekday ? [weekday(draft.startDate)] : [];
            if (repeat.end === "until")
                repeatSpan = (civilDate(repeat.until) - civilDate(draft.startDate)) / 86400000;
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
        const endMinute = key === "9999-12-31" ? Math.min(1439, firstMinute + duration) : firstMinute + duration;
        draft = {sourceId: source ? source.sourceId : "", title: "", location: "", notes: "", allDay: allDay === true, startDate: key,
            endDate: allDay ? key : dayOffset(key, Math.floor(endMinute / 1440)), startTime: minuteText(firstMinute),
            endTime: minuteText(endMinute), timeZone: calendar.systemTimeZone || "", editScope: "series", recurrence: defaultRecurrence(key)};
        showDraft();
        return true;
    }
    function reviewMailEvent(event, existing, destination = "local") {
        if (visible)
            return;
        if (event.action && (existing.uid !== "hs-mail-" + event.mailKey || existing.editable === false || existing.recurring))
            return;
        if (existing.uid) {
            edit(existing);
            if (event.action === "cancel") {
                mailProposal = event;
                stagedMessage = qsTr("The email reports a cancellation. Keep your event or confirm its removal from this calendar.");
            } else if (event.action === "update") {
                mailProposal = event;
                draft = Object.assign({}, draft, {
                    allDay: event.allDay, startDate: event.startDate, endDate: event.endDate,
                    startTime: event.startTime, endTime: event.endTime, timeZone: event.timeZone,
                    location: event.location || draft.location
                });
                stagedMessage = event.durationPreserved
                    ? qsTr("The email gave no end time. Review the new time with your saved duration before saving.")
                    : event.estimatedEnd ? qsTr("Review the changes and check the estimated end time before saving.")
                    : qsTr("Check the details from Emaild. Save updates your personal copy without sending a reply.");
            } else {
                stagedMessage = qsTr("This event is already in your calendar. You’re viewing the saved event.");
            }
            return;
        }
        // If the selected calendar disappeared, require a new choice.
        const target = sources.find(candidate => destination === "local" ? candidate.local
            : !candidate.local && candidate.online === true && candidate.sourceId === destination);
        original = {};
        draft = {sourceId: target ? target.sourceId : "", title: event.title, location: event.location, notes: "",
            allDay: event.allDay, startDate: event.startDate, endDate: event.endDate,
            startTime: event.startTime || "09:00", endTime: event.endTime || "10:00",
            timeZone: event.timeZone || calendar.systemTimeZone || "", editScope: "series",
            recurrence: defaultRecurrence(event.startDate), mailKey: event.mailKey, invitationUid: event.invitationUid};
        showDraft();
        mailProposal = event;
        stagedMessage = event.estimatedEnd
            ? qsTr("Check the estimated end time. Save adds a personal copy without sending a reply.")
            : qsTr("Review the details from Emaild. Save adds a personal copy without sending a reply.");
    }
    function mailSummary(value) {
        const date = key => new Date(key + "T12:00:00").toLocaleDateString(Qt.locale(ShellTime.localeName), Locale.LongFormat);
        const time = text => {
            const parts = text.split(":").map(Number);
            return ShellTime.formatMinutes(parts[0] * 60 + parts[1]);
        };
        let summary = date(value.startDate);
        if (!value.allDay)
            summary += " · " + time(value.startTime);
        if (value.endDate !== value.startDate)
            summary += " – " + date(value.endDate);
        if (value.allDay)
            summary += " · " + qsTr("All day");
        else
            summary += (value.endDate === value.startDate ? " – " : " · ") + time(value.endTime) + " · " + value.timeZone;
        return summary + "\n" + (value.location || qsTr("No location"));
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
        resetRepeatEdits();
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
        resetRepeatEdits();
        mailProposal = null;
        baseline = JSON.stringify(draft);
        awaitingSave = false;
        awaitingDelete = false;
        pendingScope = "";
        stagedMessage = "";
        stagedTiming = {};
        zoneSearch.text = "";
        calendar.clearError();
        open();
        Qt.callLater(() => {
            if (!root.visible)
                return;
            if (root.mailCancellation)
                closeButton.forceActiveFocus();
            else
                titleInput.forceActiveFocus();
            const viewport = scroll.contentItem as Flickable;
            viewport.contentY = viewport.originY;
        });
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
        if (!canSave || !valid || (!!original.uid && !dirty && !mailUpdate))
            return;
        const event = Object.assign({}, draft);
        if (mailUpdate)
            event.mailChange = mailProposal;
        else if (event.mailKey) {
            if (mailProposal?.mailRevision !== undefined)
                event.mailRevision = mailProposal.mailRevision;
            if (mailProposal?.sequence !== undefined)
                event.sequence = mailProposal.sequence;
        }
        // Even an end explicitly returned to its original value wins.
        if (repeatEditable)
            event.repeatDatesReviewed = true;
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

    component RepeatNumber: ShellSpinBox {
        required property string field
        readonly property bool acceptableInput: !activeFocus || (contentItem as TextInput)?.acceptableInput === true
        implicitHeight: 44
        from: 1
        editable: true
        live: activeFocus
        enabled: root.repeatEditable
        value: root.draft.recurrence[field]
        onValueChanged: if (activeFocus && value !== root.draft.recurrence[field])
            root.setRepeatField(field, value)
        onValueModified: if (value !== root.draft.recurrence[field])
            root.setRepeatField(field, value)
    }

    contentItem: ShellScrollView {
        id: scroll
        revealFocus: true
        stableGutter: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        objectName: "calendarEventScroll"
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 2
            Label {
                Layout.fillWidth: true
                visible: !!root.original.uid
                text: root.selectedSource ? root.sourceLabel(root.selectedSource) : root.original.sourceName || qsTr("Calendar unavailable")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            FieldLabel { visible: !root.original.uid; text: qsTr("Calendar") }
            ShellComboBox {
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
                visible: !root.readOnly && root.sourceMessage.length > 0 && (!root.mailCancellation || !root.sourceWritable)
                text: root.sourceMessage
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: root.sourceWritable ? ShellTheme.onSurfaceMuted : ShellTheme.error
                font.pixelSize: 12
            }
            Label {
                Layout.fillWidth: true
                visible: root.stagedMessage.length > 0
                text: root.stagedMessage
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.accentText
            }
            FieldLabel { visible: root.mailUpdate; text: qsTr("Currently saved") }
            Label {
                objectName: "calendarMailPrevious"
                Layout.fillWidth: true
                visible: root.mailUpdate
                text: root.mailUpdate ? root.mailSummary(root.recordDraft(root.original, "series")) : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
            FieldLabel { visible: root.mailUpdate; text: qsTr("After saving") }
            Label {
                objectName: "calendarMailProposed"
                Layout.fillWidth: true
                visible: root.mailUpdate
                text: root.mailUpdate ? root.mailSummary(root.draft) : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            Label {
                objectName: "calendarMailConflict"
                Layout.fillWidth: true
                visible: !!text
                text: root.conflictMessage
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.weight: Font.DemiBold
                color: ShellTheme.warningContainerForeground
                padding: 10
                background: Rectangle { color: ShellTheme.warningContainer; radius: ControlMetrics.fieldRadius }
                Accessible.role: Accessible.AlertMessage
            }
            CalendarButton {
                objectName: "calendarOriginalEmail"
                visible: root.hasOriginalEmail
                enabled: visible && !root.working && !root.lifecycleBlocked && root.configurationAvailable
                text: qsTr("View Original Email")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                onClicked: root.calendar.viewOriginalEmail(root.original.uid)
            }
            FieldLabel { visible: root.scopeAvailable; text: qsTr("Edit") }
            ShellComboBox {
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
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            FieldLabel { text: qsTr("Title") }
            ShellTextField {
                id: titleInput
                objectName: "calendarEventTitle"
                Layout.fillWidth: true
                implicitHeight: 44
                text: root.draft.title
                enabled: root.editable
                placeholderText: qsTr("What are you planning?")
                Accessible.name: qsTr("Event title")
                onTextEdited: root.setField("title", text)
            }
            ShellSwitch {
                objectName: "calendarEventAllDay"
                text: qsTr("All day")
                checked: root.draft.allDay
                enabled: root.scheduleEditable
                implicitHeight: 44
                onToggled: root.setAllDay(checked)
            }
            FieldLabel { text: qsTr("Starts") }
            CalendarDateInput {
                id: startDateInput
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
            FieldLabel { text: root.draft.allDay ? qsTr("Last day") : qsTr("Ends") }
            CalendarDateInput {
                id: endDateInput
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
                    : qsTr("Enter times in the event’s time zone. Calendar views use your computer’s time zone.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            FieldLabel { visible: !root.draft.allDay; text: qsTr("Event time zone") }
            ShellTextField {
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
            ShellComboBox {
                id: zoneSelector
                objectName: "calendarEventTimeZone"
                Layout.fillWidth: true
                implicitHeight: 44
                visible: !root.draft.allDay
                enabled: root.scheduleEditable && root.zoneChoices.length > 0
                model: root.zoneChoices.map(zone => zone === "floating" ? qsTr("Floating local time") : zone.replace(/_/g, " "))
                currentIndex: root.zoneChoices.indexOf(root.selectedZone)
                onModelChanged: currentIndex = Qt.binding(() => root.zoneChoices.indexOf(root.selectedZone))
                displayText: root.draft.timeZone === "floating" ? qsTr("Floating local time")
                    : root.draft.timeZone.replace(/_/g, " ") || qsTr("Computer time zone")
                Accessible.name: qsTr("Event time zone")
                onActivated: index => root.setField("timeZone", root.zoneChoices[index])
            }
            Label {
                Layout.fillWidth: true
                visible: !root.draft.allDay && zoneSearch.text.length > 0 && root.zoneChoices.length === 0
                text: qsTr("No matching time zones. Try a city, region or UTC.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
            FieldLabel { text: qsTr("Repeat") }
            ShellComboBox {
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
                RepeatNumber {
                    id: repeatInterval
                    field: "interval"
                    objectName: "calendarEventRepeatInterval"
                    Layout.preferredWidth: 120
                    to: 99
                    Accessible.name: qsTr("Repeat interval")
                }
                Label {
                    Layout.fillWidth: true
                    text: root.draft.recurrence.frequency === "daily" ? qsTr("day(s)")
                        : root.draft.recurrence.frequency === "weekly" ? qsTr("week(s)")
                        : root.draft.recurrence.frequency === "monthly" ? qsTr("month(s)") : qsTr("year(s)")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 2
                visible: root.draft.recurrence.frequency === "weekly"
                Repeater {
                    model: [1, 2, 3, 4, 5, 6, 7]
                    ShellCheckBox {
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
            FieldLabel {
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.frequency !== "custom"
                text: qsTr("Repeat ends")
            }
            ShellComboBox {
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
            RepeatNumber {
                id: repeatCount
                field: "count"
                objectName: "calendarEventRepeatCount"
                Layout.fillWidth: true
                to: 999
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.end === "count"
                Accessible.name: qsTr("Total number of occurrences")
            }
            CalendarDateInput {
                id: repeatUntil
                objectName: "calendarEventRepeatUntil"
                Layout.fillWidth: true
                visible: root.draft.recurrence.frequency !== "none" && root.draft.recurrence.end === "until"
                value: root.draft.recurrence.until || root.draft.startDate
                enabled: root.repeatEditable
                accessibleLabel: qsTr("Last repeat date")
                onEdited: value => root.setRepeatField("until", value)
            }
            FieldLabel { text: qsTr("Location") }
            ShellTextField {
                objectName: "calendarEventLocation"
                Layout.fillWidth: true
                implicitHeight: 44
                text: root.draft.location
                enabled: root.editable
                Accessible.name: qsTr("Event location")
                onTextEdited: root.setField("location", text)
            }
            LocationActions {
                objectName: "calendarLocationActions"
                destination: root.draft.location || ""
                enabled: !root.lifecycleBlocked && !root.working
            }
            FieldLabel { text: qsTr("Notes") }
            ShellTextArea {
                objectName: "calendarEventNotes"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(100, implicitHeight)
                text: root.draft.notes
                textFormat: TextEdit.PlainText
                enabled: root.editable
                wrapMode: TextEdit.Wrap
                Accessible.name: qsTr("Event notes")
                onTextChanged: if (activeFocus && root.editable && text !== root.draft.notes) root.setField("notes", text)
            }
            Label {
                Layout.fillWidth: true
                visible: root.readOnly
                textFormat: Text.PlainText
                text: root.activeRecord.readOnlyReason || root.original.readOnlyReason || qsTr("This event cannot be changed here.")
                wrapMode: Text.Wrap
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
            Layout.leftMargin: root.padding; Layout.rightMargin: root.padding
            visible: text.length > 0
            text: root.calendar.errorMessage || (!root.configurationAvailable
                ? qsTr("Calendard preferences are unavailable. Your draft is retained; saving is paused until the connection returns.")
                : !root.readOnly ? root.validationMessage : "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            Accessible.name: text
            color: root.calendar.errorMessage ? ShellTheme.error : ShellTheme.onSurfaceMuted
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: root.padding
            spacing: ControlMetrics.panelGap
            CalendarButton {
                objectName: "calendarEventDelete"
                visible: !!root.original.uid && !root.readOnly && !root.mailUpdate
                text: root.mailCancellation ? qsTr("Remove event…") : qsTr("Delete")
                implicitWidth: Math.max(100, contentItem.implicitWidth + leftPadding + rightPadding + 2)
                implicitHeight: 44
                enabled: root.canDelete
                onClicked: { root.deleteScope = root.draft.editScope; deleteDialog.open(); }
            }
            Item { Layout.fillWidth: true }
            CalendarButton {
                id: closeButton
                objectName: "calendarEventCancel"
                text: root.mailCancellation ? qsTr("Keep event") : root.readOnly ? qsTr("Close") : qsTr("Cancel")
                implicitWidth: Math.max(100, contentItem.implicitWidth + leftPadding + rightPadding + 2)
                implicitHeight: 44
                enabled: !root.working && !root.lifecycleBlocked
                onClicked: root.requestClose()
            }
            CalendarButton {
                objectName: "calendarEventSave"
                visible: !root.readOnly && !root.mailCancellation
                text: root.awaitingSave ? qsTr("Saving…") : qsTr("Save")
                implicitHeight: 44
                highlighted: true
                enabled: root.canSave && root.valid && (!root.original.uid || root.dirty || root.mailUpdate)
                onClicked: root.save()
            }
        }
    }
    Shortcut { sequence: "Escape"; enabled: root.visible && !discardDialog.visible && !deleteDialog.visible && !scopeDialog.visible; onActivated: root.requestClose() }
    Shortcut { sequence: "Ctrl+Return"; enabled: root.visible && !discardDialog.visible && !deleteDialog.visible && !scopeDialog.visible; onActivated: root.save() }
    ShellAppDialog {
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
    ShellAppDialog {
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
    ShellAppDialog {
        id: deleteDialog
        objectName: "calendarDeleteDialog"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        height: Math.min(root.recurring ? 370 : 300, parent.height - 24)
        modal: true
        title: root.mailCancellation ? qsTr("Remove this cancelled event?")
            : root.recurring && root.deleteScope === "series" ? qsTr("Delete the entire series?") : qsTr("Delete this event?")
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Yes
        contentItem: ColumnLayout {
            ShellComboBox {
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
                text: root.mailCancellation ? qsTr("This removes your saved event. No response will be sent to the organizer.")
                    : root.recurring && root.deleteScope === "series" ? qsTr("This removes every event in the series, including its exceptions.")
                    : root.recurring ? qsTr("This occurrence will be removed. The rest of the series stays in your calendar.")
                    : qsTr("This removes the event from this calendar.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                visible: root.selectedSource !== null && !root.selectedSource.local
                text: qsTr("An offline change can reach the provider when sharing resumes. A failed response may leave the remote outcome uncertain.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
            Item { Layout.fillHeight: true }
        }
        onAccepted: {
            if (root.canDelete) {
                root.awaitingDelete = true;
                if (root.mailCancellation) {
                    root.calendar.deleteEvent({sourceId: root.original.sourceId, uid: root.original.uid,
                        revision: root.original.revision, editScope: "series", mailChange: root.mailProposal});
                } else if (root.recurring) {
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
