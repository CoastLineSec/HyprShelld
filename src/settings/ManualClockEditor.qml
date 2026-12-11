pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var controller
    required property TimeFormatter formatter
    required property bool available
    readonly property bool editing: controller.editing
    readonly property bool twelveHour: formatter.hourCycle === "12h"
    readonly property bool periodFirst: twelveHour && formatter.periodBeforeHour
    readonly property bool wide: width >= 650
    readonly property var region: Qt.locale(formatter.canonicalLocaleName)
    readonly property var minutes: numbers(60, 0, 2)

    objectName: "manualClockEditor"
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: 10

    function numbers(count, start, digits) {
        const revision = formatter.revision;
        return Array.from({length: count}, (_, i) => formatter.localizedNumber(i + start, digits));
    }

    // Keep the selection tied to the draft when a locale or hour-cycle change
    // replaces the model. Only user activation edits the clock.
    component Choice: ShellComboBox {
        required property int selection
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        implicitHeight: 42
        currentIndex: selection
        onModelChanged: currentIndex = Qt.binding(() => selection)
    }

    GridLayout {
        Layout.fillWidth: true
        visible: !root.editing
        columns: root.width >= 480 ? 2 : 1
        columnSpacing: 12
        ShellButton {
            objectName: "manualClockOpen"
            text: qsTr("Set time manually…")
            implicitHeight: 40
            enabled: root.available && !root.controller.busy
            onClicked: root.controller.begin()
        }
        Label {
            Layout.fillWidth: true
            visible: !root.available && !root.controller.busy
            text: qsTr("Automatic time must be off to adjust the clock.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
    }

    Label {
        objectName: "manualClockZone"
        Layout.fillWidth: true
        visible: root.editing
        text: qsTr("Enter local time in %1. This changes the clock for everyone on this computer.").arg(root.controller.zoneId)
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }

    GridLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.editing
        enabled: root.available && !root.controller.busy
        columns: root.wide ? 2 : 1
        columnSpacing: 18
        rowSpacing: 10

        ColumnLayout {
            Layout.fillWidth: true
            // Reserve room for the month and day before the time row expands.
            Layout.minimumWidth: root.wide ? 304 : 0
            Layout.preferredWidth: 304
            Label {
                text: qsTr("Date")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 13
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Choice {
                    objectName: "manualClockMonth"
                    Layout.minimumWidth: 82
                    Layout.preferredWidth: 112
                    model: Array.from({length: 12}, (_, i) => root.region.standaloneMonthName(i, Locale.ShortFormat))
                    selection: root.controller.month - 1
                    Accessible.name: qsTr("Month")
                    onActivated: index => root.controller.setDate(root.controller.year, index + 1, root.controller.day)
                }
                Choice {
                    objectName: "manualClockDay"
                    Layout.minimumWidth: 66
                    Layout.preferredWidth: 72
                    // Keep a 31st visible when switching to a shorter month.
                    // The controller asks the user to correct invalid dates.
                    model: root.numbers(31, 1, 2)
                    selection: root.controller.day - 1
                    Accessible.name: qsTr("Day")
                    onActivated: index => root.controller.setDate(root.controller.year, root.controller.month, index + 1)
                }
                ShellSpinBox {
                    objectName: "manualClockYear"
                    Layout.preferredWidth: 118
                    implicitHeight: 42
                    from: 1970
                    to: 9999
                    value: root.controller.year
                    locale: root.region
                    textFromValue: (value, locale) => root.formatter.localizedNumber(value)
                    Accessible.name: qsTr("Year")
                    onValueModified: root.controller.setDate(value, root.controller.month, root.controller.day)
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Label {
                text: qsTr("Time")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 13
            }
            GridLayout {
                Layout.fillWidth: true
                columns: root.twelveHour ? 6 : 5
                columnSpacing: 4
                Choice {
                    objectName: "manualClockHour"
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 1 : 0
                    model: root.twelveHour ? root.numbers(12, 1, root.formatter.leadingZero ? 2 : 1) : root.numbers(24, 0, 2)
                    selection: root.twelveHour ? (root.controller.hour + 11) % 12 : root.controller.hour
                    Accessible.name: qsTr("Hour")
                    onActivated: index => {
                        const hour = root.twelveHour ? (index + 1) % 12 + (root.controller.hour >= 12 ? 12 : 0) : index;
                        root.controller.setTime(hour, root.controller.minute, root.controller.second);
                    }
                }
                Label {
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 2 : 1
                    text: root.formatter.timeSeparator
                    color: ShellTheme.onSurfaceMuted
                    Accessible.ignored: true
                }
                Choice {
                    objectName: "manualClockMinute"
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 3 : 2
                    model: root.minutes
                    selection: root.controller.minute
                    Accessible.name: qsTr("Minute")
                    onActivated: index => root.controller.setTime(root.controller.hour, index, root.controller.second)
                }
                Label {
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 4 : 3
                    text: root.formatter.timeSeparator
                    color: ShellTheme.onSurfaceMuted
                    Accessible.ignored: true
                }
                Choice {
                    objectName: "manualClockSecond"
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 5 : 4
                    model: root.minutes
                    selection: root.controller.second
                    Accessible.name: qsTr("Second")
                    onActivated: index => root.controller.setTime(root.controller.hour, root.controller.minute, index)
                }
                Choice {
                    objectName: "manualClockPeriod"
                    Layout.row: 0
                    Layout.column: root.periodFirst ? 0 : 5
                    Layout.minimumWidth: 66
                    visible: root.twelveHour
                    model: root.formatter.dayPeriods
                    selection: root.controller.hour >= 12 ? 1 : 0
                    Accessible.name: qsTr("AM or PM")
                    onActivated: index => root.controller.setTime(root.controller.hour % 12 + 12 * index, root.controller.minute, root.controller.second)
                }
            }
        }
    }

    Choice {
        objectName: "manualClockOccurrence"
        visible: root.editing && root.controller.offsets.length === 2
        enabled: root.available && !root.controller.busy
        model: root.controller.offsets.length === 2
            ? [qsTr("First occurrence · %1").arg(root.controller.offsets[0]),
               qsTr("Second occurrence · %1").arg(root.controller.offsets[1])] : []
        selection: root.controller.occurrence
        displayText: currentIndex < 0 ? qsTr("Choose which occurrence") : currentText
        Accessible.name: qsTr("Repeated local time")
        onActivated: index => root.controller.selectOccurrence(index)
    }
    Label {
        objectName: "manualClockValidation"
        Layout.fillWidth: true
        visible: root.editing && text.length > 0
        text: root.controller.validationText
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.warning
    }
    Label {
        objectName: "manualClockError"
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.controller.errorText
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.error
        Accessible.role: Accessible.AlertMessage
    }
    Label {
        objectName: "manualClockPending"
        Layout.fillWidth: true
        visible: root.controller.busy
        text: qsTr("Waiting for the system…")
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
    }
    RowLayout {
        visible: root.editing
        spacing: 8
        ShellButton {
            objectName: "manualClockApply"
            text: qsTr("Apply")
            implicitHeight: 42
            highlighted: true
            enabled: root.available && root.controller.canApply && !root.controller.busy
            onClicked: root.controller.apply()
        }
        ShellButton {
            objectName: "manualClockCancel"
            text: qsTr("Cancel")
            implicitHeight: 42
            enabled: !root.controller.busy
            onClicked: root.controller.cancel()
        }
    }
}
