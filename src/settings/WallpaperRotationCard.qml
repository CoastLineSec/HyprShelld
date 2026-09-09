pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var editor
    readonly property var rotationPreferences: editor.selectedAssignment.rotation || editor.rotationDefaults()
    readonly property var folderChoices: [""].concat(editor.draft.folders).concat(rotationPreferences.folder.length > 0 && !editor.draft.folders.includes(rotationPreferences.folder) ? [rotationPreferences.folder] : [])
    readonly property var runtime: editor.selectedRotation
    readonly property string runtimeState: runtime ? runtime.status : "inactive"

    objectName: "wallpaperRotationCard"
    padding: 19
    background: Rectangle {
        radius: 16
        color: ShellTheme.card
        border.color: ShellTheme.outline
    }
    contentItem: ColumnLayout {
        spacing: 14
        Label {
            Layout.fillWidth: true
            text: qsTr("Folder rotation")
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Rotate PNG and JPEG images in filename order, wrapping at the end. Files stay in the chosen folder; hidden files, links, and subfolders are not included.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        ComboBox {
            id: folder
            objectName: "wallpaperRotationFolderSelector"
            Layout.fillWidth: true
            implicitHeight: 44
            model: root.folderChoices
            currentIndex: root.folderChoices.indexOf(root.rotationPreferences.folder)
            displayText: root.rotationPreferences.folder || qsTr("Choose a folder")
            enabled: root.editor.assignmentEditable && root.editor.rotationSupported
            Accessible.name: qsTr("Rotation folder")
            contentItem: Label {
                text: folder.displayText
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                verticalAlignment: Text.AlignVCenter
                color: folder.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                leftPadding: root.editor.layoutDirection === Qt.RightToLeft ? 30 : 10
                rightPadding: root.editor.layoutDirection === Qt.RightToLeft ? 10 : 30
            }
            delegate: ItemDelegate {
                id: choice
                required property string modelData
                required property int index
                width: folder.width
                implicitHeight: 44
                highlighted: folder.highlightedIndex === index
                contentItem: Label {
                    text: choice.modelData || qsTr("Choose a folder")
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                    color: ShellTheme.onSurface
                }
            }
            onActivated: index => root.editor.setRotation("folder", root.folderChoices[index])
        }
        Button {
            objectName: "wallpaperRotationChooseFolderButton"
            Layout.fillWidth: true
            implicitHeight: 44
            text: qsTr("Choose another folder…")
            enabled: root.editor.assignmentEditable && root.editor.rotationSupported && root.editor.draft.folders.length < 16
            onClicked: root.editor.chooseFolder(true)
        }
        SettingsSelectRow {
            Layout.fillWidth: true
            title: qsTr("Change wallpaper")
            description: qsTr("Uses this computer's local time. After sleep, missed changes are combined into one.")
            model: [qsTr("At an interval"), qsTr("Daily")]
            controlWidth: root.editor.width < 560 ? 148 : 190
            currentIndex: root.rotationPreferences.schedule === "daily" ? 1 : 0
            enabled: root.editor.assignmentEditable && root.editor.rotationSupported
            controlObjectName: "wallpaperRotationScheduleSelector"
            onValueModified: index => root.editor.setRotation("schedule", index === 1 ? "daily" : "interval")
        }
        SettingsSpinBoxRow {
            Layout.fillWidth: true
            visible: root.rotationPreferences.schedule === "interval"
            title: qsTr("Interval in minutes")
            description: qsTr("From 1 minute to 24 hours.")
            from: 1
            to: 1440
            value: root.rotationPreferences.intervalMinutes
            editable: true
            enabled: root.editor.assignmentEditable && root.editor.rotationSupported
            controlObjectName: "wallpaperRotationInterval"
            onValueModified: value => root.editor.setRotation("intervalMinutes", value)
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.rotationPreferences.schedule === "daily"
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: qsTr("Daily time · 24-hour local time")
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
            TextField {
                objectName: "wallpaperRotationDailyTime"
                Layout.preferredWidth: 96
                implicitHeight: 44
                text: root.rotationPreferences.dailyTime
                placeholderText: "09:00"
                maximumLength: 5
                inputMethodHints: Qt.ImhTime
                enabled: root.editor.assignmentEditable && root.editor.rotationSupported
                Accessible.name: qsTr("Daily wallpaper rotation time, HH:MM")
                onTextEdited: root.editor.setRotation("dailyTime", text)
            }
        }
        SettingsToggleRow {
            Layout.fillWidth: true
            title: qsTr("Pause automatic changes")
            description: qsTr("Saved with this assignment. Previous and Next remain available while paused.")
            checked: root.rotationPreferences.paused
            enabled: root.editor.assignmentEditable && root.editor.rotationSupported
            controlObjectName: "wallpaperRotationPausedSwitch"
            onValueModified: value => root.editor.setRotation("paused", value)
        }
        Label {
            objectName: "wallpaperRotationStatus"
            Layout.fillWidth: true
            text: !root.editor.rotationSupported ? qsTr("Update or reconnect the settings service to configure rotation.") : root.editor.draftDirty ? qsTr("Unsaved rotation draft · Save to use these choices.") : !root.editor.draft.enabled ? qsTr("Wallpaper management is off. Your rotation choices are saved but inactive.") : !root.editor.runtime.available ? qsTr("The shell is stopped. Rotation resumes when the shell is running and management is on.") : root.runtime && root.runtime.message ? root.runtime.message : root.runtimeState === "paused" ? qsTr("Automatic rotation is paused.") : root.runtimeState === "loading" ? qsTr("Checking the rotation folder…") : root.runtimeState === "ready" ? qsTr("Folder rotation is ready.") : qsTr("Waiting for the saved rotation assignment.")
            color: ["failed", "empty"].includes(root.runtimeState) ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        Label {
            objectName: "wallpaperRotationNextChange"
            Layout.fillWidth: true
            visible: !root.editor.draftDirty && !!root.runtime && (root.runtime.nextChange || "").length > 0
            text: root.runtime && root.runtime.nextChange ? qsTr("Next automatic change: %1").arg(new Date(root.runtime.nextChange).toLocaleString(Qt.locale(), Locale.ShortFormat)) : ""
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Button {
                objectName: "wallpaperRotationPreviousButton"
                text: qsTr("Previous")
                implicitHeight: 44
                enabled: root.editor.rotationActionsEnabled
                onClicked: root.editor.stepRotation(-1)
            }
            Button {
                objectName: "wallpaperRotationNextButton"
                text: qsTr("Next")
                implicitHeight: 44
                enabled: root.editor.rotationActionsEnabled
                onClicked: root.editor.stepRotation(1)
            }
            Button {
                objectName: "wallpaperRotationPauseButton"
                text: root.rotationPreferences.paused ? qsTr("Resume") : qsTr("Pause")
                implicitHeight: 44
                enabled: root.editor.rotationPauseEnabled
                onClicked: root.editor.pauseRotation()
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Save or discard edits before using these actions. Previous/Next changes the running wallpaper immediately; Pause/Resume saves only the pause choice. It does not enable wallpaper management.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
    }
}
