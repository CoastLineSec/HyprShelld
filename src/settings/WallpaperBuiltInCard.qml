pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var editor

    objectName: "wallpaperBuiltInCard"
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}
    contentItem: ColumnLayout {
        spacing: Math.min(14, SettingsMetrics.rowGap)
        Label {
            Layout.fillWidth: true
            text: qsTr("Quiet Peaks · built in")
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("HyprShelld's mountain views, from day to night. Both images follow your shared Appearance mode and schedule.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        GridLayout {
            objectName: "wallpaperBuiltInGrid"
            Layout.fillWidth: true
            columns: root.width >= 520 ? 2 : 1
            columnSpacing: 12
            rowSpacing: 12
            Repeater {
                model: ["light", "dark"]
                delegate: ColumnLayout {
                    id: variant
                    required property string modelData
                    readonly property string path: modelData === "light" ? root.editor.builtInLightPath : root.editor.builtInDarkPath
                    readonly property var record: root.editor.previewRecords[path]
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: variant.modelData === "light" ? qsTr("Day · light appearance") : qsTr("Night · dark appearance")
                        color: ShellTheme.onSurface
                        font.weight: Font.Medium
                        wrapMode: Text.Wrap
                    }
                    WallpaperPreview {
                        objectName: variant.modelData === "light" ? "wallpaperBuiltInLightPreview" : "wallpaperBuiltInDarkPreview"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 165
                        imageSource: root.editor.previewSource(variant.path)
                        imageSize: root.editor.previewSize(variant.path)
                        fit: root.editor.selectedAssignment.fit
                        displayWidth: root.editor.selectedDisplay.width
                        displayHeight: root.editor.selectedDisplay.height
                        displayName: variant.modelData === "light" ? qsTr("Quiet Peaks day") : qsTr("Quiet Peaks night")
                        checking: root.editor.validationPurpose === "preview" && !variant.record && variant.path.length > 0
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !!variant.record && variant.record.error.length > 0
                        text: variant.record ? variant.record.error : ""
                        color: ShellTheme.warning
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                    }
                }
            }
        }
        ShellButton {
            objectName: "wallpaperUseBuiltInPairButton"
            Layout.fillWidth: true
            text: qsTr("Use day/night pair")
            implicitHeight: 44
            enabled: root.editor.builtInPairEnabled
            onClicked: root.editor.useBuiltInPair()
        }
        Label {
            objectName: "wallpaperBuiltInExplanation"
            Layout.fillWidth: true
            text: !root.editor.builtInPairAvailable ? qsTr("The bundled images are unavailable. Reinstall the HyprShelld package, then reopen Settings.") : !root.editor.appearanceSupported ? qsTr("Reconnect or update the settings service to use the day/night pair.") : root.editor.selectedMonitor.length > 0 && !root.editor.selectedOverride ? qsTr("This display inherits the default. Enable its wallpaper override above to choose a different pair.") : qsTr("Sets the pair for %1 in this draft. Save to keep it; wallpaper management and image fit stay unchanged.").arg(root.editor.selectedDisplay.label)
            color: !root.editor.builtInPairAvailable ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            font.pixelSize: 12
        }
    }
}
