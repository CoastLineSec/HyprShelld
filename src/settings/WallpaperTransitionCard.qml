pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var editor
    readonly property var preferences: editor.draft.transition
    readonly property var effectIds: ["none", "crossfade", "slide", "wipe", "zoom", "circle"]
    readonly property var directionIds: ["left", "right", "up", "down"]
    readonly property bool directional: preferences.effect === "slide" || preferences.effect === "wipe"
    objectName: "wallpaperTransitionCard"
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}
    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("Wallpaper transitions")
            color: ShellTheme.onSurface
            font.pixelSize: 17
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("One transition style for every display, including manual changes and light/dark appearance changes. Hyprpaper continues to render the settled wallpaper.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        WallpaperTransitionPreview {
            id: preview
            Layout.alignment: Qt.AlignHCenter
            readonly property real ratio: usesPair
                ? root.editor.selectedDisplay.width / root.editor.selectedDisplay.height : 16 / 9
            Layout.preferredWidth: Math.min(root.availableWidth, (root.editor.width < 560 ? 150 : 190) * ratio)
            Layout.preferredHeight: Layout.preferredWidth / ratio
            lightSource: root.editor.selectedPaired ? root.editor.previewSource(root.editor.selectedAssignment.lightPath) : ""
            darkSource: root.editor.selectedPaired ? root.editor.previewSource(root.editor.selectedAssignment.darkPath) : ""
            fit: root.editor.selectedAssignment.fit
            effect: root.preferences.effect
            direction: root.preferences.direction
            durationMs: root.preferences.durationMs
            motionEnabled: root.editor.animationsEnabled
            active: root.editor.active && root.visible
        }
        Label {
            Layout.fillWidth: true
            text: preview.errorMessage || preview.description + (!root.editor.animationsEnabled ? " " + qsTr("Animations are disabled in Appearance. Images change immediately.") : !preview.presentation.effectSupported ? " " + qsTr("This graphics renderer cannot preview Soft wipe or Circle reveal. The preview switches immediately.") : "")
            color: preview.errorMessage.length > 0 ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
        ShellButton {
            objectName: "wallpaperTransitionPlayButton"
            text: preview.playing ? qsTr("Stop preview") : qsTr("Play preview")
            implicitHeight: 44
            enabled: root.editor.active && (preview.playing || preview.ready)
            onClicked: preview.playing ? preview.stop() : preview.play()
        }
        SettingsSelectRow {
            Layout.fillWidth: true
            title: qsTr("Effect")
            description: qsTr("None switches immediately. Other effects use a calm ease-in and ease-out.")
            model: [qsTr("None"), qsTr("Crossfade"), qsTr("Slide"), qsTr("Soft wipe"), qsTr("Zoom fade"), qsTr("Circle reveal")]
            currentIndex: root.effectIds.indexOf(root.preferences.effect)
            controlWidth: root.editor.width < 560 ? 148 : 175
            controlObjectName: "wallpaperTransitionEffectSelector"
            enabled: root.editor.controlsEnabled
            onValueModified: index => root.editor.setTransition("effect", root.effectIds[index])
        }
        SettingsSpinBoxRow {
            Layout.fillWidth: true
            title: qsTr("Duration")
            description: qsTr("100–2000 milliseconds. Retained but unused when None is selected.")
            from: 100
            to: 2000
            stepSize: 50
            editable: true
            value: root.preferences.durationMs
            enabled: root.editor.controlsEnabled && root.preferences.effect !== "none"
            controlObjectName: "wallpaperTransitionDurationSpinBox"
            onValueModified: value => root.editor.setTransition("durationMs", value)
        }
        SettingsSelectRow {
            Layout.fillWidth: true
            visible: root.directional
            title: qsTr("Direction")
            description: qsTr("The direction in which the image moves or is revealed.")
            model: [qsTr("Left"), qsTr("Right"), qsTr("Up"), qsTr("Down")]
            currentIndex: root.directionIds.indexOf(root.preferences.direction)
            controlWidth: root.editor.width < 560 ? 148 : 175
            enabled: root.editor.controlsEnabled
            controlObjectName: "wallpaperTransitionDirectionSelector"
            onValueModified: index => root.editor.setTransition("direction", root.directionIds[index])
        }
        Label {
            objectName: "wallpaperTransitionRuntimeMessage"
            Layout.fillWidth: true
            text: root.editor.runtime.available && root.editor.runtime.transitionMessage ? root.editor.runtime.transitionMessage : qsTr("If a transition cannot be prepared, the wallpaper still changes without animation. Transitions require the running shell and its managed wallpaper layer rules.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        ShellButton {
            objectName: "wallpaperTransitionResetButton"
            text: qsTr("Reset transitions")
            implicitHeight: 44
            enabled: root.editor.controlsEnabled && !root.editor.sameTransition(root.preferences, root.editor.transitionDefaults())
            onClicked: root.editor.resetTransition()
        }
    }
}
