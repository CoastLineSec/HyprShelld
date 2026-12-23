pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: view
    required property var clock
    property var world: null
    property var weather: null
    readonly property int margin: width < 500 ? 12 : 22
    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: view.margin
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Label {
            text: qsTr("Clock")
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
        text: view.clock.error || view.clock.state.warning || (!view.clock.available ? qsTr("Clock service unavailable.") : "")
        textFormat: Text.PlainText
        visible: text.length > 0
        wrapMode: Text.Wrap
        color: ShellTheme.error
        Accessible.role: Accessible.AlertMessage
    }

    readonly property var ringing: (clock.state.alarms ?? []).find(row => row.ringing) ?? null

    Pane {
        Layout.fillWidth: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        visible: !!view.ringing
        padding: 8
        background: ShellSectionBackground {}
        contentItem: RowLayout {
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: view.ringing?.label || qsTr("Alarm")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
                Accessible.role: Accessible.AlertMessage
            }
            ShellButton {
                text: qsTr("Snooze 9 min")
                enabled: !view.clock.busy
                onClicked: view.controlAlarm("alarmSnooze")
            }
            ShellButton {
                text: qsTr("Dismiss")
                highlighted: true
                enabled: !view.clock.busy
                onClicked: view.controlAlarm("alarmDismiss")
            }
        }
    }

    function controlAlarm(action) {
        if (ringing)
            clock.request({action, id: ringing.id, occurrence: ringing.occurrence});
    }

    ShellComboBox {
        objectName: "compactNavigation"
        visible: view.width < 550
        Layout.fillWidth: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Accessible.name: qsTr("Clock section")
        model: [qsTr("Timers"), qsTr("Alarms"), qsTr("Stopwatch"), qsTr("World"), qsTr("Focus")]
        currentIndex: navigation.currentIndex
        onActivated: index => navigation.currentIndex = index
    }

    ShellTabBar {
        visible: view.width >= 550
        id: navigation
        objectName: "clockNavigation"
        Layout.fillWidth: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        ShellTabButton { text: qsTr("Timers") }
        ShellTabButton { text: qsTr("Alarms") }
        ShellTabButton { text: qsTr("Stopwatch") }
        ShellTabButton { text: qsTr("World") }
        ShellTabButton { text: qsTr("Focus") }
    }

    StackLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        Layout.minimumWidth: 0
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Layout.bottomMargin: view.margin
        currentIndex: navigation.currentIndex
        TimerPage { clock: view.clock }
        AlarmPage { clock: view.clock }
        StopwatchPage { clock: view.clock }
        Loader {
            active: visible && !!view.world && !!view.weather
            sourceComponent: WorldPage { world: view.world; weather: view.weather }
        }
        FocusPage { clock: view.clock }
    }
}
