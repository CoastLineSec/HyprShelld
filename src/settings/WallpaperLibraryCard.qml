pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var editor
    readonly property var library: editor.library
    readonly property bool folderSelected: editor.libraryFolderSelected
    readonly property int columns: Math.max(1, Math.min(4, Math.floor((availableWidth + 12) / 172)))
    objectName: "wallpaperLibraryCard"
    padding: 19
    background: Rectangle {
        radius: 16
        color: ShellTheme.card
        border.color: ShellTheme.outline
    }
    contentItem: ColumnLayout {
        spacing: 12
        Label {
            text: qsTr("Wallpaper folders")
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
        Label {
            Layout.fillWidth: true
            text: root.editor.selectedRotating ? qsTr("Browse your collection here. Choose the rotation folder in the card above; switch to Single image to select an individual wallpaper.") : qsTr("Browse a folder, then choose an image for your draft. Nothing changes on your desktop until you save.")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        ShellComboBox {
            id: folderSelector
            objectName: "wallpaperFolderSelector"
            Layout.fillWidth: true
            visible: root.editor.draft.folders.length > 0
            implicitHeight: 44
            model: root.editor.draft.folders
            currentIndex: root.editor.draft.folders.indexOf(root.editor.selectedLibraryFolder)
            enabled: root.editor.controlsEnabled
            Accessible.name: qsTr("Wallpaper folder")
            contentItem: Label {
                text: folderSelector.displayText
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                verticalAlignment: Text.AlignVCenter
                color: folderSelector.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                leftPadding: root.editor.layoutDirection === Qt.RightToLeft ? 30 : 10
                rightPadding: root.editor.layoutDirection === Qt.RightToLeft ? 10 : 30
            }
            delegate: ShellItemDelegate {
                id: folderItem
                required property string modelData
                required property int index
                width: ListView.view.width
                selectedOption: index === folderSelector.currentIndex
                implicitHeight: 44
                text: modelData
                highlighted: folderSelector.highlightedIndex === index
                contentItem: Label {
                    text: folderItem.text
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                    color: ShellTheme.onSurface
                }
            }
            onActivated: index => root.editor.selectLibraryFolder(root.editor.draft.folders[index])
        }
        Label {
            objectName: "wallpaperLibraryFolderPath"
            Layout.fillWidth: true
            visible: root.folderSelected
            text: root.editor.selectedLibraryFolder
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            ShellButton {
                objectName: "wallpaperAddFolderButton"
                text: qsTr("Add folder…")
                implicitHeight: 44
                enabled: root.editor.controlsEnabled && root.editor.draft.folders.length < 16
                onClicked: root.editor.chooseFolder()
            }
            ShellButton {
                objectName: "wallpaperRemoveFolderButton"
                text: qsTr("Remove folder")
                implicitHeight: 44
                enabled: root.editor.controlsEnabled && root.folderSelected
                onClicked: root.editor.removeLibraryFolder()
            }
            ShellButton {
                objectName: "wallpaperRefreshFolderButton"
                text: qsTr("Refresh")
                implicitHeight: 44
                enabled: root.editor.controlsEnabled && root.folderSelected && root.library.active
                onClicked: root.library.refresh()
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Up to 16 folders. Only the selected folder is read: PNG and JPEG files, without hidden files, links, or subfolders. Removing a folder only removes it from this list.")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 11
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.folderSelected
            spacing: 8
            Label {
                objectName: "wallpaperLibraryTargetLabel"
                Layout.fillWidth: true
                text: root.editor.selectedRotating ? qsTr("Browsing only · folder rotation chooses images automatically") : !root.editor.assignmentEditable && root.editor.selectedMonitor.length > 0 && !root.editor.selectedOverride ? qsTr("Enable this display's override above to choose an image.") : root.editor.selectedPaired ? root.editor.libraryTarget === "lightPath" ? qsTr("Choose for the light image · %1").arg(root.editor.selectedDisplay.label) : root.editor.libraryTarget === "darkPath" ? qsTr("Choose for the dark image · %1").arg(root.editor.selectedDisplay.label) : qsTr("First choose which image to replace · %1").arg(root.editor.selectedDisplay.label) : qsTr("Choose for the single image · %1").arg(root.editor.selectedDisplay.label)
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.Medium
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.editor.selectedPaired
                spacing: 8
                ShellButton {
                    objectName: "wallpaperLibraryLightTarget"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    text: qsTr("Light image")
                    checkable: true
                    autoExclusive: true
                    checked: root.editor.libraryTarget === "lightPath"
                    enabled: root.editor.assignmentEditable
                    onClicked: root.editor.chooseLibraryTarget("lightPath")
                }
                ShellButton {
                    objectName: "wallpaperLibraryDarkTarget"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    text: qsTr("Dark image")
                    checkable: true
                    autoExclusive: true
                    checked: root.editor.libraryTarget === "darkPath"
                    enabled: root.editor.assignmentEditable
                    onClicked: root.editor.chooseLibraryTarget("darkPath")
                }
            }
        }
        Frame {
            objectName: "wallpaperLibraryState"
            Layout.fillWidth: true
            visible: !root.folderSelected || !root.library.active || root.library.entries.length === 0 || root.library.errorMessage.length > 0
            padding: 18
            background: Rectangle {
                radius: 12
                color: ShellTheme.floating
                border.color: ShellTheme.outline
            }
            contentItem: ColumnLayout {
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: !root.folderSelected ? qsTr("Your wallpaper collection starts here") : !root.library.active ? qsTr("Folder browsing is paused") : root.library.errorMessage ? qsTr("This folder needs attention") : root.library.busy ? qsTr("Reading this folder…") : qsTr("No supported images in this folder")
                    wrapMode: Text.Wrap
                    color: root.library.errorMessage ? ShellTheme.warning : ShellTheme.onSurface
                    font.weight: Font.Medium
                }
                Label {
                    objectName: "wallpaperLibraryStateMessage"
                    Layout.fillWidth: true
                    text: !root.folderSelected ? qsTr("Add a local folder to browse its images here. Your files stay where they are.") : !root.library.active ? qsTr("Reconnect the settings service to browse this folder.") : root.library.errorMessage || (root.library.busy ? qsTr("Preparing a bounded list of local images.") : qsTr("Add PNG or JPEG images directly to this folder, then refresh. Subfolders are not scanned."))
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.folderSelected && root.library.notice.length > 0
            text: root.library.notice
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        Label {
            objectName: "wallpaperLibraryCount"
            Layout.fillWidth: true
            visible: root.folderSelected && root.library.totalCount > 0
            text: root.library.busy ? qsTr("Preparing thumbnails · %1 files").arg(root.library.totalCount) : qsTr("%1 files · Page %2 of %3").arg(root.library.totalCount).arg(root.library.page + 1).arg(root.library.pageCount)
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        GridLayout {
            id: grid
            objectName: "wallpaperLibraryGrid"
            Layout.fillWidth: true
            visible: root.folderSelected && root.library.active && root.library.errorMessage.length === 0
            columns: root.columns
            columnSpacing: 12
            rowSpacing: 12
            Repeater {
                id: tiles
                model: root.library.entries.length
                delegate: ShellButton {
                    id: tile
                    required property int index
                    readonly property var modelData: root.library.entries[index] || ({
                            path: "",
                            fileName: "",
                            status: "loading",
                            message: "",
                            thumbnail: ""
                        })
                    property string pressedContext: ""
                    readonly property bool selectedImage: root.editor.effectiveLibraryTarget.length > 0 && root.editor.selectedAssignment[root.editor.effectiveLibraryTarget] === modelData.path
                    objectName: "wallpaperLibraryImage" + index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 160
                    Layout.minimumWidth: 0
                    implicitHeight: 158
                    padding: 8
                    enabled: root.editor.librarySelectionEnabled && modelData.status === "ready"
                    Accessible.name: modelData.fileName
                    Accessible.description: modelData.status === "error" ? modelData.message : selectedImage ? qsTr("Selected in the current draft") : qsTr("Choose this wallpaper for the selected draft image")
                    onPressed: pressedContext = root.editor.libraryContext()
                    onClicked: root.editor.chooseLibraryImage(modelData.path, pressedContext)
                    Keys.onReturnPressed: {
                        pressedContext = root.editor.libraryContext();
                        root.editor.chooseLibraryImage(modelData.path, pressedContext);
                    }
                    Keys.onEnterPressed: {
                        pressedContext = root.editor.libraryContext();
                        root.editor.chooseLibraryImage(modelData.path, pressedContext);
                    }
                    background: Rectangle {
                        radius: ControlMetrics.fieldRadius
                        color: tile.hovered ? ShellTheme.surfaceHover : ShellTheme.floating
                        border.width: tile.selectedImage || tile.activeFocus ? 2 : 1
                        border.color: tile.selectedImage || tile.activeFocus || (ControlMetrics.precise && tile.hovered)
                            ? ShellTheme.primary : ShellTheme.outline
                    }
                    contentItem: ColumnLayout {
                        spacing: 7
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: ShellTheme.canvas
                            radius: 6
                            clip: true
                            Image {
                                objectName: "wallpaperLibraryThumbnail" + tile.index
                                anchors.fill: parent
                                source: tile.modelData.thumbnail || ""
                                sourceSize.width: 320
                                sourceSize.height: 200
                                cache: false
                                fillMode: Image.PreserveAspectFit
                                visible: tile.modelData.status === "ready"
                            }
                            Label {
                                anchors.fill: parent
                                anchors.margins: 8
                                visible: tile.modelData.status !== "ready"
                                text: tile.modelData.status === "error" ? tile.modelData.message || qsTr("Image unavailable") : qsTr("Preparing…")
                                textFormat: Text.PlainText
                                color: tile.modelData.status === "error" ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                wrapMode: Text.Wrap
                                maximumLineCount: 5
                                elide: Text.ElideRight
                                font.pixelSize: 12
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: tile.modelData.fileName
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: ShellTheme.onSurface
                            font.pixelSize: 12
                        }
                    }
                    ToolTip {
                        id: imageTip
                        visible: tile.hovered
                        text: tile.modelData.status === "error" ? tile.modelData.fileName + "\n" + tile.modelData.message : tile.modelData.fileName
                        contentItem: Label {
                            text: imageTip.text
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            color: ShellTheme.onSurface
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.folderSelected && root.library.pageCount > 1
            spacing: 8
            ShellButton {
                objectName: "wallpaperLibraryPreviousPage"
                text: qsTr("Previous page")
                Layout.fillWidth: true
                implicitHeight: 44
                enabled: root.editor.controlsEnabled && root.library.active && root.library.page > 0
                onClicked: root.library.previousPage()
            }
            ShellButton {
                objectName: "wallpaperLibraryNextPage"
                text: qsTr("Next page")
                Layout.fillWidth: true
                implicitHeight: 44
                enabled: root.editor.controlsEnabled && root.library.active && root.library.page + 1 < root.library.pageCount
                onClicked: root.library.nextPage()
            }
        }
    }
}
