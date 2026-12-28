pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: page
    objectName: "clockAlarmPage"

    required property var clock
    readonly property var alarms: clock.state.alarms ?? []
    readonly property bool busy: clock.busy
    readonly property bool editable: clock.available && !busy
    readonly property int nowMinute: Math.floor(clock.nowMs / 60000)
    readonly property var regional: Qt.locale(ShellTime.localeName)
    readonly property var week: Array.from({length: 7}, (_, i) => (regional.firstDayOfWeek + i) % 7 || 7)
    readonly property var presets: [[], [1, 2, 3, 4, 5], [1, 2, 3, 4, 5, 6, 7]]
    property var days: []
    property string editingId: ""
    property bool saving: false
    readonly property bool editing: editingId.length > 0
    readonly property var selected: editing ? alarms.find(a => a.id === editingId) : null

    AlarmSound { id: sound; clock: page.clock }

    contentWidth: availableWidth
    clip: true
    stableGutter: true
    revealFocus: true

    function repeatText(list) {
        if (!list.length)
            return qsTr("Once");
        if (list.length === 7)
            return qsTr("Every day");
        if (list.join() === "1,2,3,4,5")
            return qsTr("Weekdays");
        if (list.join() === "6,7")
            return qsTr("Weekends");
        return week.filter(day => list.includes(day)).map(day => regional.dayName(day % 7, Locale.ShortFormat)).join(", ");
    }
    function alarmTime(alarm) {
        return ShellTime.formatMinutes(alarm.hour * 60 + alarm.minute);
    }
    function nextText(alarm) {
        if (!alarm.enabled)
            return qsTr("Off");
        if (alarm.ringing)
            return qsTr("Ringing");
        const next = new Date(alarm.nextMs);
        if (alarm.snoozed)
            return qsTr("Snoozed until %1").arg(ShellTime.formatAccessibleTime(next, false));
        const today = new Date(nowMinute * 60000);
        const tomorrow = new Date(today);
        tomorrow.setDate(today.getDate() + 1);
        const date = next.toDateString() === today.toDateString() ? qsTr("Today")
            : next.toDateString() === tomorrow.toDateString() ? qsTr("Tomorrow")
            : next.toLocaleDateString(regional, "ddd d MMM");
        return qsTr("%1 at %2").arg(date).arg(ShellTime.formatAccessibleTime(next, false));
    }
    function edit(alarm) {
        editingId = alarm?.id ?? "";
        title.text = alarm?.label ?? "";
        time.text = alarm ? String(alarm.hour).padStart(2, "0") + ":" + String(alarm.minute).padStart(2, "0") : "07:00";
        days = alarm?.days ?? [];
        active.checked = alarm?.enabled ?? true;
    }
    function focusEditor() {
        title.forceActiveFocus(Qt.ShortcutFocusReason);
        title.selectAll();
        const viewport = contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
    }
    function save() {
        if (!saveButton.enabled)
            return;
        saving = true;
        clock.request({action: "alarmSave", id: editingId, occurrence: "", label: title.text.trim(),
                       hour: Math.floor(time.minuteOfDay / 60), minute: time.minuteOfDay % 60,
                       days, enabled: active.checked});
    }
    onBusyChanged: {
        if (!busy && saving) {
            saving = false;
            if (clock.available && !clock.error)
                edit(null);
        }
    }

    Shortcut {
        sequence: "Ctrl+N"
        enabled: page.visible && page.enabled && page.editable && !removeDialog.visible
        onActivated: {
            if (page.editing)
                page.edit(null);
            page.focusEditor();
        }
    }
    Keys.onEscapePressed: event => {
        event.accepted = page.editing && !page.saving;
        if (event.accepted)
            page.edit(null);
    }

    GridLayout {
        width: page.availableWidth
        columns: page.availableWidth < 710 ? 1 : 2
        columnSpacing: 14
        rowSpacing: 14
        uniformCellWidths: true

        Pane {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignTop
            padding: 16
            background: ShellSectionBackground {}
            contentItem: ColumnLayout {
                spacing: 12
                enabled: !page.saving
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: page.editing ? qsTr("Edit alarm") : qsTr("New alarm")
                        color: ShellTheme.onSurface
                        font.pixelSize: 19
                        font.weight: Font.DemiBold
                    }
                    ShellButton {
                        objectName: "alarmSoundButton"
                        text: qsTr("Sound…")
                        enabled: page.editable
                        onClicked: sound.open()
                    }
                }
                TimeInput {
                    id: time
                    objectName: "alarmTime"
                    Layout.fillWidth: true
                    accessibleLabel: qsTr("Alarm time")
                    text: "07:00"
                    onTextEdited: canonical => text = canonical
                    onAccepted: page.save()
                }
                ShellTextField {
                    id: title
                    objectName: "alarmLabel"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: qsTr("Alarm name (optional)")
                    Accessible.name: placeholderText
                    maximumLength: 80
                    onAccepted: page.save()
                }
                Label {
                    objectName: "alarmRepeat"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Repeat · %1").arg(page.repeatText(page.days))
                    color: ShellTheme.onSurface
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: page.week
                        delegate: ShellButton {
                            required property int modelData
                            objectName: "alarmDay" + modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 36
                            horizontalPadding: 1
                            readonly property string shortName: page.regional.dayName(modelData % 7, Locale.ShortFormat)
                            text: shortName.length <= 3 ? shortName
                                : page.regional.dayName(modelData % 7, Locale.NarrowFormat)
                            Accessible.name: qsTr("Repeat on %1").arg(page.regional.dayName(modelData % 7, Locale.LongFormat))
                            Accessible.checkable: true
                            Accessible.checked: highlighted
                            highlighted: page.days.includes(modelData)
                            onClicked: page.days = highlighted ? page.days.filter(d => d !== modelData)
                                : [...page.days, modelData].sort((a, b) => a - b)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: page.presets
                        delegate: ShellButton {
                            required property var modelData
                            required property int index
                            objectName: "alarmPreset" + index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            horizontalPadding: 4
                            text: page.repeatText(modelData)
                            highlighted: page.days.join() === modelData.join()
                            onClicked: page.days = modelData
                        }
                    }
                }
                ShellSwitch {
                    id: active
                    objectName: "alarmEnabled"
                    text: qsTr("Enabled")
                    checked: true
                }
                Label {
                    id: warning
                    objectName: "alarmWarning"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                    text: !page.clock.available ? ""
                        : page.editing && !page.selected ? qsTr("This alarm no longer exists.")
                        : page.selected?.ringing || page.selected?.snoozed ? qsTr("Dismiss the alarm before editing it.")
                        : !page.editing && page.alarms.length >= 64 ? qsTr("Remove an alarm before adding another.") : ""
                }
                RowLayout {
                    Layout.fillWidth: true
                    ShellButton {
                        objectName: "alarmCancel"
                        Layout.fillWidth: true
                        visible: page.editing
                        text: qsTr("Cancel")
                        onClicked: page.edit(null)
                    }
                    ShellButton {
                        id: saveButton
                        objectName: "alarmSave"
                        Layout.fillWidth: true
                        highlighted: true
                        enabled: page.editable && !warning.text && time.minuteOfDay >= 0
                        text: page.editing ? qsTr("Save changes") : qsTr("Add alarm")
                        onClicked: page.save()
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignTop
            spacing: 10
            Label {
                text: qsTr("Saved alarms (%1)").arg(page.alarms.length)
                font.weight: Font.DemiBold
                font.pixelSize: 17
                color: ShellTheme.onBackground
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                text: qsTr("Alarms follow local time. Keep your session running and your computer awake to hear them.")
            }
            Repeater {
                model: page.alarms.length
                delegate: Pane {
                    id: card
                    required property int index
                    readonly property var alarm: page.alarms[index] ?? ({})
                    readonly property bool alerting: !!alarm.ringing || !!alarm.snoozed
                    readonly property string name: alarm.label || qsTr("Alarm")
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    padding: 14
                    background: ShellSectionBackground {}
                    contentItem: ColumnLayout {
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                objectName: "alarmWhen" + card.index
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: page.alarmTime(card.alarm)
                                color: card.alarm.enabled ? ShellTheme.appAccent("Clock") : ShellTheme.onSurfaceMuted
                                font.features: ({tnum: 1})
                                font.pixelSize: 30
                                font.weight: Font.Medium
                            }
                            ShellSwitch {
                                objectName: "alarmToggle" + card.index
                                visible: !card.alerting
                                enabled: page.editable && page.editingId !== card.alarm.id
                                checked: !!card.alarm.enabled
                                Accessible.name: qsTr("Enable %1 at %2").arg(card.name).arg(page.alarmTime(card.alarm))
                                onToggled: page.clock.request({action: "alarmEnable", id: card.alarm.id, occurrence: "", enabled: checked})
                            }
                        }
                        Label {
                            objectName: "alarmName" + card.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: card.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: ShellTheme.onSurface
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }
                        Label {
                            objectName: "alarmNext" + card.index
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: card.alerting ? ShellTheme.appAccent("Clock") : ShellTheme.onSurfaceMuted
                            text: page.repeatText(card.alarm.days ?? []) + " · " + page.nextText(card.alarm)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: page.editable
                            ShellButton {
                                objectName: "alarmEdit" + card.index
                                visible: !card.alerting
                                Layout.fillWidth: true
                                text: qsTr("Edit")
                                onClicked: {
                                    page.edit(card.alarm);
                                    page.focusEditor();
                                }
                            }
                            ShellButton {
                                objectName: "alarmRemove" + card.index
                                visible: !card.alerting
                                Layout.fillWidth: true
                                flat: true
                                text: qsTr("Remove")
                                onClicked: {
                                    removeDialog.alarm = card.alarm;
                                    removeDialog.open();
                                }
                            }
                            ShellButton {
                                objectName: "alarmSnooze" + card.index
                                visible: !!card.alarm.ringing
                                Layout.fillWidth: true
                                text: qsTr("Snooze 9 min")
                                onClicked: page.clock.request({action: "alarmSnooze", id: card.alarm.id,
                                    occurrence: card.alarm.occurrence, minutes: 9})
                            }
                            ShellButton {
                                objectName: "alarmDismiss" + card.index
                                visible: card.alerting
                                Layout.fillWidth: true
                                highlighted: true
                                text: card.alarm.snoozed ? qsTr("End snooze") : qsTr("Dismiss")
                                onClicked: page.clock.request({action: "alarmDismiss", id: card.alarm.id,
                                    occurrence: card.alarm.occurrence})
                            }
                        }
                    }
                }
            }
        }
    }

    ShellAppDialog {
        id: removeDialog
        objectName: "alarmConfirmRemove"
        property var alarm: null
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(360, page.width)
        modal: true
        title: alarm ? qsTr("Remove the alarm at %1?").arg(page.alarmTime(alarm)) : ""
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: {
            close();
            if (page.editable) {
                page.clock.request({action: "alarmRemove", id: alarm.id, occurrence: ""});
                if (page.editingId === alarm.id)
                    page.edit(null);
            }
        }
    }
}
