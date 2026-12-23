pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var clock
    readonly property var saved: clock.state.sound ?? ({})
    readonly property bool editable: clock.available && !clock.busy
    readonly property var choices: ["chime", "pulse", "custom", "silent"]
    property url selection
    readonly property bool custom: tone.currentIndex === 2
    readonly property bool audible: tone.currentIndex !== 3
    readonly property bool changed: choices[tone.currentIndex] !== saved.tone
        || Math.round(volume.value) !== saved.volume || ramp.checked !== saved.ramp
        || (custom && selection.toString().length > 0)

    objectName: "alarmSound"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 16)
    modal: true
    focus: true
    title: qsTr("Alarm sound")
    onAboutToShow: load()
    onAboutToHide: {
        if (saved.previewing)
            clock.request({action: "soundStop"});
    }

    function load() {
        selection = "";
        tone.currentIndex = Math.max(0, choices.indexOf(saved.tone));
        volume.value = saved.volume ?? 70;
        ramp.checked = saved.ramp ?? true;
    }

    Dialogs.FileDialog {
        id: file
        title: qsTr("Choose an alarm sound")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [qsTr("WAV audio (*.wav *.WAV)")]
        onAccepted: dialog.selection = selectedFile
    }

    contentItem: ShellScrollView {
        id: scroll
        contentWidth: availableWidth
        implicitHeight: form.implicitHeight
        clip: true
        revealFocus: true

        ColumnLayout {
            id: form
            width: scroll.availableWidth
            spacing: 10
            ShellComboBox {
                id: tone
                objectName: "alarmTone"
                Layout.fillWidth: true
                model: [qsTr("Chime"), qsTr("Pulse"), qsTr("Custom WAV"), qsTr("Silent")]
                Accessible.name: qsTr("Alarm sound")
            }
            ShellButton {
                visible: dialog.custom
                Layout.fillWidth: true
                text: qsTr("Choose file…")
                onClicked: file.open()
            }
            Label {
                visible: dialog.custom
                Layout.fillWidth: true
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                text: (dialog.selection.toString().split("/").pop() || dialog.saved.filename || qsTr("Select a sound"))
                    + "\n" + qsTr("Clock saves a private copy. Use 16-bit PCM WAV, up to 2 MiB and 15 seconds.")
                color: ShellTheme.onSurfaceMuted
            }
            RowLayout {
                visible: dialog.audible
                Layout.fillWidth: true
                Label {
                    text: qsTr("Volume")
                    color: ShellTheme.onSurface
                }
                ShellSlider {
                    id: volume
                    objectName: "alarmVolume"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    from: 0
                    to: 100
                    stepSize: 1
                    Accessible.name: qsTr("Alarm volume")
                }
                Label {
                    text: qsTr("%1%").arg(Math.round(volume.value))
                    color: ShellTheme.onSurface
                }
            }
            ShellSwitch {
                id: ramp
                visible: dialog.audible
                Layout.fillWidth: true
                text: qsTr("Fade in over 30 seconds")
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: dialog.clock.error || qsTr("Applies to all alarms. Your system volume stays unchanged.")
                color: dialog.clock.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            }
            RowLayout {
                Layout.fillWidth: true
                ShellButton {
                    objectName: "alarmPreview"
                    enabled: dialog.editable && (dialog.saved.previewing
                        || (!dialog.changed && dialog.audible && volume.value > 0))
                    text: dialog.saved.previewing ? qsTr("Stop") : qsTr("Preview")
                    onClicked: dialog.clock.request({action: dialog.saved.previewing ? "soundStop" : "soundPreview"})
                }
                Item { Layout.fillWidth: true }
                ShellButton {
                    text: qsTr("Close")
                    onClicked: dialog.close()
                }
                ShellButton {
                    objectName: "alarmApply"
                    highlighted: true
                    enabled: dialog.editable && dialog.changed && (!dialog.custom
                        || dialog.selection.toString().length > 0 || !!dialog.saved.filename)
                    text: qsTr("Apply")
                    onClicked: {
                        dialog.clock.request({action: "soundSave", tone: dialog.choices[tone.currentIndex],
                            volume: Math.round(volume.value), ramp: ramp.checked,
                            path: dialog.custom ? dialog.selection.toString() : ""});
                    }
                }
            }
        }
    }

    readonly property bool saving: clock.busy
    onSavingChanged: {
        if (visible && editable && !clock.error)
            selection = "";
    }
}
