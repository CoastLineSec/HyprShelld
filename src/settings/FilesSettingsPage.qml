pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import HyprShelld.UI

Page {
    id: root
    required property var preferences
    required property var pins
    signal backRequested()
    signal credentialsRequested()
    readonly property var values: preferences?.values ?? ({})
    implicitWidth: 700
    implicitHeight: 570
    objectName: "filesSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    function save(key, value) {
        const patch = {};
        patch[key] = value;
        preferences.apply(patch);
    }

    component Section: Pane {
        id: section
        required property string title
        default property alias rows: fields.data
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: SettingsMetrics.sectionPadding
        background: SettingsSectionBackground {}
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: section.title
                font.pixelSize: SettingsMetrics.headingSize
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            ColumnLayout {
                id: fields
                Layout.fillWidth: true
                spacing: ControlMetrics.fluid ? 10 : 5
            }
        }
    }
    component Note: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
    component Toggle: SettingsToggleRow {
        required property string key
        Layout.fillWidth: true
        controlObjectName: "file-" + key
        checked: !!root.values[key]
        onValueModified: value => root.save(key, value)
    }
    component Choice: SettingsRow {
        id: row
        required property string key
        required property var options
        required property var labels
        Layout.fillWidth: true
        ShellChoice {
            objectName: "file-" + row.key
            Layout.preferredWidth: Math.min(220, row.width * 0.55)
            Accessible.name: row.title
            model: row.labels
            currentIndex: Math.max(0, row.options.indexOf(root.values[row.key]))
            onActivated: index => {
                const value = row.options[index];
                if (row.key === "startup" && value === "folder")
                    folderPicker.open();
                else if (value !== undefined)
                    root.save(row.key, value);
                currentIndex = Qt.binding(() => Math.max(0, row.options.indexOf(root.values[row.key])));
            }
        }
    }
    component Limit: SettingsRow {
        id: limit
        required property string key
        required property int maximum
        Layout.fillWidth: true
        ShellSpinBox {
            objectName: "file-" + limit.key
            Accessible.name: limit.title
            from: 1
            to: limit.maximum
            editable: true
            value: root.values[limit.key] ?? limit.maximum
            onValueModified: {
                root.save(limit.key, value);
                value = Qt.binding(() => root.values[limit.key] ?? limit.maximum);
            }
        }
    }
    Dialogs.FolderDialog {
        id: folderPicker
        title: qsTr("Choose a local startup folder")
        onAccepted: root.preferences.chooseFolder(selectedFolder)
    }

    header: Pane {
        padding: 12
        background: Rectangle { color: ShellTheme.canvas }
        contentItem: ColumnLayout {
            RowLayout {
                ShellButton {
                    objectName: "filesBack"
                    text: qsTr("‹ Applications")
                    flat: true
                    onClicked: root.backRequested()
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Files")
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    color: ShellTheme.onSurface
                    Accessible.role: Accessible.Heading
                }
                ShellButton {
                    objectName: "filesReset"
                    text: qsTr("Reset…")
                    enabled: !!root.preferences
                    onClicked: confirm.ask("", "")
                }
            }
            Note {
                visible: !!text
                text: root.preferences?.error || root.pins?.error || ""
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
        }
    }

    SettingsScrollView {
        id: scroll
        objectName: "filesSettingsScroll"
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: Math.max(0, Math.min(scroll.availableWidth, 950) - 2 * SettingsMetrics.pageInset)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap
            enabled: !!root.preferences
            Section {
                title: qsTr("Startup and split views")
                Choice {
                    key: "startup"
                    title: qsTr("Open Files to")
                    options: ["home", "folder", "restore"]
                    labels: [qsTr("Home"), qsTr("Choose a folder…"), qsTr("Previous local tabs")]
                }
                SettingsRow {
                    visible: root.values.startup === "folder"
                    Layout.fillWidth: true
                    title: qsTr("Startup folder")
                    description: root.values.startupFolder || ""
                    ShellButton { text: qsTr("Change…"); onClicked: folderPicker.open() }
                }
                Note {
                    visible: root.values.startup === "restore"
                    text: qsTr("Save local tabs from the last window. Hidden paths, links, extra mounts and network locations are skipped. Switching away clears the saved tabs.")
                }
                Toggle {
                    key: "split"
                    title: qsTr("Open in Split View")
                    description: qsTr("Start new tabs with two panes. Press F3 to toggle the current tab.")
                }
                Choice {
                    key: "splitOrientation"
                    title: qsTr("Pane layout")
                    description: qsTr("The layout adapts when space is limited.")
                    options: ["auto", "horizontal", "vertical"]
                    labels: [qsTr("Automatic"), qsTr("Side by side"), qsTr("Top and bottom")]
                }
                Note { text: qsTr("Ctrl+F3 switches panes. Shift+F5 copies the selection to the other pane. Shift+F6 moves it.") }
            }
            Section {
                title: qsTr("Folder views")
                Choice {
                    key: "view"
                    title: qsTr("Default view")
                    options: ["list", "grid", "columns", "gallery"]
                    labels: [qsTr("List"), qsTr("Grid"), qsTr("Columns"), qsTr("Gallery")]
                }
                Choice {
                    key: "zoom"
                    title: qsTr("Zoom")
                    options: [75, 100, 125, 150, 175, 200]
                    labels: options.map(n => qsTr("%1%").arg(n))
                }
                Choice {
                    key: "sort"
                    title: qsTr("Sort by")
                    options: ["name", "size", "modified"]
                    labels: [qsTr("Name"), qsTr("Size"), qsTr("Modified")]
                }
                Toggle { key: "descending"; title: qsTr("Descending order") }
                Toggle { key: "foldersFirst"; title: qsTr("Folders first") }
                Toggle { key: "singleClick"; title: qsTr("Open with a single click") }
                Toggle {
                    key: "remember"
                    title: qsTr("Remember individual folder views")
                    description: qsTr("Save layout, zoom, sorting and columns for up to 256 local folders. Hidden folders and extra mounts use temporary views.")
                }
                ShellButton {
                    objectName: "clearFolderViews"
                    visible: root.preferences?.folderCount > 0
                    text: qsTr("Clear saved folder views (%1)…").arg(root.preferences?.folderCount ?? 0)
                    onClicked: confirm.ask("folders", "")
                }
            }
            Section {
                title: qsTr("List columns")
                Note { text: qsTr("Name always appears. Other columns fit the available width.") }
                Toggle { key: "modified"; title: qsTr("Modified") }
                Toggle { key: "size"; title: qsTr("Size") }
                Toggle { key: "type"; title: qsTr("Type") }
                Toggle { key: "owner"; title: qsTr("Owner") }
                Toggle { key: "permissions"; title: qsTr("Permissions") }
            }
            Section {
                title: qsTr("Filtering and search")
                Note { text: qsTr("Press / to filter this folder and Esc to clear it. Ctrl+F searches subfolders with these starting filters.") }
                Choice {
                    key: "searchType"
                    title: qsTr("File type")
                    options: ["any", "folder", "image", "video", "audio", "document", "archive"]
                    labels: [qsTr("Any type"), qsTr("Folders"), qsTr("Images"), qsTr("Videos"), qsTr("Audio"), qsTr("Documents"), qsTr("Archives")]
                }
                Choice {
                    key: "searchDate"
                    title: qsTr("Modified")
                    options: ["any", "today", "week", "month", "year"]
                    labels: [qsTr("Any time"), qsTr("Today"), qsTr("Last 7 days"), qsTr("Last 30 days"), qsTr("Last 365 days")]
                }
            }
            Section {
                title: qsTr("Automatic previews")
                Choice {
                    key: "thumbnails"
                    title: qsTr("Show thumbnails")
                    options: [true, false]
                    labels: [qsTr("Local files only"), qsTr("Never")]
                }
                Toggle { key: "images"; title: qsTr("Images"); enabled: !!root.values.thumbnails }
                Limit { key: "imageLimit"; maximum: 96; title: qsTr("Image limit (MiB)"); enabled: !!root.values.thumbnails && !!root.values.images }
                Toggle { key: "videos"; title: qsTr("Video frames"); enabled: !!root.values.thumbnails }
                Limit { key: "videoLimit"; maximum: 65536; title: qsTr("Video limit (MiB)"); enabled: !!root.values.thumbnails && !!root.values.videos }
                Note { text: qsTr("Space still opens a local quick preview within the built-in safety limits.") }
            }
            Section {
                title: qsTr("Privacy · Secret Folder")
                Toggle { key: "secretEnabled"; title: qsTr("Enable Secret Folder") }
                Note {
                    text: qsTr("Keep sensitive documents in a password-protected LUKS2 container. Turning this off locks the folder and keeps its contents.")
                }
                Toggle {
                    key: "secretSidebar"
                    title: qsTr("Show shortcut when locked")
                    visible: !!root.values.secretEnabled
                }
                Limit {
                    key: "secretIdle"
                    maximum: 120
                    title: qsTr("Lock after inactivity (minutes)")
                    visible: !!root.values.secretEnabled
                }
                ShellButton {
                    objectName: "manageSecretFolder"
                    visible: !!root.values.secretEnabled
                    text: qsTr("Set up or open Secret Folder…")
                    onClicked: root.preferences.openSecretFolder()
                }
            }
            Section {
                title: qsTr("Pinned shares")
                Note { text: qsTr("Pin a share in Files → Network. Opening Files leaves shares disconnected. Removing a shortcut keeps its saved password.") }
                ShellButton {
                    objectName: "filesShareCredentials"
                    text: qsTr("Saved share logins…")
                    Accessible.description: qsTr("Manage sign-ins for network shares in Privacy & security.")
                    onClicked: root.credentialsRequested()
                }
                Repeater {
                    model: root.pins?.items ?? []
                    delegate: ColumnLayout {
                        id: pin
                        required property var modelData
                        Layout.fillWidth: true
                        Note { text: pin.modelData.address }
                        ShellTextField {
                            id: label
                            objectName: "pinLabel-" + pin.modelData.address
                            Layout.fillWidth: true
                            text: pin.modelData.label
                            maximumLength: 160
                            Accessible.name: qsTr("Shortcut name")
                            onAccepted: if (saveName.enabled) saveName.click()
                        }
                        RowLayout {
                            ShellButton {
                                id: saveName
                                objectName: "pinSave-" + pin.modelData.address
                                text: qsTr("Rename")
                                enabled: label.text.trim().length > 0 && label.text !== pin.modelData.label
                                onClicked: root.pins.rename(pin.modelData.address, label.text)
                            }
                            ShellButton {
                                objectName: "pinRemove-" + pin.modelData.address
                                text: qsTr("Remove…")
                                onClicked: confirm.ask("pin", pin.modelData.address)
                            }
                        }
                    }
                }
            }
            Item { Layout.preferredHeight: SettingsMetrics.pageInset }
        }
    }
    Dialog {
        id: confirm
        objectName: "filesConfirm"
        property string action
        property string address
        function ask(operation, target) {
            action = operation;
            address = target;
            open();
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, root.width - 24)
        implicitHeight: Math.max(182, implicitContentHeight + topPadding + bottomPadding + implicitFooterHeight + 48 + 2 * spacing)
        modal: true
        title: action === "pin" ? qsTr("Remove shortcut?") : action === "folders" ? qsTr("Clear saved views?") : qsTr("Reset Files settings?")
        background: SettingsSectionBackground {}
        contentItem: Note {
            elide: Text.ElideMiddle
            maximumLineCount: 6
            text: confirm.action === "pin" ? qsTr("Remove %1 from the sidebar? The connection and password will stay unchanged.").arg(confirm.address)
                : confirm.action === "folders" ? qsTr("All saved folder views will be cleared.")
                : qsTr("Restore startup, view and search defaults and remove the saved tab list. Folder overrides and pinned shares will be kept.")
        }
        footer: DialogButtonBox {
            ShellButton { text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            ShellButton { text: confirm.action === "pin" ? qsTr("Remove") : confirm.action === "folders" ? qsTr("Clear") : qsTr("Reset"); DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
        }
        onAccepted: {
            if (action === "pin")
                root.pins.remove(address);
            else if (action === "folders")
                root.preferences.clearFolders();
            else
                root.preferences.reset();
        }
    }
}
