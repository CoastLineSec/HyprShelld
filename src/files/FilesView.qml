pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root
    required property var files
    required property var opener
    required property var actions
    required property var transfers
    required property var recovery
    required property var library
    required property var details
    property bool activePane: true
    property bool externalActions: false
    function newFolder() { dialogs.edit(-1); }
    function search() { collection.show(0); }
    function more(button) { menu.present(button, button.width - menu.width, button.height + 4); }
    property var preferences: null
    property var secretFolder: null
    signal showSecretFolder()
    readonly property bool secretVisible: !!secretFolder && (!!preferences?.values.secretEnabled || secretFolder.active)
    readonly property string secretLabel: secretFolder?.state === "pending" ? qsTr("Secret Folder · Lock pending")
        : secretFolder?.state === "open" ? qsTr("Secret Folder · Unlocked")
        : secretFolder?.state === "locked" ? qsTr("Unlock Secret Folder…") : qsTr("Secret Folder…")
    property var pins: null
    property var opposite: null
    property bool canReopenTab: false
    signal reopenTab()
    signal switchPane()
    readonly property string otherFolder: opposite?.path?.split("/").pop() || "/"
    readonly property bool canTransfer: canEdit && operations.selected && !!opposite?.valid && !opposite.busy
        && !!files.folderIdentity && !!opposite.folderIdentity && opposite.folderIdentity !== files.folderIdentity
    function sendAcross(operation) {
        if (!canTransfer)
            return;
        const destination = opposite.destination(-1);
        if (destination.path)
            operations.submit(operation, operations.currentSources(), destination);
    }

    property var transientOptions: ({})
    readonly property var options: preferences ? files.viewOptions : transientOptions
    function modify(changes) {
        if (preferences)
            files.modifyView(changes);
        else
            transientOptions = Object.assign({}, transientOptions, changes);
    }
    function zoomTo(percent) {
        modify({zoom: Math.max(75, Math.min(200, percent))});
    }
    readonly property int zoom: options.zoom ?? 100
    property bool filtering: false
    function startFilter() {
        filtering = true;
        filterField.forceActiveFocus();
        filterField.selectAll();
    }
    function stopFilter() {
        filtering = false;
        files.filter = "";
        browser.focusView();
    }
    signal activated()
    signal openTab(string path)
    signal openWindow(string path)
    signal split()
    signal closeTab()
    property var request: null
    function focusView() { browser.focusView(); }
    function reveal(path, names, properties) {
        if (filtering) stopFilter();
        request = {path, names: Array.from(names), properties};
        if (Array.from(names).some(name => name.startsWith(".")))
            files.showHidden = true;
        files.navigate(path);
    }
    function requestedPath() {
        return selection?.isFolder ? files.destination(browser.row).path : files.path;
    }
    TapHandler {
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onPressedChanged: if (pressed) root.activated()
    }
    onActiveFocusChanged: if (activeFocus && visible) activated()
    readonly property bool editing: driveDialog.locked || storageDialog.editing || archive.busy || dialogs.editing || operations.editing || recoveryDialogs.editing
    readonly property bool compact: width < 760
    readonly property bool narrow: width < 560
    readonly property int rail: ControlMetrics.precise ? 182 : 199
    readonly property bool grid: options.view === "grid"
    property bool enteringPath: false
    readonly property bool ready: enabled && !files.mutating && !opener.busy && !recovery.busy
    readonly property bool canEdit: ready && files.valid && !files.busy
    readonly property bool shortcuts: activePane && visible && !browser.previewOpen && !collection.visible && !archive.visible && !storageDialog.active && !driveDialog.visible && ready && !operations.active && !dialogs.active && !recoveryDialogs.active
        && !enteringPath && !filterField.activeFocus && !drawer.visible && !menu.visible && !viewOptions.visible
    readonly property string issue: details.error || recovery.error || operations.error || opener.error || files.error || storageDialog.warning || preferences?.error || pins?.error || ""
    readonly property var selection: browser.selected
    readonly property color accent: ShellTheme.appAccent("Files")
    readonly property color chrome: ShellTheme.sidebar
    readonly property color divider: ShellTheme.divider

    function cancelEdit() {
        if (storageDialog.editing)
            storageDialog.cancelEdit();
        else if (recoveryDialogs.editing)
            recoveryDialogs.cancelEdit();
        else if (operations.editing)
            operations.cancelEdit();
        else
            dialogs.cancelEdit();
    }
    function enterPath() {
        enteringPath = true;
        location.text = files.path;
        location.forceActiveFocus();
        location.selectAll();
    }
    function leavePath() {
        enteringPath = false;
        browser.focusView();
    }
    function switchView(mode) {
        modify({view: mode});
        browser.focusView();
    }

    Component.onCompleted: {
        files.start();
        browser.focusView();
    }
    onCompactChanged: if (!compact) drawer.close()

    DriveDialog {
        id: driveDialog
        client: root.files.drives(driveDialog)
        onRevealLocal: (path, names) => root.reveal(path, names, false)
        files: root.files
        opener: root.opener
        listing: browser
    }
    Shortcut { sequence: "Ctrl+Shift+D"; enabled: root.shortcuts; onActivated: driveDialog.showDrives() }
    StorageDialog {
        id: storageDialog
        pins: root.pins
        anchors.fill: parent
        files: root.files
        transfers: root.transfers
        storage: root.files.storage(storageDialog)
    }
    ArchiveDialog {
        id: archive
        files: root.files
        listing: browser
    }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: root.shortcuts && operations.selected; onActivated: archive.create() }
    LibraryDialog {
        id: collection
        defaultSearchType: root.options.searchType ?? "any"
        defaultSearchDate: root.options.searchDate ?? "any"
        library: root.library
        files: root.files
        onSelected: (path, names) => root.reveal(path, names, false)
    }
    Shortcut { sequence: "/"; enabled: root.shortcuts && root.canEdit; onActivated: root.startFilter() }
    Shortcut { sequence: "Escape"; enabled: root.shortcuts && root.filtering; onActivated: root.stopFilter() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; enabled: root.shortcuts; onActivated: root.zoomTo(root.zoom + 25) }
    Shortcut { sequence: "Ctrl+-"; enabled: root.shortcuts; onActivated: root.zoomTo(root.zoom - 25) }
    Shortcut { sequence: "Ctrl+0"; enabled: root.shortcuts; onActivated: root.zoomTo(100) }
    Shortcut { sequence: "Shift+F5"; autoRepeat: false; enabled: root.shortcuts && root.canTransfer; onActivated: root.sendAcross("copy") }
    Shortcut { sequence: "Shift+F6"; autoRepeat: false; enabled: root.shortcuts && root.canTransfer; onActivated: root.sendAcross("move") }
    Shortcut { sequence: "Ctrl+,"; enabled: root.shortcuts && !!root.preferences; onActivated: root.preferences.openSettings() }
    Shortcut { sequence: "Ctrl+F"; enabled: root.shortcuts; onActivated: collection.show(0) }

    FileDialogs {
        id: dialogs
        anchors.fill: parent
        files: root.files
        opener: root.opener
        enabled: root.activePane
        onFinished: browser.focusView()
    }

    FileOperations {
        id: operations
        objectName: "fileOperations"
        anchors.fill: parent
        files: root.files
        listing: browser
        entryDialogs: dialogs
        actions: root.actions
        transfers: root.transfers
        shortcuts: root.shortcuts
        canEdit: root.canEdit
    }

    RecoveryDialogs {
        id: recoveryDialogs
        anchors.fill: parent
        files: root.files
        listing: browser
        recovery: root.recovery
        details: root.details
        transfers: root.transfers
        onFeedback: text => operations.report(text)
    }

    Shortcut { sequence: "Delete"; autoRepeat: false; enabled: root.shortcuts && root.canEdit && operations.selected; onActivated: recoveryDialogs.trash() }
    Shortcut { sequence: "Shift+Delete"; autoRepeat: false; enabled: root.shortcuts && root.canEdit && operations.selected; onActivated: recoveryDialogs.erase() }
    Shortcut { sequence: "Ctrl+Z"; autoRepeat: false; enabled: root.shortcuts && recoveryDialogs.canUndo; onActivated: recoveryDialogs.undo() }
    Shortcut { sequences: ["Alt+Return", "Alt+Enter"]; enabled: root.shortcuts && root.canEdit && !browser.multiple; onActivated: recoveryDialogs.properties() }
    Shortcut { sequence: "Ctrl+L"; enabled: root.shortcuts; onActivated: root.enterPath() }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: root.shortcuts && root.canEdit; onActivated: dialogs.edit(-1) }
    Shortcut { sequence: "F2"; enabled: root.shortcuts && root.canEdit && (browser.multiple || !!root.selection?.canRename); onActivated: operations.rename() }
    Shortcut { sequence: "Ctrl+1"; enabled: root.shortcuts; onActivated: root.switchView("list") }
    Shortcut { sequence: "Ctrl+2"; enabled: root.shortcuts; onActivated: root.switchView("grid") }
    Shortcut { sequence: "Ctrl+3"; enabled: root.shortcuts; onActivated: { root.switchView("columns"); } }
    Shortcut { sequence: "Ctrl+4"; enabled: root.shortcuts; onActivated: { root.switchView("gallery"); } }
    Shortcut { sequence: "Ctrl+I"; enabled: root.shortcuts; onActivated: browser.inspector = !browser.inspector }
    Shortcut { sequence: "Ctrl+H"; enabled: root.shortcuts && root.canEdit; onActivated: root.files.showHidden = !root.files.showHidden }
    Shortcut { sequences: ["F5", "Ctrl+R"]; enabled: root.shortcuts; onActivated: root.files.refresh() }
    Shortcut { sequence: "Alt+Left"; enabled: root.shortcuts && root.files.canBack; onActivated: root.files.back() }
    Shortcut { sequence: "Alt+Right"; enabled: root.shortcuts && root.files.canForward; onActivated: root.files.forward() }
    Shortcut { sequences: ["Alt+Up", "Backspace"]; enabled: root.shortcuts && root.files.canUp; onActivated: root.files.up() }
    Shortcut { sequence: "Alt+Home"; enabled: root.shortcuts; onActivated: root.files.navigate("~") }

    component ActionButton: ShellToolButton {
        id: action
        required property string glyph
        required property string label
        property bool caption: false
        objectName: "action-" + glyph
        Layout.preferredWidth: caption ? contentItem.implicitWidth + 22 : 36
        Layout.preferredHeight: 36
        Accessible.name: label
        ToolTip.visible: hovered && !caption
        ToolTip.delay: 500
        ToolTip.text: label
        padding: 0
        contentItem: Item {
            implicitWidth: symbols.implicitWidth
            Row {
                id: symbols
                anchors.centerIn: parent
                spacing: 7
                FileIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: action.glyph
                    ink: !action.enabled ? ShellTheme.onSurfaceDisabled
                        : action.checked || action.glyph === "new" ? ShellTheme.accentText : ShellTheme.onSurface
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: action.caption
                    color: action.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                    text: action.label
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
            }
        }
    }

    component Place: ShellItemDelegate {
        id: link
        required property string symbol
        width: parent.width
        height: ControlMetrics.precise ? 33 : 36
        horizontalPadding: 12
        Accessible.name: text
        background: Rectangle {
            radius: 9
            color: link.selectedOption ? ShellTheme.selection(root.accent)
                : link.down ? ShellTheme.surfacePressed : link.hovered ? ShellTheme.surfaceHover : "transparent"
            border.width: link.visualFocus ? 2 : 0
            border.color: ShellTheme.primary
        }
        contentItem: RowLayout {
            spacing: 11
            ShellGlyph {
                name: link.symbol
                size: 17
                color: link.selectedOption ? root.accent : ShellTheme.onSurfaceMuted
            }
            Label {
                Layout.fillWidth: true
                text: link.text
                textFormat: Text.PlainText
                color: link.selectedOption ? root.accent : ShellTheme.onSurface
                font.pixelSize: 14
                font.weight: link.selectedOption ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
        }
    }

    component PlaceHeading: Label {
        topPadding: 18
        bottomPadding: 6
        leftPadding: 12
        font.pixelSize: 12
        font.weight: Font.Medium
        color: ShellTheme.onSurfaceMuted
    }

    component Location: Place {
        id: destination
        required property var entry
        objectName: "place-" + entry.icon
        text: entry.label
        symbol: ({home: "house", desktop: "monitor", documents: "file-text", downloads: "download",
            pictures: "images", videos: "video", drive: "hard-drive"})[entry.icon] ?? entry.icon
        selectedOption: root.files.path === entry.path
        onClicked: {
            drawer.close();
            root.leavePath();
            root.files.navigate(destination.entry.path);
        }
    }

    component Places: ShellScrollView {
        contentWidth: availableWidth
        ScrollBar.vertical: ShellScrollBar {
            opacity: active || engaged || ControlMetrics.highContrast ? 1 : 0
        }
        clip: true
        revealFocus: true
        Column {
            id: placeList
            width: parent.width
            spacing: ControlMetrics.precise ? 1 : 2
            PlaceHeading { text: qsTr("Places") }
            Place {
                objectName: "library-3"
                symbol: "clock"
                text: qsTr("Recent")
                onClicked: { drawer.close(); collection.show(3); }
            }
            Place {
                objectName: "library-1"
                symbol: "star"
                text: qsTr("Starred")
                onClicked: { drawer.close(); collection.show(1); }
            }
            Repeater {
                model: root.files.places.filter(place => place.icon !== "drive" && place.icon !== "desktop")
                delegate: Location {
                    required property var modelData
                    entry: modelData
                }
            }
            RowLayout {
                width: parent.width
                visible: root.secretVisible && (!!root.preferences?.values.secretSidebar || !!root.secretFolder?.active)
                ShellItemDelegate {
                    objectName: "place-secret"
                    Layout.fillWidth: true
                    text: root.secretLabel
                    onClicked: {
                        drawer.close();
                        root.showSecretFolder();
                    }
                }
                ShellButton {
                    visible: root.secretFolder?.state === "open"
                    text: qsTr("Lock")
                    onClicked: root.secretFolder.lock()
                }
            }
            Place {
                objectName: "place-trash"
                text: qsTr("Trash")
                symbol: "trash-2"
                onClicked: {
                    drawer.close();
                    root.leavePath();
                    recoveryDialogs.showTrash();
                }
            }
            PlaceHeading { text: qsTr("Devices") }
            Location { entry: root.files.places.find(place => place.icon === "drive") ?? ({label: qsTr("File System"), icon: "drive", path: "/"}) }
            Place {
                objectName: "network"
                text: qsTr("Network")
                symbol: "network"
                onClicked: { drawer.close(); storageDialog.showNetwork(); }
            }
            Place {
                objectName: "devices"
                text: qsTr("Storage devices")
                symbol: "hard-drive"
                onClicked: { drawer.close(); storageDialog.showDevices(); }
            }
            Place {
                objectName: "drives"
                text: qsTr("Online drives")
                symbol: "cloud"
                onClicked: { drawer.close(); driveDialog.showDrives(); }
            }
            Repeater {
                model: root.pins?.items ?? []
                delegate: RowLayout {
                    id: shortcut
                    required property var modelData
                    width: placeList.width
                    spacing: 0
                    ShellItemDelegate {
                        objectName: "pin-" + shortcut.modelData.address
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: ControlMetrics.precise ? 34 : 40
                        Accessible.name: shortcut.modelData.label
                        Accessible.description: shortcut.modelData.address
                        ToolTip.text: shortcut.modelData.address
                        ToolTip.visible: hovered
                        contentItem: Label {
                            text: shortcut.modelData.label
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurface
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideMiddle
                        }
                        onClicked: {
                            drawer.close();
                            storageDialog.openPin(shortcut.modelData.address);
                        }
                    }
                    ShellToolButton {
                        objectName: "editPin-" + shortcut.modelData.address
                        text: "…"
                        Accessible.name: qsTr("Edit %1").arg(shortcut.modelData.label)
                        onClicked: {
                            drawer.close();
                            storageDialog.editPin(shortcut.modelData.address);
                        }
                    }
                }
            }
            PlaceHeading { text: qsTr("Library") }
            Repeater {
                model: root.files.places.filter(place => place.icon === "desktop")
                delegate: Location {
                    required property var modelData
                    entry: modelData
                }
            }
            Repeater {
                model: [[0, "search", qsTr("Find files")], [2, "tags", qsTr("Tags")], [4, "folder-search", qsTr("Saved searches")]]
                delegate: Place {
                    required property var modelData
                    objectName: "library-" + modelData[0]
                    symbol: modelData[1]
                    text: modelData[2]
                    onClicked: { drawer.close(); collection.show(modelData[0]); }
                }
            }
        }
    }

    Drawer {
        id: drawer
        objectName: "placeDrawer"
        width: root.rail + 32
        height: root.height
        edge: root.LayoutMirroring.enabled ? Qt.RightEdge : Qt.LeftEdge
        interactive: root.compact && root.enabled
        padding: 10
        background: Rectangle { color: root.chrome }
        contentItem: Places {}
    }

    component MenuAction: ShellItemDelegate {
        width: parent.width
        focusPolicy: Qt.StrongFocus
        height: ControlMetrics.precise ? 33 : 37
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        Keys.onDownPressed: menu.moveFocus(this, 1)
        Keys.onUpPressed: menu.moveFocus(this, -1)
        onClicked: menu.close()
    }

    component MenuDivider: Item {
        width: parent.width
        height: 7
        Rectangle {
            anchors.centerIn: parent
            width: parent.width - 16
            height: 1
            color: root.divider
        }
    }

    Popup {
        id: viewOptions
        objectName: "viewOptions"
        anchors.centerIn: parent
        width: Math.min(340, root.width - 16)
        height: Math.min(root.height - 16, viewFields.implicitHeight + 32)
        padding: 16
        modal: true
        focus: true
        background: ShellSectionBackground { radius: ControlMetrics.menuRadius; border.width: 1 }
        contentItem: ShellScrollView {
            id: viewScroll
            clip: true
            contentWidth: availableWidth
            revealFocus: true
            ColumnLayout {
                id: viewFields
                width: viewScroll.availableWidth
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: root.options.temporary ? qsTr("Temporary view")
                            : root.options.remember ? qsTr("This folder") : qsTr("All folders")
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                    }
                    ActionButton { glyph: "close"; label: qsTr("Close view options"); onClicked: viewOptions.close() }
                }
                RowLayout {
                    ShellButton { text: "−"; Accessible.name: qsTr("Zoom out"); enabled: root.zoom > 75; onClicked: root.zoomTo(root.zoom - 25) }
                    ShellButton { Layout.fillWidth: true; text: qsTr("%1%").arg(root.zoom); Accessible.name: qsTr("Reset zoom"); onClicked: root.zoomTo(100) }
                    ShellButton { text: "+"; Accessible.name: qsTr("Zoom in"); enabled: root.zoom < 200; onClicked: root.zoomTo(root.zoom + 25) }
                }
                ShellChoice {
                    Layout.fillWidth: true
                    model: [qsTr("List"), qsTr("Grid"), qsTr("Columns"), qsTr("Gallery")]
                    Accessible.name: qsTr("View")
                    readonly property var modes: ["list", "grid", "columns", "gallery"]
                    currentIndex: modes.indexOf(root.options.view ?? "list")
                    onActivated: index => root.modify({view: modes[index]})
                }
                ShellChoice {
                    Layout.fillWidth: true
                    model: [qsTr("Name"), qsTr("Size"), qsTr("Modified")]
                    Accessible.name: qsTr("Sort by")
                    readonly property var keys: ["name", "size", "modified"]
                    currentIndex: keys.indexOf(root.files.sortKey)
                    onActivated: index => {
                        if (root.files.sortKey !== keys[index])
                            root.files.sortBy(keys[index]);
                    }
                }
                Repeater {
                    model: [
                        ["descending", qsTr("Descending order"), false], ["foldersFirst", qsTr("Folders first"), true],
                        ["modified", qsTr("Modified"), true], ["size", qsTr("Size"), true],
                        ["type", qsTr("Type"), false], ["owner", qsTr("Owner"), false], ["permissions", qsTr("Permissions"), false]
                    ]
                    delegate: ShellSwitch {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData[1]
                        checked: root.options[modelData[0]] ?? modelData[2]
                        onClicked: {
                            const patch = {};
                            patch[modelData[0]] = checked;
                            root.modify(patch);
                            checked = Qt.binding(() => root.options[modelData[0]] ?? modelData[2]);
                        }
                    }
                }
                ShellButton {
                    objectName: "resetThisFolder"
                    visible: root.options.remember === true
                    enabled: !!root.options.customized
                    text: qsTr("Reset this folder")
                    onClicked: root.files.resetView()
                }
            }
        }
    }

    Popup {
        id: menu
        property bool contextual: false
        objectName: "actionsMenu"
        function moveFocus(current, direction) {
            const items = menuItems.children.filter(item => item instanceof ShellItemDelegate && item.visible && item.enabled);
            const index = items.indexOf(current);
            if (items.length && menu.visible)
                items[(index + direction + items.length) % items.length].forceActiveFocus(Qt.TabFocusReason);
        }
        onOpened: Qt.callLater(moveFocus, null, 1)
        width: Math.min(root.width - 16, root.opposite ? 310 : 245)
        height: Math.min(root.height - 16, menuItems.implicitHeight + 12)
        padding: 6
        margins: 8
        focus: true
        modal: true
        background: ShellSectionBackground { radius: ControlMetrics.menuRadius; border.width: 1 }
        contentItem: ShellScrollView {
            id: menuScroll
            clip: true
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            onVisibleChanged: if (visible && contentItem instanceof Flickable) (contentItem as Flickable).contentY = 0
            Column {
                id: menuItems
                width: menuScroll.availableWidth
                MenuAction {
                    visible: !!root.selection
                    enabled: root.canEdit
                    text: qsTr("Open")
                    onClicked: browser.openSelection()
                }
                MenuAction {
                    visible: !!root.selection?.canOpenWith
                    enabled: root.canEdit
                    text: qsTr("Open with…")
                    onClicked: root.files.openWith(browser.row)
                }
                MenuAction {
                    objectName: "menuRename"
                    visible: browser.multiple || !!root.selection?.canRename
                    enabled: root.canEdit
                    text: browser.multiple ? qsTr("Rename %1 items…").arg(browser.rows.length) : qsTr("Rename…")
                    onClicked: operations.rename()
                }
                MenuDivider { visible: operations.selected }
                MenuAction {
                    objectName: "menuCopy"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Copy")
                    onClicked: operations.copy(false)
                }
                MenuAction {
                    objectName: "menuCut"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Cut")
                    onClicked: operations.copy(true)
                }
                MenuAction {
                    objectName: "copyToPane"
                    visible: !!root.opposite && operations.selected
                    enabled: root.canTransfer
                    text: qsTr("Copy to %1").arg(root.otherFolder)
                    Accessible.description: root.opposite?.path || ""
                    onClicked: root.sendAcross("copy")
                }
                MenuAction {
                    objectName: "moveToPane"
                    visible: !!root.opposite && operations.selected
                    enabled: root.canTransfer
                    text: qsTr("Move to %1").arg(root.otherFolder)
                    Accessible.description: root.opposite?.path || ""
                    onClicked: root.sendAcross("move")
                }
                MenuAction {
                    objectName: "menuPaste"
                    visible: !menu.contextual || root.actions.canPaste
                    enabled: root.canEdit && root.actions.canPaste
                    text: root.selection?.isFolder ? qsTr("Paste into folder") : qsTr("Paste")
                    onClicked: operations.paste(root.selection?.isFolder ? browser.row : -1)
                }
                MenuAction {
                    objectName: "menuDuplicate"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Duplicate")
                    onClicked: operations.inPlace("duplicate")
                }
                MenuAction {
                    objectName: "menuLink"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Make symbolic link")
                    onClicked: operations.inPlace("link")
                }
                MenuAction {
                    visible: root.actions.canPaste
                    enabled: root.canEdit
                    text: qsTr("Paste as link")
                    onClicked: operations.paste(root.selection?.isFolder ? browser.row : -1, true)
                }
                MenuDivider { visible: operations.selected }
                MenuAction {
                    objectName: "menuPath"
                    enabled: root.canEdit
                    text: browser.multiple ? qsTr("Copy Paths") : qsTr("Copy Path")
                    onClicked: operations.copyPath()
                }
                MenuAction {
                    objectName: "menuTerminal"
                    enabled: root.canEdit
                    visible: !browser.multiple
                    text: qsTr("Open in Terminal")
                    onClicked: operations.terminal()
                }
                MenuAction {
                    visible: !browser.multiple
                    text: qsTr("Add to Favorites")
                    onClicked: {
                        const path = root.selection ? root.files.snapshot(browser.rows)[0]?.path : root.files.path;
                        if (path && root.library.save("favorite", path))
                            operations.report(qsTr("Added to Favorites"));
                        else
                            operations.report(root.library.message);
                    }
                }
                MenuAction {
                    visible: !!root.selection
                    text: qsTr("Add tag…")
                    onClicked: collection.show(2, root.files.snapshot(browser.rows)[0].path)
                }
                MenuAction {
                    objectName: "menuArchive"
                    visible: operations.selected
                    text: qsTr("Create ZIP…")
                    onClicked: archive.create()
                }
                MenuAction {
                    objectName: "menuBrowseZip"
                    visible: !!root.selection && !root.selection.isFolder && !root.selection.isLink
                        && root.selection.fileName.toLowerCase().endsWith(".zip")
                    text: qsTr("Browse and extract…")
                    onClicked: archive.browse()
                }
                MenuAction {
                    objectName: "menuProperties"
                    visible: !browser.multiple
                    enabled: root.canEdit
                    text: qsTr("Properties…")
                    onClicked: recoveryDialogs.properties()
                }
                MenuDivider { visible: operations.selected }
                MenuAction {
                    objectName: "menuTrash"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Move to Trash")
                    onClicked: recoveryDialogs.trash()
                }
                MenuAction {
                    objectName: "menuErase"
                    visible: operations.selected
                    enabled: root.canEdit
                    text: qsTr("Delete permanently…")
                    onClicked: recoveryDialogs.erase()
                }
                MenuDivider { visible: operations.selected && !menu.contextual }
                MenuAction {
                    visible: !menu.contextual || !!root.selection?.isFolder
                    text: qsTr("Open in new tab")
                    onClicked: root.openTab(root.requestedPath())
                }
                MenuAction {
                    visible: !menu.contextual || !!root.selection?.isFolder
                    text: qsTr("Open in new window")
                    onClicked: root.openWindow(root.requestedPath())
                }
                MenuAction { visible: !menu.contextual; text: root.opposite ? qsTr("Close split view") : qsTr("Open Split View"); onClicked: root.split() }
                MenuAction { visible: !menu.contextual && !!root.opposite; text: qsTr("Switch pane"); onClicked: root.switchPane() }
                MenuAction { visible: !menu.contextual && root.canReopenTab; text: qsTr("Reopen closed tab"); onClicked: root.reopenTab() }
                MenuAction { visible: !menu.contextual; text: qsTr("Filter this folder"); onClicked: root.startFilter() }
                MenuAction { visible: !menu.contextual; text: qsTr("View options…"); onClicked: viewOptions.open() }
                MenuAction {
                    objectName: "openSecretFolder"
                    visible: !menu.contextual && root.secretVisible
                    text: root.secretLabel
                    onClicked: root.showSecretFolder()
                }
                MenuAction {
                    objectName: "openFilesSettings"
                    visible: !menu.contextual && !!root.preferences
                    text: qsTr("Files settings…")
                    onClicked: root.preferences.openSettings()
                }
                MenuAction { visible: !menu.contextual; text: qsTr("New folder…"); enabled: root.canEdit; onClicked: dialogs.edit(-1) }
                MenuAction {
                    visible: !browser.multiple && root.files.count > 0
                    text: qsTr("Quick preview")
                    onClicked: browser.preview()
                }
                MenuAction {
                    visible: !menu.contextual
                    selectedOption: browser.columns
                    text: qsTr("Columns")
                    onClicked: { root.switchView("columns"); }
                }
                MenuAction {
                    visible: !menu.contextual
                    selectedOption: browser.gallery
                    text: qsTr("Gallery")
                    onClicked: { root.switchView("gallery"); }
                }
                MenuAction {
                    visible: !menu.contextual
                    selectedOption: browser.inspector
                    text: browser.inspector ? qsTr("Hide inspector") : qsTr("Show inspector")
                    onClicked: browser.inspector = !browser.inspector
                }
                MenuAction {
                    visible: !menu.contextual
                    selectedOption: browser.thumbnails
                    text: browser.thumbnails ? qsTr("Hide thumbnails") : qsTr("Show thumbnails")
                    onClicked: {
                        if (root.preferences)
                            root.preferences.apply({thumbnails: !browser.thumbnails});
                        else
                            root.modify({thumbnails: !browser.thumbnails});
                    }
                }
                MenuAction { visible: !menu.contextual; text: qsTr("Go to folder…"); onClicked: root.enterPath() }
                MenuAction { visible: !menu.contextual; text: qsTr("Refresh"); onClicked: root.files.refresh() }
                MenuAction {
                    enabled: root.canEdit
                    visible: !menu.contextual
                    selectedOption: root.files.showHidden
                    text: root.files.showHidden ? qsTr("Hide hidden files") : qsTr("Show hidden files")
                    onClicked: root.files.showHidden = !root.files.showHidden
                }
                MenuAction { visible: !menu.contextual; text: qsTr("Transfers"); onClicked: operations.showTransfers() }
            }
        }
        function present(item, localX, localY) {
            contextual = item === browser && operations.selected;
            menuItems.forceLayout();
            const point = item.mapToItem(root, localX, localY);
            x = Math.max(8, Math.min(root.width - width - 8, point.x));
            y = Math.max(8, Math.min(root.height - height - 8, point.y));
            open();
        }
    }

    Connections {
        target: root.files
        function onSelectRow(row) {
            const job = root.request;
            if (!job || root.files.busy)
                return;
            root.request = null;
            if (root.files.path !== job.path || !root.files.valid)
                return;
            const matches = root.files.rowsNamed(job.names);
            if (matches.length) {
                browser.select(matches[0]);
                browser.rows = matches;
            }
            browser.focusView();
            if (job.properties && (matches.length === 1 || job.names.length === 0))
                recoveryDialogs.properties();
        }
        function onModelAboutToBeReset() { menu.close(); }
        function onMutationFinished(error) {
            if (!error && !root.files.filter)
                root.filtering = false;
        }
        function onPathChanged() {
            root.filtering = false;
            root.opener.clearError();
            root.actions.clearError();
            root.recovery.clearError();
            root.details.clearError();
        }
    }

    Rectangle {
        visible: !root.compact
        color: root.chrome
        height: parent.height
        width: root.rail + 1
        Places { anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 11; enabled: root.ready }
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: root.divider }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: root.compact ? 0 : root.rail + 1
        spacing: 0
        enabled: root.ready

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: (ControlMetrics.precise ? 50 : 60) + (root.narrow ? 42 : 0)
            color: ShellTheme.canvas
            Rectangle {
                visible: !!root.opposite && root.activePane
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: ShellTheme.primary
            }
            RowLayout {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 10
                height: parent.height - (root.narrow ? 42 : 0)
                spacing: 2
                ShellAction {
                    objectName: "action-sidebar"
                    visible: root.compact
                    glyph: "panel-left"
                    hint: qsTr("Places")
                    onClicked: drawer.open()
                }
                ShellAction {
                    objectName: "action-back"
                    glyph: "chevron-left"
                    hint: qsTr("Back")
                    enabled: root.files.canBack
                    onClicked: root.files.back()
                }
                ShellAction {
                    objectName: "action-forward"
                    glyph: "chevron-right"
                    hint: qsTr("Forward")
                    enabled: root.files.canForward
                    onClicked: root.files.forward()
                }
                ShellAction {
                    objectName: "action-up"
                    glyph: "arrow-up"
                    hint: qsTr("Up")
                    visible: root.files.breadcrumbs.length > 1
                    enabled: root.files.canUp
                    onClicked: root.files.up()
                }
                Item { id: widePath; Layout.fillWidth: true; Layout.fillHeight: true }
                ShellAction {
                    objectName: "action-new"
                    visible: !root.externalActions
                    glyph: "folder-plus"
                    hint: qsTr("New folder")
                    enabled: root.canEdit
                    onClicked: root.newFolder()
                }
                ShellAction {
                    objectName: "viewOptionsButton"
                    visible: !root.narrow || root.externalActions
                    glyph: root.files.descending ? "arrow-up-z-a" : "arrow-down-a-z"
                    text: root.narrow ? "" : (({name: qsTr("Name"), size: qsTr("Size"), modified: qsTr("Modified")})[root.files.sortKey] ?? "")
                    hint: qsTr("View options and zoom, %1%").arg(root.zoom)
                    onClicked: viewOptions.open()
                }
                Rectangle {
                    color: root.divider
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 19
                    Layout.leftMargin: 6
                    Layout.rightMargin: 6
                }
                ShellAction {
                    objectName: "action-grid"
                    glyph: "layout-grid"
                    hint: qsTr("Grid view")
                    accent: root.grid ? root.accent : "transparent"
                    checked: root.grid
                    onClicked: root.switchView("grid")
                }
                ShellAction {
                    objectName: "action-list"
                    glyph: "list"
                    hint: qsTr("List view")
                    checked: !root.grid && !browser.columns && !browser.gallery
                    accent: checked ? root.accent : "transparent"
                    onClicked: root.switchView("list")
                }
                ShellAction {
                    objectName: "action-more"
                    visible: !root.externalActions
                    glyph: "ellipsis"
                    hint: qsTr("More actions")
                    onClicked: root.more(this)
                }
            }
            Item {
                id: narrowPath
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 8
                height: 36
                visible: root.narrow
            }
            Item {
                parent: root.narrow ? narrowPath : widePath
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                ShellTextField {
                    id: location
                    objectName: "location"
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 36
                    visible: root.enteringPath
                    Accessible.name: qsTr("Folder location")
                    onAccepted: {
                        root.leavePath();
                        root.files.navigate(text);
                    }
                    Keys.onEscapePressed: root.leavePath()
                    onActiveFocusChanged: if (!activeFocus) root.enteringPath = false
                }
                Flickable {
                    id: trail
                    visible: !root.enteringPath
                    anchors.fill: parent
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    contentWidth: crumbs.width
                    contentHeight: height
                    onContentWidthChanged: contentX = Math.max(0, contentWidth - width)
                    onWidthChanged: contentX = Math.max(0, contentWidth - width)
                    TapHandler { onDoubleTapped: root.enterPath() }
                    Row {
                        id: crumbs
                        anchors.verticalCenter: parent.verticalCenter
                        Repeater {
                            model: root.files.breadcrumbs
                            delegate: Row {
                                id: crumb
                                required property var modelData
                                required property int index
                                ShellGlyph {
                                    name: crumb.index === 0 ? (crumb.modelData.path === "/" ? "hard-drive" : "house") : "chevron-right"
                                    size: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: crumb.index === 0 ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                                }
                                ShellToolButton {
                                    id: part
                                    objectName: "crumb-" + crumb.index
                                    height: 34
                                    width: Math.min(Math.max(60, trail.width), implicitWidth)
                                    horizontalPadding: 8
                                    Accessible.name: crumb.modelData.label
                                    onClicked: {
                                        if (crumb.modelData.path === root.files.path)
                                            root.enterPath();
                                        else
                                            root.files.navigate(crumb.modelData.path);
                                    }
                                    onActiveFocusChanged: if (activeFocus) {
                                        trail.contentX = Math.max(0, Math.min(crumb.x, trail.contentWidth - trail.width));
                                    }
                                    contentItem: Label {
                                        text: crumb.modelData.label
                                        textFormat: Text.PlainText
                                        color: crumb.modelData.path === root.files.path ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                                        font.weight: crumb.modelData.path === root.files.path ? Font.DemiBold : Font.Normal
                                        font.pixelSize: 14
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideMiddle
                                    }
                                }
                                ShellGlyph {
                                    visible: crumb.modelData.path === root.files.path
                                    name: "chevron-down"
                                    size: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: ShellTheme.onSurface
                                    TapHandler { onTapped: root.enterPath() }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.divider }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: ShellTheme.canvas
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.issue.length > 0 && !root.editing
                        Label {
                            objectName: "fileError"
                            text: root.issue
                            textFormat: Text.PlainText
                            color: ShellTheme.error
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            Accessible.role: Accessible.AlertMessage
                        }
                        ActionButton {
                            glyph: "close"
                            label: qsTr("Dismiss")
                            onClicked: {
                                storageDialog.warning = "";
                                root.preferences?.clearError();
                                if (root.pins?.error)
                                    root.pins.refresh();
                                root.files.clearError();
                                root.opener.clearError();
                                operations.clearError();
                                root.recovery.clearError();
                                root.details.clearError();
                            }
                        }
                    }
                    RowLayout {
                        visible: root.filtering
                        Layout.fillWidth: true
                        Layout.bottomMargin: 6
                        ShellTextField {
                            id: filterField
                            objectName: "folderFilter"
                            Layout.fillWidth: true
                            maximumLength: 256
                            placeholderText: qsTr("Filter this folder…")
                            Accessible.name: qsTr("Filter this folder")
                            text: root.files.filter
                            onTextEdited: root.files.filter = text
                            onAccepted: {
                                if (root.files.count)
                                    browser.select(0);
                                browser.focusView();
                            }
                            Keys.onEscapePressed: root.stopFilter()
                        }
                        ActionButton { glyph: "close"; label: qsTr("Clear filter"); onClicked: root.stopFilter() }
                    }
                    FileBrowser {
                        id: browser
                        options: root.options
                        columns: root.options.view === "columns"
                        gallery: root.options.view === "gallery"
                        thumbnails: root.options.thumbnails !== false
                        activePane: root.activePane
                        objectName: "browser"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        files: root.files
                        grid: root.grid
                        actions: root.actions
                        onDropRequested: (items, folder, internal) => operations.drop(items, folder, internal)
                        enabled: !root.files.busy
                        onContextRequested: (x, y) => menu.present(browser, x, y)
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.divider }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 12
            Layout.preferredHeight: 36
            Label {
                objectName: "status"
                Layout.fillWidth: true
                color: ShellTheme.onSurfaceMuted
                textFormat: Text.PlainText
                font.pixelSize: 12
                elide: Text.ElideMiddle
                text: {
                    if (root.recovery.busy)
                        return qsTr("Working…");
                    if (operations.feedback)
                        return operations.feedback;
                    if (browser.multiple)
                        return qsTr("%1 selected").arg(browser.rows.length);
                    if (root.opener.busy)
                        return qsTr("Opening…");
                    if (root.files.busy)
                        return qsTr("Loading…");
                    const count = root.files.count === 1 ? qsTr("1 item") : qsTr("%1 items").arg(root.files.count);
                    return root.selection ? qsTr("%1 selected").arg(root.selection.fileName) : count;
                }
            }
            RowLayout {
                visible: !!root.files.availableSpace && !root.narrow && (!operations.selected || root.grid)
                spacing: 7
                Label {
                    text: qsTr("%1 free").arg(root.files.availableSpace ?? "")
                    font.pixelSize: 12
                    color: ShellTheme.onSurfaceMuted
                }
                ShellGlyph { name: "hard-drive"; size: 15; color: ShellTheme.onSurfaceMuted }
            }
            ShellButton {
                objectName: "undoTrash"
                visible: recoveryDialogs.canUndo && (!root.narrow || !operations.selected)
                text: qsTr("Undo")
                Accessible.name: qsTr("Undo last action")
                flat: true
                onClicked: recoveryDialogs.undo()
            }
            ActionButton {
                id: transferButton
                glyph: "transfers"
                visible: root.transfers.jobs.length > 0
                label: operations.attention ? qsTr("Review transfers") : qsTr("Transfers")
                caption: root.width >= 710
                checked: root.transfers.busy || operations.attention
                onClicked: operations.showTransfers()
                Rectangle {
                    visible: operations.attention
                    width: 9
                    height: 9
                    radius: 5
                    anchors.right: parent.right
                    color: ShellTheme.warning
                }
            }
            ShellButton {
                objectName: "rename"
                visible: browser.multiple || (!root.grid && !!root.selection?.canRename)
                enabled: root.canEdit
                text: qsTr("Rename…")
                flat: true
                onClicked: operations.rename()
            }
            ShellButton {
                objectName: "openWith"
                visible: !root.grid && !!root.selection?.canOpenWith
                enabled: root.canEdit
                text: qsTr("Open with…")
                flat: true
                onClicked: root.files.openWith(browser.row)
            }
        }
    }
}
