pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: browser
    required property var files
    required property bool grid
    required property var actions
    property var rows: []
    property int anchor: -1
    readonly property int row: rows.length === 1 ? rows[0] : -1
    readonly property bool multiple: rows.length > 1
    signal dropRequested(var sources, int folder, bool internal)
    property int hoveredFolder: -2
    property var dragItems: []
    readonly property color accent: ShellTheme.appAccent("Files")
    readonly property var places: files.places
    function emblem(name) {
        const location = places.find(place => place.path === browser.prefix + name);
        if (location)
            return ({desktop: "monitor", documents: "file-text", pictures: "images", downloads: "download",
                videos: "video", music: "music", home: "house"})[location.icon] ?? "";
        return ({projects: "code", wallpapers: "wallpaper"})[name.toLowerCase()] ?? "";
    }
    readonly property var selected: row < 0 ? null : files.entry(row)
    property var options: ({})
    readonly property real zoom: (options.zoom ?? 100) / 100
    readonly property bool showSize: options.size !== false && view.width >= 315
    readonly property bool showDate: options.modified !== false && view.width >= (showSize ? 520 : 380)
    readonly property int remaining: view.width - (showSize ? sizeWidth + 10 : 0) - (showDate ? dateWidth + 10 : 0)
    readonly property bool showType: !!options.type && remaining >= 335
    readonly property bool showOwner: !!options.owner && remaining >= 305 + (showType ? 130 : 0)
    readonly property bool showPermissions: !!options.permissions && remaining >= 300 + (showType ? 130 : 0) + (showOwner ? 100 : 0)
    function limit(kind) {
        if (kind === "video")
            return options.videos === false ? -1 : (options.videoLimit ?? 65536);
        if (kind === "image")
            return options.images === false ? -1 : (options.imageLimit ?? 96);
        return 0;
    }
    function automatic(kind, size) {
        const maximum = limit(kind);
        return thumbnails && (maximum === 0 || (maximum > 0 && size >= 0 && size <= maximum * 1048576));
    }
    readonly property int dateWidth: view.width >= 680 ? 210 : 164
    readonly property int sizeWidth: view.width >= 460 ? 108 : 78
    readonly property int rowHeight: Math.round((ControlMetrics.precise ? 38 : ControlMetrics.fluid ? 48 : 44) * zoom)
    signal contextRequested(real x, real y)
    property bool activePane: true
    property bool thumbnails: true
    property bool gallery: false
    property bool inspector: false
    property bool columns: false
    readonly property bool previewOpen: quick.visible
    readonly property bool tiled: grid || gallery
    readonly property bool sideBySide: width >= 530
    readonly property bool childFolder: !!selected?.isFolder && !selected.isLink
        && !selected.fileName.startsWith(".") && !files.path.includes("/.")
    readonly property string prefix: files.path === "/" ? "/" : files.path + "/"
    property string revealName
    property string revealFolder

    function preview() {
        if (!activePane || files.busy || !files.count || multiple)
            return;
        if (row < 0)
            select(Math.max(0, view.currentIndex));
        if (selected)
            quick.open();
    }

    function step(delta) {
        if (row + delta >= 0 && row + delta < files.count)
            select(row + delta);
    }

    ShellAppDialog {
        id: quick
        objectName: "mediaDialog"
        title: qsTr("Quick preview")
        anchors.centerIn: parent
        parent: Overlay.overlay
        width: Math.min(900, (parent?.width ?? browser.width) - 24)
        height: Math.min(740, (parent?.height ?? browser.height) - 24)
        focus: true
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: browser.focusView()
        contentItem: ColumnLayout {
            spacing: 10
            MediaPreviewPanel {
                objectName: "previewPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                entry: quick.visible ? browser.selected : null
                row: browser.row
                files: browser.files
                showContent: true
            }
            RowLayout {
                Layout.fillWidth: true
                ShellButton {
                    objectName: "previewPrevious"
                    text: qsTr("Previous")
                    enabled: browser.row > 0
                    Layout.fillWidth: true
                    onClicked: browser.step(-1)
                }
                ShellButton {
                    objectName: "previewNext"
                    text: qsTr("Next")
                    enabled: browser.row >= 0 && browser.row + 1 < browser.files.count
                    Layout.fillWidth: true
                    onClicked: browser.step(1)
                }
                ShellButton {
                    objectName: "closePreview"
                    text: qsTr("Close")
                    Layout.fillWidth: true
                    onClicked: quick.close()
                }
            }
        }
    }
    Shortcut { sequence: "Left"; enabled: browser.activePane && quick.visible; onActivated: browser.step(-1) }
    Shortcut { sequence: "Right"; enabled: browser.activePane && quick.visible; onActivated: browser.step(1) }
    Shortcut { sequence: "Space"; enabled: browser.activePane && (quick.visible || view.activeFocus); onActivated: quick.visible ? quick.close() : browser.preview() }

    // Adjacent columns share the normal model's directory checks. Their only
    // action is to reveal a location in the main list, where edits take place.
    component Neighbor: ColumnLayout {
        id: column
        required property string location
        property var pane
        spacing: 6
        Component.onCompleted: pane = browser.files.createPane(column, location)
        onLocationChanged: if (pane && location) pane.navigate(location)
        Label {
            Layout.fillWidth: true
            text: column.location
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }
        ListView {
            id: adjacent
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            enabled: !column.pane?.busy && column.location === column.pane?.path
            model: column.pane ?? null
            ScrollBar.vertical: ShellScrollBar {}
            Label {
                anchors.centerIn: parent
                width: parent.width - 10
                visible: !adjacent.count
                text: column.pane?.busy ? qsTr("Loading…") : column.pane?.error || qsTr("Empty")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
            }
            delegate: ShellItemDelegate {
                id: neighbor
                required property int index
                required property string fileName
                required property string kind
                required property bool isLink
                required property bool isFolder
                readonly property string locationPath: (column.location === "/" ? "/" : column.location + "/") + fileName
                objectName: "neighbor-" + index
                width: adjacent.width - 9
                height: browser.rowHeight
                Accessible.name: fileName
                selectedOption: locationPath === browser.files.path
                contentItem: RowLayout {
                    FileIcon { name: neighbor.kind; link: neighbor.isLink }
                    Label {
                        Layout.fillWidth: true
                        text: neighbor.fileName
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: ShellTheme.onSurface
                    }
                }
                onClicked: {
                    if (isFolder) {
                        browser.files.navigate(locationPath);
                    } else {
                        browser.revealName = fileName;
                        browser.revealFolder = column.location;
                        browser.files.navigate(column.location);
                    }
                    browser.focusView();
                }
            }
        }
    }

    Loader {
        id: parentColumn
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: active ? Math.floor(browser.width * 0.25) : 0
        active: browser.visible && browser.columns && browser.width >= 750
            && browser.files.breadcrumbs.length > 1 && !browser.files.path.includes("/.")
        sourceComponent: Neighbor {
            location: browser.files.breadcrumbs[browser.files.breadcrumbs.length - 2]?.path ?? ""
        }
    }
    Loader {
        id: childColumn
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: active ? Math.min(340, Math.floor(browser.width * 0.34)) : 0
        active: browser.visible && browser.columns && browser.sideBySide && browser.childFolder
        sourceComponent: Neighbor {
            location: browser.prefix + (browser.selected?.fileName ?? "")
        }
    }
    MediaPreviewPanel {
        id: inspectorPanel
        objectName: "inspectorPanel"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 8
        visible: browser.sideBySide && (browser.inspector || browser.columns) && !childColumn.active && !browser.gallery
        width: visible ? Math.min(298, Math.floor(browser.width * 0.33)) : 0
        files: browser.files
        entry: browser.selected
        row: browser.row
        compact: true
        showContent: browser.automatic(entry?.kind ?? "", entry?.byteSize ?? -1)
        limitMiB: browser.limit(entry?.kind ?? "")
    }

    function focusView() { view.forceActiveFocus(); }

    function select(index, modifiers = 0) {
        if (index < 0) {
            rows = [];
            anchor = -1;
        } else if ((modifiers & Qt.ShiftModifier) && anchor >= 0) {
            const range = [];
            for (let i = Math.min(anchor, index); i <= Math.max(anchor, index); ++i)
                range.push(i);
            rows = range;
        } else if (modifiers & Qt.ControlModifier) {
            rows = rows.includes(index) ? rows.filter(i => i !== index)
                                        : rows.concat([index]).sort((a, b) => a - b);
            anchor = index;
        } else {
            rows = [index];
            anchor = index;
        }
        view.currentIndex = index;
        if (index >= 0)
            view.positionViewAtIndex(index, GridView.Contain);
    }

    function selectAll() {
        if (!files.count)
            return;
        const all = [];
        for (let i = 0; i < files.count; ++i)
            all.push(i);
        rows = all;
        anchor = 0;
        if (view.currentIndex < 0)
            view.currentIndex = 0;
        focusView();
    }

    function openSelection() {
        if (row >= 0 && !files.busy)
            files.activate(row);
    }

    function folderAt(x, y) {
        const index = view.indexAt(x + view.contentX, y + view.contentY);
        return index >= 0 && files.entry(index).isFolder ? index : -1;
    }

    function startDrag(index) {
        if (!rows.includes(index))
            select(index);
        dragItems = files.sources(rows);
        if (!dragItems.length)
            return;
        const data = actions.dragData(dragItems);
        if (data["text/uri-list"]) {
            dragSource.Drag.mimeData = data;
            dragSource.Drag.active = true;
        }
    }

    Item {
        id: dragSource
        objectName: "dragSource"
        Drag.dragType: Drag.Automatic
        Drag.source: dragSource
        Drag.supportedActions: Qt.CopyAction
        Drag.proposedAction: Qt.CopyAction
        Drag.onDragFinished: browser.dragItems = []
    }

    onGalleryChanged: if (gallery && row < 0 && files.count) select(0)
    onActivePaneChanged: if (!activePane) quick.close()
    onTiledChanged: Qt.callLater(() => {
        if (view.currentIndex >= 0)
            view.positionViewAtIndex(view.currentIndex, GridView.Contain);
    })

    Connections {
        target: browser.files
        property var previous: []
        function onModelAboutToBeReset() {
            quick.close();
            previous = browser.multiple ? browser.files.snapshot(browser.rows) : [];
            view.currentIndex = -1;
            browser.rows = [];
        }
        function onSelectRow(row) {
            if (browser.revealName && browser.revealFolder === browser.files.path)
                row = browser.files.rowsNamed([browser.revealName])[0] ?? row;
            browser.revealName = "";
            browser.revealFolder = "";
            if (browser.gallery && row < 0 && browser.files.count)
                row = 0;
            const matched = previous.length ? browser.files.reselect(previous) : [];
            previous = [];
            if (matched.length && (row < 0 || matched.includes(row))) {
                browser.select(row >= 0 ? row : matched[0]);
                browser.rows = matched;
                return;
            }
            browser.select(row);
            if (row < 0)
                view.positionViewAtBeginning();
        }
    }

    component SortHeader: ShellToolButton {
        id: heading
        required property string keyName
        required property string title
        readonly property bool sorted: browser.files.sortKey === keyName
        objectName: "sort-" + keyName
        Layout.fillHeight: true
        Accessible.name: sorted ? title + (browser.files.descending ? qsTr(", descending") : qsTr(", ascending")) : title
        onClicked: browser.files.sortBy(keyName)
        padding: 0
        contentItem: Row {
            spacing: 4
            Label {
                anchors.verticalCenter: parent.verticalCenter
                color: heading.sorted ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                text: heading.title
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            FileIcon {
                visible: heading.sorted
                anchors.verticalCenter: parent.verticalCenter
                name: "up"
                width: 14
                height: 14
                rotation: browser.files.descending ? 180 : 0
            }
        }
    }

    component ColumnLabel: Label {
        required property int span
        Layout.preferredWidth: span
        Layout.minimumWidth: span
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: parentColumn.active ? parentColumn.width + 8 : 0
        anchors.rightMargin: childColumn.active ? childColumn.width + 8 : inspectorPanel.visible ? inspectorPanel.width + 16 : 0
        spacing: 0
        MediaPreviewPanel {
            id: galleryPanel
            objectName: "galleryPanel"
            visible: browser.gallery || (!browser.sideBySide && (browser.inspector || browser.columns))
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: browser.gallery ? browser.height : Math.min(180, browser.height * 0.4)
            Layout.topMargin: 4
            Layout.bottomMargin: 6
            files: browser.files
            entry: browser.selected
            row: browser.row
            compact: !browser.gallery || browser.height < 330
            showContent: browser.automatic(entry?.kind ?? "", entry?.byteSize ?? -1)
            limitMiB: browser.limit(entry?.kind ?? "")
        }
        RowLayout {
            visible: !browser.tiled
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.preferredHeight: 36
            Layout.maximumHeight: 36
            spacing: 10
            SortHeader { Layout.fillWidth: true; keyName: "name"; title: qsTr("Name") }
            ColumnLabel { visible: browser.showType; span: 120; text: qsTr("Type") }
            ColumnLabel { visible: browser.showOwner; span: 90; text: qsTr("Owner") }
            ColumnLabel { visible: browser.showPermissions; span: 92; text: qsTr("Permissions") }
            SortHeader {
                visible: browser.showDate
                Layout.preferredWidth: browser.dateWidth
                keyName: "modified"
                title: qsTr("Modified")
            }
            SortHeader {
                visible: browser.showSize
                Layout.preferredWidth: browser.sizeWidth
                keyName: "size"
                title: qsTr("Size")
            }
        }
        Rectangle { visible: !browser.tiled; Layout.fillWidth: true; Layout.preferredHeight: 1; color: ControlMetrics.highContrast ? ShellTheme.outlineStrong : Qt.alpha(ShellTheme.outline, 0.45) }

        GridView {
            id: view
            objectName: "fileItems"
            Layout.fillWidth: true
            Layout.fillHeight: !browser.gallery
            Layout.preferredHeight: browser.gallery ? Math.min(108 * browser.zoom, browser.height * 0.5) : -1
            Layout.topMargin: browser.grid ? 12 : 6
            Layout.leftMargin: browser.grid ? 14 : 0
            Layout.rightMargin: browser.grid ? 14 : 0
            clip: true
            activeFocusOnTab: true
            focus: true
            model: browser.files
            currentIndex: -1
            flow: browser.gallery ? GridView.FlowTopToBottom : GridView.FlowLeftToRight
            cellWidth: browser.gallery ? 114 * browser.zoom : browser.tiled ? Math.max(1, Math.floor(width / Math.max(1, Math.floor(width / (148 * browser.zoom))))) : Math.max(1, width)
            cellHeight: browser.gallery ? Math.max(1, height) : browser.tiled ? browser.rowHeight + 89 * browser.zoom : browser.rowHeight
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            Accessible.name: qsTr("Folder contents")
            ScrollBar.vertical: ShellScrollBar {}
            onCurrentIndexChanged: browser.files.rememberSelection(currentIndex)
            Keys.onReturnPressed: browser.openSelection()
            Keys.onEnterPressed: browser.openSelection()
            Keys.onEscapePressed: browser.select(-1)
            Keys.onMenuPressed: {
                if (currentItem)
                    browser.contextRequested(currentItem.mapToItem(browser, 10, 10).x, currentItem.mapToItem(browser, 10, 10).y);
                else
                    browser.contextRequested(10, y + 10);
            }
            Keys.onPressed: event => {
                if (!browser.activePane || !count || (event.modifiers & Qt.AltModifier))
                    return;
                const columns = Math.max(1, Math.floor(width / cellWidth));
                let next = currentIndex;
                switch (event.key) {
                case Qt.Key_Home: next = 0; break;
                case Qt.Key_End: next = count - 1; break;
                case Qt.Key_Down: next += columns; break;
                case Qt.Key_Up: next -= columns; break;
                case Qt.Key_Right: next += effectiveLayoutDirection === Qt.RightToLeft ? -1 : 1; break;
                case Qt.Key_Left: next += effectiveLayoutDirection === Qt.RightToLeft ? 1 : -1; break;
                case Qt.Key_Space:
                    if (event.modifiers & Qt.ControlModifier)
                        browser.select(Math.max(0, currentIndex), Qt.ControlModifier);
                    else
                        browser.preview();
                    event.accepted = true;
                    return;
                default: return;
                }
                if (currentIndex < 0 && event.key !== Qt.Key_End)
                    next = 0;
                next = Math.max(0, Math.min(count - 1, next));
                if (event.modifiers & Qt.ControlModifier)
                    currentIndex = next;
                else
                    browser.select(next, event.modifiers);
                event.accepted = true;
            }

            TapHandler {
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onTapped: (point, button) => {
                    if (view.indexAt(point.position.x + view.contentX, point.position.y + view.contentY) !== -1)
                        return;
                    browser.focusView();
                    browser.select(-1);
                    if (button === Qt.RightButton)
                        browser.contextRequested(view.mapToItem(browser, point.position).x, view.mapToItem(browser, point.position).y);
                }
            }

            delegate: ShellItemDelegate {
                id: tile
                required property int index
                required property string fileName
                required property bool isFolder
                required property bool isLink
                required property string sizeText
                required property string typeName
                required property string ownerName
                required property string permissions
                required property double byteSize
                required property date modified
                required property string kind

                objectName: "file-" + index
                width: view.cellWidth
                height: view.cellHeight
                selectedOption: browser.rows.includes(index) || browser.hoveredFolder === index
                padding: browser.tiled ? 6 : 12
                background: Item {
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: browser.tiled ? 6 : 0
                        anchors.rightMargin: anchors.leftMargin
                        anchors.topMargin: browser.tiled ? 4 : 1
                        anchors.bottomMargin: anchors.topMargin
                        radius: browser.tiled ? 13 : ControlMetrics.fieldRadius
                        color: tile.selectedOption ? ShellTheme.selection(browser.accent)
                            : tile.hovered ? ShellTheme.surfaceHover : "transparent"
                        border.width: tile.selectedOption && ControlMetrics.highContrast ? 1 : 0
                        border.color: browser.accent
                    }
                }
                focusPolicy: Qt.NoFocus
                Accessible.name: fileName
                Accessible.description: isLink ? qsTr("Symbolic link") : isFolder ? qsTr("Folder") : sizeText
                Accessible.onPressAction: browser.files.activate(index)
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: mouse => {
                        browser.focusView();
                        if (mouse.button === Qt.RightButton) {
                            if (!browser.rows.includes(tile.index))
                                browser.select(tile.index);
                            const pos = tile.mapToItem(browser, mouse.x, mouse.y);
                            browser.contextRequested(pos.x, pos.y);
                        } else {
                            browser.select(tile.index, mouse.modifiers);
                            if (browser.options.singleClick && !mouse.modifiers)
                                browser.files.activate(tile.index);
                        }
                    }
                    onDoubleClicked: mouse => {
                        if (!browser.options.singleClick && mouse.button === Qt.LeftButton && !mouse.modifiers)
                            browser.files.activate(tile.index);
                    }
                }
                DragHandler {
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    onActiveChanged: if (active) browser.startDrag(tile.index)
                }
                ToolTip.visible: hovered && caption.truncated
                ToolTip.delay: 650
                ToolTip.text: tile.fileName.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                contentItem: GridLayout {
                    columns: browser.tiled ? 1 : 7
                    columnSpacing: 10
                    rowSpacing: 4
                    Item {
                        Layout.alignment: Qt.AlignCenter
                        Layout.topMargin: browser.grid ? 20 * browser.zoom : 0
                        Layout.preferredHeight: Math.round((browser.tiled ? (browser.gallery ? 44 : 60) : 25) * browser.zoom)
                        Layout.preferredWidth: browser.tiled && !browser.gallery ? 90 * browser.zoom : Layout.preferredHeight
                        FileIcon {
                            anchors.fill: parent
                            visible: !thumbImage.ready
                            name: tile.kind
                            emblem: tile.isFolder && browser.tiled ? browser.emblem(tile.fileName) : ""
                            link: tile.isLink
                            ink: tile.kind === "pdf" ? ShellTheme.error
                                : tile.kind === "image" ? ShellTheme.success : ShellTheme.accentText
                        }
                        Rectangle {
                            visible: browser.grid && thumbImage.ready
                            anchors.centerIn: parent
                            width: thumbImage.paintedWidth + 4
                            height: thumbImage.paintedHeight + 4
                            radius: 5
                            color: ShellTheme.isLight ? ShellTheme.canvas : ShellTheme.onSurface
                            border.color: ShellTheme.divider
                        }
                        MediaImage {
                            id: thumbImage
                            objectName: "thumbnail-" + tile.index
                            anchors.fill: parent
                            thumbnail: true
                            kind: tile.kind
                            revision: tile.modified.getTime()
                            limitMiB: browser.limit(kind)
                            path: browser.automatic(tile.kind, tile.byteSize) && !tile.isLink && !tile.isFolder
                                && !tile.fileName.startsWith(".") && !browser.files.path.includes("/.")
                                && tile.y < view.contentY + view.height && tile.y + tile.height > view.contentY
                                && tile.x < view.contentX + view.width && tile.x + tile.width > view.contentX
                                ? browser.prefix + tile.fileName : ""
                        }
                    }
                    Label {
                        id: caption
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.alignment: browser.tiled ? Qt.AlignTop : Qt.AlignVCenter
                        Layout.preferredHeight: browser.tiled && !browser.gallery ? 40 * browser.zoom : implicitHeight
                        text: tile.fileName
                        textFormat: Text.PlainText
                        font.pixelSize: Math.round(14 * Math.min(1.5, browser.zoom))
                        font.weight: tile.selectedOption ? Font.DemiBold : Font.Normal
                        color: tile.selectedOption ? browser.accent : ShellTheme.onSurface
                        maximumLineCount: browser.tiled && !browser.gallery ? 2 : 1
                        horizontalAlignment: browser.tiled ? Text.AlignHCenter : Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: browser.tiled ? Text.WrapAnywhere : Text.NoWrap
                        elide: browser.tiled ? Text.ElideRight : Text.ElideMiddle
                    }
                    ColumnLabel { visible: !browser.tiled && browser.showType; span: 120; text: tile.typeName }
                    ColumnLabel { visible: !browser.tiled && browser.showOwner; span: 90; text: tile.ownerName }
                    ColumnLabel { visible: !browser.tiled && browser.showPermissions; span: 92; text: tile.permissions }
                    Label {
                        visible: !browser.tiled && browser.showDate
                        Layout.preferredWidth: browser.dateWidth
                        Layout.minimumWidth: browser.dateWidth
                        text: isNaN(tile.modified.getTime()) ? "—" : ShellTime.formatDateTime(tile.modified, ShellTime.showSeconds)
                        color: ShellTheme.onSurfaceMuted
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                    Label {
                        visible: !browser.tiled && browser.showSize
                        Layout.preferredWidth: browser.sizeWidth
                        Layout.minimumWidth: browser.sizeWidth
                        text: tile.isFolder ? "—" : tile.sizeText
                        color: ShellTheme.onSurfaceMuted
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                }
                Rectangle {
                    visible: view.currentIndex === tile.index && view.activeFocus && (ControlMetrics.highContrast || browser.multiple || !tile.selectedOption)
                    anchors.fill: parent
                    color: "transparent"
                    border.color: ControlMetrics.focusColor
                    border.width: ControlMetrics.focusWidth
                    radius: ControlMetrics.fieldRadius
                }
            }

            DropArea {
                id: target
                objectName: "fileDrop"
                parent: view
                anchors.fill: parent
                z: 5
                onEntered: drag => {
                    if (!drag.hasUrls || !browser.files.valid || !(drag.supportedActions & Qt.CopyAction)) {
                        drag.accepted = false;
                        return;
                    }
                    browser.hoveredFolder = browser.folderAt(drag.x, drag.y);
                    drag.accept(Qt.CopyAction);
                }
                onPositionChanged: drag => browser.hoveredFolder = browser.folderAt(drag.x, drag.y)
                onExited: browser.hoveredFolder = -2
                onDropped: drop => {
                    const folder = browser.folderAt(drop.x, drop.y);
                    browser.hoveredFolder = -2;
                    // Native drops can lose their source object. Only the active
                    // selection can be moved, and the incoming paths must match.
                    const outgoing = dragSource.Drag.mimeData["text/uri-list"];
                    const urls = drop.urls;
                    const internal = dragSource.Drag.active && browser.dragItems.length > 0
                        && (!drop.source || drop.source === dragSource)
                        && outgoing?.length === urls.length
                        && outgoing.every((url, i) => String(url) === String(urls[i]));
                    const sources = internal ? browser.dragItems : browser.actions.dropSources(urls);
                    if (sources.length) {
                        drop.accept(Qt.CopyAction);
                        browser.dropRequested(sources, folder, internal);
                    } else {
                        drop.accepted = false;
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    visible: browser.hoveredFolder === -1
                    color: "transparent"
                    radius: ControlMetrics.fieldRadius
                    border.color: ControlMetrics.focusColor
                    border.width: ControlMetrics.focusWidth
                }
            }

            Label {
                visible: !view.count
                anchors.centerIn: parent
                width: parent.width - 24
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 15
                text: browser.files.busy ? qsTr("Loading…") : browser.files.valid
                    ? browser.files.filter ? qsTr("No matching items") : qsTr("This folder is empty") : qsTr("Choose a folder from Places")
            }
        }
    }
}
