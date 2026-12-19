pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var mail
    required property var draft
    required property bool backgroundAllowed
    property string selectedZone: ""
    property int refresh: 0
    readonly property var zones: {
        const choices = Array.from(mail.sendTimeZones);
        const query = search.text.trim().replace(/_/g, " ").toLowerCase();
        return query ? choices.filter(zone => zone.replace(/_/g, " ").toLowerCase().includes(query)) : choices;
    }
    readonly property var proposed: {
        // The selected wall time can pass while the review is open.
        if (!selectedZone || refresh < 0)
            return {};
        return mail.scheduleTime(day.text, clock.draftText, selectedZone);
    }
    readonly property bool unchanged: !!draft.scheduleId && draft.timeZone === selectedZone
        && draft.scheduledUtcMs === proposed.scheduledUtcMs
    readonly property string problem: !backgroundAllowed
        ? qsTr("Enable background access for this account in Online Accounts to schedule email.")
        : !zones.length ? qsTr("No matching time zones. Try a city, region or UTC.")
        : search.text.trim() ? qsTr("Choose a matching time zone or clear the search.")
        : proposed.error || (unchanged ? qsTr("Choose a new delivery time.") : "")
    readonly property bool valid: !problem && !!proposed.scheduledUtcMs && !!proposed.label
        && !day.inputMethodComposing && !search.inputMethodComposing && !zonePicker.popup.visible

    spacing: 8
    Component.onCompleted: {
        const initial = mail.scheduleFields(draft.scheduledUtcMs || 0, draft.timeZone || "");
        day.text = initial.date;
        clock.text = initial.time;
        selectedZone = initial.timeZone;
    }

    Timer {
        running: root.visible
        interval: 15000
        repeat: true
        onTriggered: ++root.refresh
    }

    function decision() {
        if (!valid)
            return null;
        const shown = proposed;
        ++refresh;
        if (!valid || shown.scheduledUtcMs !== proposed.scheduledUtcMs || shown.label !== proposed.label)
            return null;
        return {scheduledUtcMs: shown.scheduledUtcMs, timeZone: selectedZone};
    }

    component Caption: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurfaceMuted
        font.weight: Font.Medium
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 10
        rowSpacing: 6
        Caption { text: qsTr("Date · YYYY-MM-DD") }
        Caption { text: qsTr("Time") }
        ShellTextField {
            id: day
            objectName: "emailScheduleDate"
            Layout.fillWidth: true
            Layout.minimumWidth: 132
            Layout.preferredWidth: 164
            implicitHeight: 44
            placeholderText: qsTr("YYYY-MM-DD")
            Accessible.name: qsTr("Delivery date, year-month-day")
            selectByMouse: true
        }
        TimeInput {
            id: clock
            objectName: "emailScheduleTime"
            Layout.fillWidth: true
            Layout.minimumWidth: 210
            Layout.preferredWidth: 248
            accessibleLabel: qsTr("Delivery time")
        }
        Caption {
            text: qsTr("Time zone")
            Layout.columnSpan: 2
        }
        ShellSearchField {
            id: search
            objectName: "emailScheduleZoneSearch"
            Layout.fillWidth: true
            Layout.minimumWidth: 132
            Layout.preferredWidth: 164
            maximumLength: 128
            placeholderText: qsTr("Find a city")
            Accessible.name: qsTr("Search time zones by city or region")
            onAccepted: {
                if (zonePicker.enabled) {
                    zonePicker.forceActiveFocus(Qt.TabFocusReason);
                    zonePicker.popup.open();
                }
            }
        }
        ShellComboBox {
            id: zonePicker
            objectName: "emailScheduleZone"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 248
            implicitHeight: 44
            enabled: root.zones.length > 0
            model: root.zones.map(zone => zone.replace(/_/g, " "))
            currentIndex: root.zones.indexOf(root.selectedZone)
            onModelChanged: currentIndex = Qt.binding(() => root.zones.indexOf(root.selectedZone))
            displayText: search.text.trim() ? qsTr("Matches (%1)").arg(root.zones.length)
                : root.selectedZone.replace(/_/g, " ")
            Accessible.name: qsTr("Delivery time zone")
            onActivated: index => {
                if (root.zones[index]) {
                    root.selectedZone = root.zones[index];
                    search.clear();
                }
            }
        }
    }
    Label {
        objectName: "emailScheduleSummary"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: root.problem || root.proposed.label || ""
        color: root.problem ? ShellTheme.error : ShellTheme.accentText
        font.weight: Font.DemiBold
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
}
