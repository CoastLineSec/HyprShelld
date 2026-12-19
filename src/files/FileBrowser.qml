pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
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
    readonly property var selected: row < 0 ? null : files.entry(row)
    readonly property bool showDate: width >= 520
    readonly property int dateWidth: width >= 680 ? 210 : 164
    readonly property int sizeWidth: width >= 460 ? 108 : 78
    readonly property int rowHeight: ControlMetrics.precise ? 38 : ControlMetrics.fluid ? 48 : 44
    signal contextRequested(real x, real y)
    spacing: 0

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

    onGridChanged: Qt.callLater(() => {
        if (view.currentIndex >= 0)
            view.positionViewAtIndex(view.currentIndex, GridView.Contain);
    })

    Connections {
        target: browser.files
        property var previous: []
        function onModelAboutToBeReset() {
            previous = browser.multiple ? browser.files.snapshot(browser.rows) : [];
            view.currentIndex = -1;
            browser.rows = [];
        }
        function onSelectRow(row) {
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

    RowLayout {
        visible: !browser.grid
        Layout.fillWidth: true
        Layout.leftMargin: 12
        Layout.rightMargin: 12
        Layout.preferredHeight: 36
        Layout.maximumHeight: 36
        spacing: 10
        SortHeader { Layout.fillWidth: true; keyName: "name"; title: qsTr("Name") }
        SortHeader {
            visible: browser.showDate
            Layout.preferredWidth: browser.dateWidth
            keyName: "modified"
            title: qsTr("Modified")
        }
        SortHeader {
            Layout.preferredWidth: browser.sizeWidth
            keyName: "size"
            title: qsTr("Size")
        }
    }
    Rectangle { visible: !browser.grid; Layout.fillWidth: true; Layout.preferredHeight: 1; color: ControlMetrics.highContrast ? ShellTheme.outlineStrong : Qt.alpha(ShellTheme.outline, 0.45) }

    GridView {
        id: view
        objectName: "fileItems"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.topMargin: 6
        clip: true
        activeFocusOnTab: true
        focus: true
        model: browser.files
        currentIndex: -1
        cellWidth: browser.grid ? Math.floor(width / Math.max(1, Math.floor(width / 128))) : Math.max(1, width)
        cellHeight: browser.grid ? browser.rowHeight + 86 : browser.rowHeight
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
                browser.contextRequested(currentItem.x + 10, currentItem.y - contentY + y + 10);
            else
                browser.contextRequested(10, y + 10);
        }
        Keys.onPressed: event => {
            if (!count || (event.modifiers & Qt.AltModifier))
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
                browser.select(Math.max(0, currentIndex), Qt.ControlModifier);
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
                    browser.contextRequested(point.position.x, point.position.y + view.y);
            }
        }

        delegate: ShellItemDelegate {
            id: tile
            required property int index
            required property string fileName
            required property bool isFolder
            required property bool isLink
            required property string sizeText
            required property date modified
            required property string kind

            objectName: "file-" + index
            width: view.cellWidth
            height: view.cellHeight
            selectedOption: browser.rows.includes(index) || browser.hoveredFolder === index
            padding: browser.grid ? 6 : 12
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
                    }
                }
                onDoubleClicked: mouse => {
                    if (mouse.button === Qt.LeftButton && !mouse.modifiers)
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
                columns: browser.grid ? 1 : 4
                columnSpacing: 10
                rowSpacing: 4
                FileIcon {
                    name: tile.kind
                    link: tile.isLink
                    Layout.alignment: Qt.AlignCenter
                    Layout.preferredHeight: browser.grid ? 60 : 25
                    Layout.preferredWidth: Layout.preferredHeight
                    ink: tile.kind === "pdf" ? ShellTheme.error
                        : tile.kind === "image" ? ShellTheme.success : ShellTheme.accentText
                }
                Label {
                    id: caption
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: browser.grid ? Qt.AlignTop : Qt.AlignVCenter
                    Layout.preferredHeight: browser.grid ? 40 : implicitHeight
                    text: tile.fileName
                    textFormat: Text.PlainText
                    font.pixelSize: 14
                    font.weight: tile.selectedOption ? Font.DemiBold : Font.Normal
                    color: tile.selectedOption ? ShellTheme.accentText : ShellTheme.onSurface
                    maximumLineCount: browser.grid ? 2 : 1
                    horizontalAlignment: browser.grid ? Text.AlignHCenter : Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: browser.grid ? Text.WrapAnywhere : Text.NoWrap
                    elide: browser.grid ? Text.ElideRight : Text.ElideMiddle
                }
                Label {
                    visible: !browser.grid && browser.showDate
                    Layout.preferredWidth: browser.dateWidth
                    Layout.minimumWidth: browser.dateWidth
                    text: isNaN(tile.modified.getTime()) ? "—" : ShellTime.formatDateTime(tile.modified, ShellTime.showSeconds)
                    color: ShellTheme.onSurfaceMuted
                    elide: Text.ElideRight
                    font.pixelSize: 12
                }
                Label {
                    visible: !browser.grid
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
                ? qsTr("This folder is empty") : qsTr("Choose a folder from Places")
        }
    }
}
