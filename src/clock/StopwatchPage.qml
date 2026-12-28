pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: page
    objectName: "clockStopwatchPage"

    required property var clock
    readonly property var watch: clock.state.stopwatch ?? ({})
    readonly property var laps: watch.laps ?? []
    readonly property var history: watch.history ?? []
    readonly property bool running: watch.status === "running"
    readonly property bool paused: watch.status === "paused"
    readonly property bool editable: clock.available && !clock.busy && !watch.error && !!watch.status
    readonly property bool compact: availableWidth < 710
    readonly property bool atLimit: laps.length >= watch.lapLimit
    readonly property bool animate: running && visible && clock.available && Window.window?.visible === true
    readonly property real elapsedMs: running && visible ? clock.elapsed(watch, clock.nowMs) : watch.elapsedMs ?? 0
    readonly property real lapMs: Math.max(0, elapsedMs - (laps[laps.length - 1] ?? 0))
    contentWidth: availableWidth
    clip: true
    stableGutter: true
    revealFocus: true

    onAnimateChanged: clock.smooth(animate)
    Component.onDestruction: if (animate && clock) clock.smooth(false)

    function pair(n) { return String(n).padStart(2, "0"); }
    function duration(ms) {
        const s = Math.floor(ms / 1000);
        const hours = s >= 3600 ? pair(Math.floor(s / 3600)) + ":" : "";
        return hours + pair(Math.floor(s / 60) % 60) + ":" + pair(s % 60) + "." + pair(Math.floor(ms / 10) % 100);
    }

    Shortcut {
        sequence: "Ctrl+L"
        enabled: page.visible && page.enabled && lap.enabled && page.running && !confirmClear.visible
        onActivated: lap.click()
    }

    component TimeCell: Label {
        Layout.fillWidth: true
        Layout.preferredWidth: 100
        Layout.minimumWidth: 0
        horizontalAlignment: Text.AlignRight
        color: ShellTheme.onSurface
        font.pixelSize: 16
        font.features: ({tnum: 1})
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 11
        elide: Text.ElideRight
    }

    component LapTable: ColumnLayout {
        id: table
        required property var splits
        readonly property int count: splits.length
        readonly property var lengths: splits.map((ms, i) => ms - (splits[i - 1] ?? 0))
        readonly property int fastest: lengths.length > 1 ? lengths.indexOf(Math.min(...lengths)) : -1
        property int offset: 0
        Layout.fillWidth: true
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.preferredWidth: 68
                color: ShellTheme.onSurfaceMuted
                text: qsTr("Lap")
            }
            TimeCell { text: qsTr("Duration"); font.pixelSize: 13; color: ShellTheme.onSurfaceMuted }
            TimeCell { text: qsTr("Split"); font.pixelSize: 13; color: ShellTheme.onSurfaceMuted }
        }
        Repeater {
            model: Math.min(6, Math.max(0, table.splits.length - table.offset))
            delegate: RowLayout {
                id: row
                required property int index
                readonly property int position: table.splits.length - table.offset - index - 1
                readonly property bool best: position === table.fastest
                Layout.fillWidth: true
                Label {
                    objectName: table.objectName + "Lap" + row.index
                    Layout.preferredWidth: 68
                    color: row.best ? ShellTheme.success : ShellTheme.onSurfaceMuted
                    text: row.best ? qsTr("%1 · Best").arg(row.position + 1) : String(row.position + 1)
                    font.weight: Font.Medium
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 11
                }
                TimeCell {
                    objectName: table.objectName + "Duration" + row.index
                    text: page.duration(table.lengths[row.position] ?? 0)
                    color: row.best ? ShellTheme.success : ShellTheme.onSurface
                    font.weight: row.best ? Font.DemiBold : Font.Normal
                }
                TimeCell {
                    objectName: table.objectName + "Split" + row.index
                    text: page.duration(table.splits[row.position] ?? 0)
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }
        RowLayout {
            visible: table.splits.length > 6
            Layout.fillWidth: true
            ShellButton {
                objectName: table.objectName + "Newer"
                text: qsTr("Newer")
                enabled: table.offset > 0
                Layout.fillWidth: true
                onClicked: table.offset -= 6
            }
            ShellButton {
                objectName: table.objectName + "Older"
                text: qsTr("Older")
                enabled: table.offset + 6 < table.splits.length
                Layout.fillWidth: true
                onClicked: table.offset += 6
            }
        }
        onCountChanged: offset = 0
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: 14
        GridLayout {
            Layout.fillWidth: true
            columns: page.compact ? 1 : 2
            columnSpacing: 14
            rowSpacing: 12
            uniformCellWidths: true

            Pane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                padding: 18
                background: ShellSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: 12
                    ClockDial {
                        objectName: "stopwatchDial"
                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        Layout.preferredWidth: Math.min(page.compact ? 210 : 270, page.availableWidth - 44)
                        Layout.preferredHeight: Layout.preferredWidth
                        heading: page.paused ? qsTr("Paused") : page.running ? qsTr("Running") : qsTr("Stopwatch")
                        value: page.duration(page.elapsedMs)
                        caption: page.atLimit ? qsTr("Lap limit reached") : page.running || page.paused
                            ? qsTr("Lap %1 · %2").arg(page.laps.length + 1).arg(page.duration(page.lapMs))
                            : qsTr("Ready")
                        progress: page.elapsedMs % 60000 / 60000
                        accent: page.paused ? ShellTheme.warning : ShellTheme.appAccent("Clock")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        ShellButton {
                            objectName: "stopwatchPrimary"
                            Layout.fillWidth: true
                            highlighted: true
                            enabled: page.editable
                            text: page.running ? qsTr("Pause") : page.paused ? qsTr("Resume") : qsTr("Start")
                            onClicked: page.clock.request({action: page.running ? "stopwatchPause"
                                : page.paused ? "stopwatchResume" : "stopwatchStart"})
                        }
                        ShellButton {
                            id: lap
                            objectName: "stopwatchLapOrReset"
                            Layout.fillWidth: true
                            enabled: page.editable && (page.paused || (page.running && !page.atLimit && page.lapMs > 0))
                            text: page.paused ? qsTr("Reset") : qsTr("Lap")
                            Accessible.name: page.paused ? qsTr("Save to history and reset") : qsTr("Record lap")
                            onClicked: page.clock.request({action: page.paused ? "stopwatchReset" : "stopwatchLap"})
                        }
                    }
                }
            }

            Pane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                padding: 18
                background: ShellSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: 12
                    Label {
                        text: qsTr("Laps (%1)").arg(page.laps.length)
                        font.weight: Font.DemiBold
                        font.pixelSize: 19
                        color: ShellTheme.onSurface
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !page.laps.length
                        text: qsTr("Press Lap or Ctrl+L while timing to compare each lap with your total time.")
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }
                    LapTable {
                        objectName: "stopwatchLive"
                        visible: page.laps.length > 0
                        splits: page.laps
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("History")
                color: ShellTheme.onBackground
                font.pixelSize: 19
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            ShellButton {
                objectName: "stopwatchClear"
                visible: page.history.length > 0
                enabled: page.editable
                text: qsTr("Clear history")
                onClicked: confirmClear.open()
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            text: qsTr("Resetting a paused stopwatch saves the run here. Clock keeps your last 20 runs.")
        }
        Repeater {
            model: page.history.length
            delegate: Pane {
                id: run
                readonly property var modelData: page.history[index] ?? ({elapsedMs: 0, endedAtMs: 0, laps: []})
                readonly property double endedAtMs: modelData.endedAtMs
                onEndedAtMsChanged: expand.checked = false
                required property int index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                padding: 14
                background: ShellSectionBackground {}
                contentItem: ColumnLayout {
                    RowLayout {
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Label {
                                objectName: "stopwatchTotal" + run.index
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                elide: Text.ElideRight
                                text: page.duration(run.modelData.elapsedMs)
                                color: ShellTheme.onSurface
                                font.features: ({tnum: 1})
                                font.pixelSize: 18
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                wrapMode: Text.Wrap
                                text: ShellTime.formatDateTime(new Date(run.modelData.endedAtMs), false)
                                color: ShellTheme.onSurfaceMuted
                            }
                        }
                        ShellButton {
                            id: expand
                            objectName: "stopwatchExpand" + run.index
                            checkable: true
                            visible: run.modelData.laps.length > 0
                            text: checked ? qsTr("Hide laps") : qsTr("Laps (%1)").arg(run.modelData.laps.length)
                        }
                    }
                    LapTable {
                        objectName: "stopwatchRun" + run.index
                        visible: expand.checked
                        splits: visible ? run.modelData.laps : []
                    }
                }
            }
        }
    }

    ShellAppDialog {
        id: confirmClear
        objectName: "stopwatchConfirmClear"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(360, page.width)
        modal: true
        title: qsTr("Clear all saved stopwatch runs?")
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: {
            close();
            if (page.editable)
                page.clock.request({action: "stopwatchClear"});
        }
    }
}
