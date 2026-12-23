pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: view
    required property var clock
    readonly property int margin: width < 500 ? 12 : 22
    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: view.margin
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Label {
            text: qsTr("Timers")
            font.pixelSize: 26
            font.weight: Font.DemiBold
            color: ShellTheme.onBackground
            Layout.fillWidth: true
        }
        TimeClock {
            id: localTime
            running: view.visible
            seconds: ShellTime.showSeconds
        }
        Label {
            objectName: "clockLocalTime"
            text: ShellTime.formatTime(localTime.now)
            Accessible.name: ShellTime.formatAccessibleTime(localTime.now)
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 17
            font.features: ({tnum: 1})
        }
    }

    Label {
        objectName: "clockStatus"
        Layout.fillWidth: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        text: view.clock.error || (!view.clock.available ? qsTr("Clock service unavailable.") : "")
        textFormat: Text.PlainText
        visible: text.length > 0
        wrapMode: Text.Wrap
        color: ShellTheme.error
        Accessible.role: Accessible.AlertMessage
    }

    TimerPage {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Layout.bottomMargin: view.margin
        clock: view.clock
    }
}
