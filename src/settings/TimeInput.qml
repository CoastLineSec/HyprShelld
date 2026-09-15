pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

// The display follows desktop preferences; text is the canonical HH:mm input.
// Choosing a different hour cycle never edits the saved schedule.
FocusScope {
    id: root
    property string text: "00:00"
    property string draftText: text
    property string accessibleLabel: qsTr("Time")
    readonly property int minuteOfDay: {
        const match = /^(\d{1,2}):(\d{2})$/.exec(draftText);
        if (!match || Number(match[1]) > 23 || Number(match[2]) > 59)
            return -1;
        return Number(match[1]) * 60 + Number(match[2]);
    }
    readonly property int safeMinute: Math.max(0, minuteOfDay)
    readonly property bool twelveHour: ShellTime.hourCycle === "12h"
    readonly property bool periodFirst: twelveHour && ShellTime.formatter.periodBeforeHour
    readonly property int selectedHour: minuteOfDay < 0 ? -1 : twelveHour ? (Math.floor(safeMinute / 60) + 11) % 12 : Math.floor(safeMinute / 60)
    readonly property int selectedMinute: minuteOfDay < 0 ? -1 : safeMinute % 60
    readonly property int selectedPeriod: Math.floor(safeMinute / 720)
    readonly property var hourChoices: {
        const regional = ShellTime.formatter.revision;
        return Array.from({length: root.twelveHour ? 12 : 24},
            (_, index) => ShellTime.formatter.localizedNumber(root.twelveHour ? index + 1 : index, root.twelveHour && !ShellTime.leadingZero ? 1 : 2));
    }
    readonly property var minuteChoices: {
        const regional = ShellTime.formatter.revision;
        return Array.from({length: 60}, (_, index) => ShellTime.formatter.localizedNumber(index, 2));
    }
    signal textEdited(string canonical)
    signal accepted()
    signal editingFinished()

    implicitWidth: fields.implicitWidth
    implicitHeight: fields.implicitHeight

    // User selections must not replace the caller's authoritative input binding.
    // Any later external update, including a reset, reconciles the local draft.
    onTextChanged: draftText = text

    function selectTime(hour, minute, period) {
        if (!enabled)
            return;
        if (hour < 0)
            hour = twelveHour ? (Math.floor(safeMinute / 60) + 11) % 12 : Math.floor(safeMinute / 60);
        if (minute < 0)
            minute = safeMinute % 60;
        if (period < 0)
            period = Math.floor(safeMinute / 720);
        const resolvedHour = twelveHour ? (hour + 1) % 12 + period * 12 : hour;
        draftText = String(resolvedHour).padStart(2, "0") + ":" + String(minute).padStart(2, "0");
        textEdited(draftText);
        editingFinished();
    }

    GridLayout {
        id: fields
        anchors.fill: parent
        columns: root.twelveHour ? 4 : 3
        columnSpacing: 4
        ComboBox {
            id: hours
            objectName: root.objectName + "Hour"
            Layout.row: 0
            Layout.column: root.periodFirst ? 1 : 0
            Layout.fillWidth: true
            Layout.minimumWidth: 58
            implicitHeight: 44
            model: root.hourChoices
            currentIndex: root.selectedHour
            // Replacing localized choices resets a ComboBox's index even if
            // the selected time has not changed. Restore its input binding.
            onModelChanged: currentIndex = Qt.binding(() => root.selectedHour)
            Accessible.name: root.accessibleLabel + qsTr(" · Hour")
            onActivated: root.selectTime(currentIndex, minutes.currentIndex, Math.floor(root.safeMinute / 720))
        }
        Label {
            Layout.row: 0
            Layout.column: root.periodFirst ? 2 : 1
            text: ShellTime.formatter.timeSeparator
            color: ShellTheme.onSurfaceMuted
            Accessible.ignored: true
        }
        ComboBox {
            id: minutes
            objectName: root.objectName + "Minute"
            Layout.row: 0
            Layout.column: root.periodFirst ? 3 : 2
            Layout.fillWidth: true
            Layout.minimumWidth: 58
            implicitHeight: 44
            model: root.minuteChoices
            currentIndex: root.selectedMinute
            onModelChanged: currentIndex = Qt.binding(() => root.selectedMinute)
            Accessible.name: root.accessibleLabel + qsTr(" · Minute")
            onActivated: root.selectTime(hours.currentIndex, currentIndex, Math.floor(root.safeMinute / 720))
        }
        ComboBox {
            objectName: root.objectName + "Period"
            Layout.row: 0
            Layout.column: root.periodFirst ? 0 : 3
            Layout.fillWidth: true
            Layout.minimumWidth: 66
            implicitHeight: 44
            visible: root.twelveHour
            model: ShellTime.formatter.dayPeriods
            currentIndex: root.selectedPeriod
            onModelChanged: currentIndex = Qt.binding(() => root.selectedPeriod)
            Accessible.name: root.accessibleLabel + qsTr(" · AM or PM")
            onActivated: root.selectTime(hours.currentIndex, minutes.currentIndex, currentIndex)
        }
    }
    Keys.onReturnPressed: accepted()
    Keys.onEnterPressed: accepted()
}
