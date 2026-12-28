pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: page
    objectName: "clockTimerPage"

    required property var clock
    readonly property var timers: clock.state.timers ?? []
    readonly property bool editable: clock.available && !clock.busy
    readonly property bool compact: availableWidth < 710
    readonly property int duration: (hours.value * 3600 + minutes.value * 60 + seconds.value) * 1000
    readonly property bool valid: hours.valid && minutes.valid && seconds.valid && duration > 0
    property string selectedId: ""
    property int restarting: -1
    // Restart changes the timer ID to invalidate notifications for the old run.
    onTimersChanged: {
        if (restarting >= 0 && timers[restarting] && timers[restarting].id !== selectedId) {
            selectedId = timers[restarting].id;
            restarting = -1;
        }
    }
    readonly property var current: timers.find(t => t.id === selectedId) ?? timers[timers.length - 1] ?? null
    readonly property bool finished: current?.status === "finished"
    readonly property bool paused: current?.status === "paused"
    readonly property real remainingMs: current ? clock.remaining(current, clock.nowMs) : valid ? duration : 0
    readonly property int displayedSeconds: Math.ceil(Math.max(0, remainingMs) / 1000)

    contentWidth: availableWidth
    clip: true
    stableGutter: true
    revealFocus: true

    function pair(n) { return String(n).padStart(2, "0"); }
    function durationText(s) {
        return (s >= 3600 ? pair(Math.floor(s / 3600)) + ":" : "") + pair(Math.floor(s / 60) % 60) + ":" + pair(s % 60);
    }

    function submit() {
        if (!start.enabled)
            return;
        restarting = -1;
        selectedId = "";
        clock.request({action: "start", durationMs: duration, label: title.text.trim()});
        toTop();
    }
    function toTop() {
        const viewport = contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
    }
    function command(action) {
        if (!current || !editable)
            return;
        selectedId = current.id;
        restarting = action === "restart" ? timers.findIndex(t => t.id === selectedId) : -1;
        clock.request({action, id: current.id});
    }

    Shortcut {
        sequence: "Ctrl+N"
        enabled: page.enabled && page.visible
        onActivated: {
            title.forceActiveFocus(Qt.ShortcutFocusReason);
            title.selectAll();
        }
    }

    component Digits: ColumnLayout {
        id: digits
        required property string unit
        required property int limit
        property alias text: number.text
        readonly property int value: Number(text)
        readonly property bool valid: text.length > 0 && value <= limit
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 90
        spacing: 4
        ShellTextField {
            id: number
            objectName: digits.objectName + "Input"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 65
            Accessible.name: digits.unit
            font.pixelSize: 29
            font.features: ({tnum: 1})
            maximumLength: 2
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator { regularExpression: /[0-9]{1,2}/ }
            color: digits.valid ? ShellTheme.onSurface : ShellTheme.error
            horizontalAlignment: TextInput.AlignHCenter
            onActiveFocusChanged: {
                if (activeFocus)
                    selectAll();
                else if (digits.valid)
                    text = page.pair(digits.value);
            }
            Keys.onUpPressed: text = page.pair(Math.min(digits.limit, digits.value + 1))
            Keys.onDownPressed: text = page.pair(Math.max(0, digits.value - 1))
            onAccepted: page.submit()
        }
        Label {
            text: digits.unit
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            Layout.alignment: Qt.AlignHCenter
        }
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
                        objectName: "clockTimerDial"
                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        Layout.preferredWidth: Math.min(page.compact ? 210 : 270, page.availableWidth - 44)
                        Layout.preferredHeight: Layout.preferredWidth
                        heading: page.current ? page.current.label || qsTr("Timer") : qsTr("Duration")
                        value: page.durationText(page.displayedSeconds)
                        caption: {
                            if (!page.current && !page.valid)
                                return qsTr("Set a duration");
                            if (page.finished)
                                return qsTr("Finished");
                            if (page.paused)
                                return qsTr("Paused");
                            const end = new Date(page.clock.nowMs + page.remainingMs);
                            const time = ShellTime.formatTime(end, true);
                            return time ? qsTr("Ends at %1").arg(time) : "";
                        }
                        progress: page.finished ? 1 : page.current ? page.displayedSeconds * 1000 / page.current.durationMs
                            : page.valid ? 1 : 0
                        accent: page.finished ? ShellTheme.success : page.paused ? ShellTheme.warning : ShellTheme.appAccent("Clock")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: !!page.current
                        enabled: page.editable
                        spacing: 5
                        ShellButton {
                            id: primary
                            objectName: "clockPrimary"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            highlighted: true
                            text: page.finished ? qsTr("Dismiss") : page.paused ? qsTr("Resume") : qsTr("Pause")
                            onClicked: page.command(page.finished ? "dismiss" : page.paused ? "resume" : "pause")
                        }
                        ShellButton {
                            objectName: "clockRestart"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: qsTr("Restart")
                            onClicked: page.command("restart")
                        }
                        ShellButton {
                            objectName: "clockRemove"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: qsTr("Remove")
                            visible: !page.finished
                            flat: true
                            onClicked: page.command("remove")
                        }
                    }
                    Label {
                        visible: !page.current
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        color: ShellTheme.onSurfaceMuted
                        text: qsTr("Timers keep running when you close Clock.")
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
                    spacing: 13
                    Label {
                        text: qsTr("New timer")
                        font.weight: Font.DemiBold
                        font.pixelSize: 19
                        color: ShellTheme.onSurface
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        LayoutMirroring.enabled: false
                        LayoutMirroring.childrenInherit: true
                        spacing: 8
                        Digits {
                            id: hours
                            objectName: "clockHours"
                            unit: qsTr("Hours")
                            text: "00"
                            limit: 99
                        }
                        Digits {
                            id: minutes
                            objectName: "clockMinutes"
                            unit: qsTr("Minutes")
                            text: "05"
                            limit: 59
                        }
                        Digits {
                            id: seconds
                            objectName: "clockSeconds"
                            unit: qsTr("Seconds")
                            text: "00"
                            limit: 59
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: [1, 5, 15, 30]
                            delegate: ShellButton {
                                required property int modelData
                                objectName: "clockPreset" + modelData
                                text: qsTr("%1 min").arg(modelData)
                                horizontalPadding: 5
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                highlighted: page.valid && page.duration === modelData * 60000
                                onClicked: {
                                    hours.text = seconds.text = "00";
                                    minutes.text = page.pair(modelData);
                                }
                            }
                        }
                    }
                    ShellTextField {
                        id: title
                        objectName: "clockLabel"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Timer name (optional)")
                        Accessible.name: placeholderText
                        maximumLength: 80
                        onAccepted: page.submit()
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        color: ShellTheme.error
                        wrapMode: Text.Wrap
                        text: page.timers.length >= 64 ? qsTr("Remove a timer before starting another.")
                            : !page.valid ? qsTr("Choose 1 second to 99 hours, 59 minutes and 59 seconds.") : ""
                    }
                    ShellButton {
                        id: start
                        objectName: "clockStart"
                        Layout.fillWidth: true
                        highlighted: true
                        text: qsTr("Start timer")
                        enabled: page.editable && page.valid && page.timers.length < 64
                        onClicked: page.submit()
                    }
                }
            }
        }

        Label {
            visible: page.timers.length > 1
            text: qsTr("All timers (%1)").arg(page.timers.length)
            font.weight: Font.DemiBold
            font.pixelSize: 17
            color: ShellTheme.onBackground
        }
        Repeater {
            model: page.timers.length > 1 ? page.timers.length : 0
            delegate: ShellItemDelegate {
                id: choice
                required property int index
                readonly property var timer: page.timers[index] ?? ({})
                readonly property string name: timer.label || qsTr("Timer %1").arg(index + 1)
                readonly property string status: timer.status === "finished" ? qsTr("Finished")
                    : timer.status === "paused" ? qsTr("Paused") : qsTr("Running")
                readonly property string timeLeft: timer.id
                    ? page.durationText(Math.ceil(page.clock.remaining(timer, page.clock.nowMs) / 1000)) : ""
                objectName: "clockSelect" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                selectedOption: page.current?.id === timer.id
                Accessible.name: [name, status, timeLeft].join(", ")
                Accessible.selected: selectedOption
                onClicked: {
                    page.restarting = -1;
                    page.selectedId = timer.id;
                    primary.forceActiveFocus(Qt.ShortcutFocusReason);
                    page.toTop();
                }
                contentItem: RowLayout {
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: choice.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.onSurface
                    }
                    Label { text: choice.status; color: ShellTheme.onSurfaceMuted }
                    Label {
                        text: choice.timeLeft
                        font.pixelSize: 18
                        font.features: ({tnum: 1})
                        color: ShellTheme.appAccent("Clock")
                    }
                }
            }
        }
    }
}
