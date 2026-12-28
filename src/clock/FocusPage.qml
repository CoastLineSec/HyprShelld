pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: page
    objectName: "clockFocusPage"
    required property var clock

    readonly property var session: clock.state.focus ?? ({})
    readonly property string status: session.status ?? ""
    readonly property bool editable: !!status && clock.available && !clock.busy && !session.error
    readonly property bool compact: availableWidth < 710
    readonly property bool paused: status === "paused"
    readonly property bool ongoing: paused || status === "running"
    readonly property bool resting: session.phase === "break"
    readonly property bool finished: status === "finished"
    readonly property bool finalRound: session.round === session.rounds
    readonly property real remainingMs: ongoing && visible ? clock.remaining(session, clock.nowMs)
        : finished ? 0 : work.value * 60000
    readonly property int remainingSeconds: Math.ceil(Math.max(0, remainingMs) / 1000)
    readonly property int totalMinutes: work.value * rounds.value + rest.value * (rounds.value - 1)
    readonly property bool silencing: status === "running" && !resting && !!session.quiet

    contentWidth: availableWidth
    clip: true
    stableGutter: true
    revealFocus: true

    function pair(n) { return String(n).padStart(2, "0"); }
    function duration(s) {
        return (s >= 3600 ? pair(Math.floor(s / 3600)) + ":" : "") + pair(Math.floor(s / 60) % 60) + ":" + pair(s % 60);
    }

    // Unrelated service updates must not reset a plan being edited.
    function restorePlan() {
        if (!status || !work || !rest || !rounds || !quiet)
            return;
        work.value = session.workMinutes ?? 25;
        rest.value = session.breakMinutes ?? 5;
        rounds.value = session.rounds ?? 4;
        quiet.checked = session.quiet === true;
    }
    Component.onCompleted: restorePlan()
    onStatusChanged: {
        restorePlan();
        if (!ongoing && confirmStop)
            confirmStop.close();
    }

    function start() {
        if (!editable || ongoing)
            return;
        clock.request({action: "focusStart", workMinutes: work.value, breakMinutes: rest.value,
                       rounds: rounds.value, quiet: quiet.checked});
        const viewport = contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
    }

    GridLayout {
        width: page.availableWidth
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
                spacing: 14
                ClockDial {
                    objectName: "focusDial"
                    Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                    Layout.preferredWidth: Math.min(page.compact ? 210 : 270, page.availableWidth - 44)
                    Layout.preferredHeight: Layout.preferredWidth
                    heading: page.finished ? qsTr("Session complete") : page.resting ? qsTr("Break") : qsTr("Focus")
                    value: page.duration(page.remainingSeconds)
                    caption: page.paused ? qsTr("Paused") : page.finished ? qsTr("Finished")
                        : page.ongoing ? qsTr("Round %1 of %2").arg(page.session.round).arg(page.session.rounds)
                        : qsTr("Ready")
                    progress: page.ongoing ? page.remainingSeconds * 1000 / page.session.durationMs : 1
                    accent: page.paused ? ShellTheme.warning
                        : page.finished || page.resting ? ShellTheme.success : ShellTheme.appAccent("Clock")
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: page.ongoing || page.finished
                    spacing: 6
                    Repeater {
                        model: page.session.rounds ?? 0
                        delegate: Rectangle {
                            required property int index
                            Layout.fillWidth: true
                            implicitHeight: ControlMetrics.railHeight
                            radius: ControlMetrics.radius(height)
                            color: page.finished || index < page.session.round - 1 || (page.resting && index === page.session.round - 1)
                                ? ShellTheme.success : index === page.session.round - 1 ? ShellTheme.appAccent("Clock") : ShellTheme.track
                            Accessible.ignored: true
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: page.ongoing
                    enabled: page.editable
                    spacing: 6
                    ShellButton {
                        objectName: "focusPause"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: page.paused ? qsTr("Resume") : qsTr("Pause")
                        highlighted: true
                        onClicked: page.clock.request({action: page.paused ? "focusResume" : "focusPause"})
                    }
                    ShellButton {
                        objectName: "focusSkip"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: page.finalRound ? qsTr("Finish") : qsTr("Skip")
                        Accessible.name: page.finalRound ? text : page.resting ? qsTr("Skip break") : qsTr("Skip focus interval")
                        onClicked: page.clock.request({action: "focusSkip"})
                    }
                    ShellButton {
                        objectName: "focusStop"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("Stop")
                        flat: true
                        onClicked: confirmStop.open()
                    }
                }

                ShellButton {
                    objectName: "focusDismiss"
                    Layout.fillWidth: true
                    visible: page.finished
                    enabled: page.editable
                    text: qsTr("Dismiss")
                    onClicked: page.clock.request({action: "focusDismiss"})
                }

                Label {
                    objectName: "focusNext"
                    Layout.fillWidth: true
                    visible: !page.finished
                    horizontalAlignment: Text.AlignHCenter
                    text: !page.ongoing ? qsTr("%1 minutes including breaks").arg(page.totalMinutes)
                        : page.finalRound ? qsTr("Last focus interval")
                        : page.resting ? qsTr("Next · %1 min of focus").arg(page.session.workMinutes)
                        : qsTr("Next · %1 min break").arg(page.session.breakMinutes)
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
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
                spacing: 11
                Label {
                    text: qsTr("Session plan")
                    font.weight: Font.DemiBold
                    font.pixelSize: 19
                    color: ShellTheme.onSurface
                }

                GridLayout {
                    columns: 2
                    columnSpacing: 10
                    rowSpacing: 8
                    Layout.fillWidth: true
                    enabled: page.editable && !page.ongoing

                    Label {
                        id: workLabel
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Focus minutes")
                        color: ShellTheme.onSurface
                    }
                    ShellSpinBox {
                        id: work
                        objectName: "focusWork"
                        from: 1
                        to: 180
                        value: 25
                        editable: true
                        Accessible.name: workLabel.text
                    }
                    Label {
                        id: restLabel
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Break minutes")
                        color: ShellTheme.onSurface
                    }
                    ShellSpinBox {
                        id: rest
                        objectName: "focusRest"
                        from: 1
                        to: 60
                        value: 5
                        editable: true
                        enabled: rounds.value > 1
                        Accessible.name: restLabel.text
                    }
                    Label {
                        id: roundsLabel
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Rounds")
                        color: ShellTheme.onSurface
                    }
                    ShellSpinBox {
                        id: rounds
                        objectName: "focusRounds"
                        from: 1
                        to: 12
                        value: 4
                        editable: true
                        Accessible.name: roundsLabel.text
                    }
                }

                ShellSwitchDelegate {
                    id: quiet
                    objectName: "focusQuiet"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: page.editable && !page.ongoing
                    text: qsTr("Quiet while focusing")
                    Accessible.description: explanation.text
                }
                Label {
                    id: explanation
                    objectName: "focusQuietNote"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: page.silencing ? qsTr("Routine HyprShelld banners are hidden. Urgent alerts still appear.")
                        : qsTr("Hide routine HyprShelld banners during focus intervals. Breaks, pauses and urgent alerts are unaffected.")
                    color: page.silencing ? ShellTheme.appAccent("Clock") : ShellTheme.onSurfaceMuted
                }

                ShellButton {
                    objectName: "focusStart"
                    Layout.fillWidth: true
                    visible: !page.ongoing
                    enabled: page.editable
                    highlighted: true
                    text: page.finished ? qsTr("Start another session") : qsTr("Start focus")
                    onClicked: page.start()
                }
            }
        }
    }

    ShellAppDialog {
        id: confirmStop
        objectName: "focusConfirmStop"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(360, page.width)
        modal: true
        title: qsTr("Stop this session and discard its progress?")
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: {
            close();
            if (page.ongoing && page.editable)
                page.clock.request({action: "focusStop"});
        }
    }
}
