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
    readonly property bool worldOpen: navigation.currentIndex === 3
    readonly property color accent: ShellTheme.appAccent("Clock")
    property bool editingCities: false
    spacing: 0

    ShellAppHeader {
        appId: "Clock"
        Layout.fillWidth: true
        TimeClock {
            id: localTime
            running: view.visible && !view.worldOpen
            seconds: ShellTime.showSeconds
        }
        Label {
            objectName: "clockLocalTime"
            visible: !view.worldOpen
            text: ShellTime.formatTime(localTime.now)
            Accessible.name: ShellTime.formatAccessibleTime(localTime.now)
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 16
            font.features: ({tnum: 1})
        }
        ShellAction {
            objectName: "clockManageCities"
            visible: view.worldOpen
            glyph: view.editingCities ? "" : "plus"
            text: view.editingCities ? qsTr("Done") : qsTr("Add city")
            accent: view.accent
            onClicked: view.editingCities = !view.editingCities
        }
        ShellAction {
            objectName: "clockToggleFocus"
            visible: view.width >= 550 && (navigation.currentIndex === 0 || navigation.currentIndex === 4)
            glyph: navigation.currentIndex === 0 ? "focus" : "hourglass"
            text: navigation.currentIndex === 0 ? qsTr("Focus") : qsTr("Timer")
            accent: view.accent
            onClicked: navigation.currentIndex = navigation.currentIndex === 0 ? 4 : 0
        }
    }

    Shortcut {
        sequences: [StandardKey.Find]
        enabled: view.worldOpen && !view.editingCities && view.enabled
        onActivated: view.editingCities = true
    }
    Shortcut {
        sequence: "Escape"
        enabled: view.worldOpen && view.editingCities
        onActivated: view.editingCities = false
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
        Layout.topMargin: 4
        Layout.bottomMargin: 4
        Layout.fillWidth: true
        Layout.leftMargin: view.margin
        Layout.rightMargin: view.margin
        Accessible.name: qsTr("Clock section")
        model: [qsTr("Timers"), qsTr("Alarms"), qsTr("Stopwatch"), qsTr("World"), qsTr("Focus")]
        currentIndex: navigation.currentIndex
        onActivated: index => navigation.currentIndex = index
    }

    Item {
        id: navigation
        objectName: "clockNavigation"
        property int currentIndex: 0
        visible: view.width >= 550
        Layout.fillWidth: true
        Layout.preferredHeight: 52
        onCurrentIndexChanged: view.editingCities = false
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: ShellTheme.divider
        }
        TabBar {
            id: tabs
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - 16, 506)
            height: parent.height
            property bool ready: false
            Component.onCompleted: ready = true
            currentIndex: ready ? [3, 1, 2, 0].indexOf(navigation.currentIndex === 4 ? 0 : navigation.currentIndex) : -1
            onCurrentIndexChanged: {
                if (ready && currentIndex >= 0 && !(currentIndex === 3 && navigation.currentIndex === 4))
                    navigation.currentIndex = [3, 1, 2, 0][currentIndex];
            }
            background: null
            Repeater {
                model: [
                    {glyph: "globe", title: qsTr("World clock")},
                    {glyph: "alarm-clock", title: qsTr("Alarms")},
                    {glyph: "timer", title: qsTr("Stopwatch")},
                    {glyph: "hourglass", title: qsTr("Timer")}
                ]
                delegate: ShellTabButton {
                    id: tab
                    objectName: "clockTab_" + modelData.glyph
                    required property var modelData
                    height: tabs.height
                    topInset: 0
                    bottomInset: 0
                    text: modelData.glyph === "hourglass" && navigation.currentIndex === 4 ? qsTr("Focus") : modelData.title
                    readonly property color ink: checked ? view.accent : ShellTheme.onSurfaceMuted
                    contentItem: RowLayout {
                        spacing: 8
                        Item { Layout.fillWidth: true }
                        ShellGlyph { name: tab.modelData.glyph; size: 17; color: tab.ink }
                        Label {
                            text: tab.text
                            color: tab.ink
                            font.pixelSize: 14
                            font.weight: tab.checked ? Font.DemiBold : Font.Medium
                            elide: Text.ElideRight
                            Layout.minimumWidth: 0
                        }
                        Item { Layout.fillWidth: true }
                    }
                    background: Rectangle {
                        color: tab.hovered ? ShellTheme.surfaceHover : "transparent"
                        border.width: tab.showFocus ? ControlMetrics.focusWidth : 0
                        border.color: ControlMetrics.focusColor
                        radius: ControlMetrics.fieldRadius
                        Rectangle {
                            visible: tab.checked
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width - 14
                            height: 3
                            radius: 2
                            color: view.accent
                        }
                    }
                }
            }
        }
    }

    StackLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        Layout.minimumWidth: 0
        readonly property int inset: view.worldOpen && !view.editingCities ? 0 : view.margin
        Layout.leftMargin: inset
        Layout.rightMargin: inset
        Layout.topMargin: inset / 2
        Layout.bottomMargin: inset
        currentIndex: navigation.currentIndex
        TimerPage { clock: view.clock }
        AlarmPage { clock: view.clock }
        StopwatchPage { clock: view.clock }
        Loader {
            active: visible && !!view.world && !!view.weather
            sourceComponent: view.editingCities ? management : overview
            Component {
                id: management
                WorldPage {
                    world: view.world
                    weather: view.weather
                    Component.onCompleted: focusSearch()
                }
            }
            Component {
                id: overview
                WorldOverview {
                    world: view.world
                    weather: view.weather
                    now: new Date(view.clock.nowMs)
                    onManage: view.editingCities = true
                }
            }
        }
        FocusPage { clock: view.clock }
    }
}
