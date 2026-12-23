pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property BarClockSummary summary
    readonly property var clock: summary?.service
    readonly property bool ready: !!clock?.available && !clock.busy
    signal backRequested()
    objectName: "barClockPanel"

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            BarCalendarAction {
                objectName: "barClockBack"
                text: qsTr("Calendar")
                focus: true
                onClicked: root.backRequested()
            }
            Item { Layout.fillWidth: true }
            BarCalendarAction {
                objectName: "barClockOpen"
                text: qsTr("Open Clock")
                enabled: !!root.clock && !root.clock.busy
                onClicked: root.clock?.openApp()
            }
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: body.implicitHeight
            clip: true
            revealFocus: true
            stableGutter: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: body
                width: scroll.availableWidth
                spacing: 8
                Detail {
                    objectName: "barClockError"
                    visible: !!text
                    text: root.clock?.error || root.clock?.state?.warning || (root.clock?.available ? "" : qsTr("Connecting to Clock…"))
                    color: root.clock?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: root.summary?.alerts ?? []
                    delegate: BarPanelCard {
                        id: alarm
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        implicitHeight: alertColumn.implicitHeight + 12

                        ColumnLayout {
                            id: alertColumn
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 2
                            Detail {
                                objectName: "barClockAlert" + alarm.index
                                text: alarm.modelData.ringing ? qsTr("Alarm ringing") : qsTr("Snoozed alarm")
                                leftPadding: 5
                                font.weight: Font.DemiBold
                            }
                            RowLayout {
                                enabled: root.ready
                                BarCalendarAction {
                                    objectName: "barClockSnooze" + alarm.index
                                    Layout.fillWidth: true
                                    visible: !!alarm.modelData.ringing
                                    text: qsTr("Snooze 9 min")
                                    onClicked: root.clock?.request({action: "alarmSnooze", id: alarm.modelData.id,
                                        occurrence: alarm.modelData.occurrence, minutes: 9})
                                }
                                BarCalendarAction {
                                    objectName: "barClockAlarmDismiss" + alarm.index
                                    Layout.fillWidth: true
                                    text: alarm.modelData.snoozed ? qsTr("End snooze") : qsTr("Dismiss")
                                    onClicked: root.clock?.request({action: "alarmDismiss", id: alarm.modelData.id,
                                        occurrence: alarm.modelData.occurrence})
                                }
                            }
                        }
                    }
                }
                Detail {
                    objectName: "barClockNext"
                    text: root.summary?.alarmText ?? ""
                    visible: !!text
                    color: ShellTheme.onSurfaceMuted
                    horizontalAlignment: Text.AlignHCenter
                }
                BarPanelCard {
                    Layout.fillWidth: true
                    implicitHeight: presets.implicitHeight + 16
                    ColumnLayout {
                        id: presets
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4
                        BarPanelHeading {
                            text: qsTr("Start a timer")
                            compact: true
                            inset: 4
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            enabled: root.ready && (root.summary?.timers.length ?? 0) < 64
                            Repeater {
                                model: [1, 5, 15]
                                delegate: BarCalendarAction {
                                    required property int modelData
                                    objectName: "barClockStart" + modelData
                                    Layout.fillWidth: true
                                    text: qsTr("%1 min").arg(modelData)
                                    actionName: qsTr("Start a %1 minute timer").arg(modelData)
                                    onClicked: root.clock?.request({action: "start", durationMs: modelData * 60000,
                                        label: ""})
                                }
                            }
                        }
                    }
                }
                Repeater {
                    model: root.summary?.countdowns ?? []
                    delegate: BarPanelCard {
                        id: timer
                        required property var modelData
                        required property int index
                        readonly property bool finished: modelData.status === "finished"
                        readonly property bool paused: modelData.status === "paused"
                        readonly property string name: !modelData.phase && (root.summary?.timers.length ?? 0) > 1
                            ? qsTr("Timer %1").arg(index + (root.summary.session ? 0 : 1))
                            : (root.summary?.kind(modelData) ?? "")
                        Layout.fillWidth: true
                        implicitHeight: timerRow.implicitHeight + 12
                        RowLayout {
                            id: timerRow
                            anchors.fill: parent
                            anchors.margins: 6
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Detail {
                                    objectName: "barClockName" + timer.index
                                    text: timer.name
                                    leftPadding: 6
                                    color: ShellTheme.onSurfaceMuted
                                }
                                Detail {
                                    objectName: "barClockTime" + timer.index
                                    text: timer.finished ? qsTr("Finished")
                                        : (root.summary?.duration(timer.modelData) ?? "")
                                    leftPadding: 6
                                    font.pixelSize: 17
                                    font.weight: Font.DemiBold
                                    font.features: { "tnum": 1 }
                                }
                            }
                            BarCalendarAction {
                                objectName: "barClockAction" + timer.index
                                enabled: root.ready
                                text: timer.finished ? qsTr("Dismiss") : timer.paused ? qsTr("Resume") : qsTr("Pause")
                                actionName: qsTr("%1 · %2").arg(text).arg(timer.name)
                                onClicked: {
                                    if (timer.modelData.phase)
                                        root.clock?.request({action: timer.finished ? "focusDismiss"
                                            : timer.paused ? "focusResume" : "focusPause"});
                                    else
                                        root.clock?.request({action: timer.finished ? "dismiss"
                                            : timer.paused ? "resume" : "pause", id: timer.modelData.id});
                                }
                            }
                        }
                    }
                }
                Detail {
                    visible: !!root.clock?.available && !root.summary?.countdowns.length
                        && !root.summary?.alerts.length && !root.summary?.nextAlarm
                    topPadding: 18
                    text: qsTr("No active timers or upcoming alarms")
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }
    }

    component Detail: Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        elide: wrapMode === Text.NoWrap ? Text.ElideRight : Text.ElideNone
    }
}
