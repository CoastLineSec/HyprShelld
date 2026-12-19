pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: browser
    required property var files
    required property bool grid
    readonly property int row: view.currentIndex
    readonly property var selected: row < 0 ? null : files.entry(row)
    readonly property bool showDate: width >= 520
    readonly property int dateWidth: width >= 680 ? 210 : 164
    readonly property int sizeWidth: width >= 460 ? 108 : 78
    readonly property int rowHeight: ControlMetrics.precise ? 38 : ControlMetrics.fluid ? 48 : 44
    signal contextRequested(real x, real y)
    spacing: 0

    function focusView() { view.forceActiveFocus(); }

    function select(index) {
        view.currentIndex = index;
        if (index >= 0)
            view.positionViewAtIndex(index, GridView.Contain);
    }

    function openSelection() {
        if (row >= 0 && !files.busy)
            files.activate(row);
    }

    onGridChanged: Qt.callLater(() => select(row))

    Connections {
        target: browser.files
        function onModelAboutToBeReset() { view.currentIndex = -1; }
        function onSelectRow(row) {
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
        keyNavigationEnabled: true
        keyNavigationWraps: false
        Accessible.name: qsTr("Folder contents")
        ScrollBar.vertical: ShellScrollBar {}
        onCurrentIndexChanged: browser.files.rememberSelection(currentIndex)
        Keys.onReturnPressed: browser.openSelection()
        Keys.onEnterPressed: browser.openSelection()
        Keys.onEscapePressed: browser.select(-1)
        Keys.onMenuPressed: {
            if (currentItem)
                browser.contextRequested(currentItem.x + 10, currentItem.y - contentY + y + 10);
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                browser.select(event.key === Qt.Key_Home && count > 0 ? 0 : count - 1);
                event.accepted = true;
            } else if (currentIndex < 0 && count && (event.key === Qt.Key_Down || event.key === Qt.Key_Right)) {
                browser.select(0);
                event.accepted = true;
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
            selectedOption: view.currentIndex === index
            padding: browser.grid ? 6 : 12
            focusPolicy: Qt.NoFocus
            Accessible.name: fileName
            Accessible.description: isLink ? qsTr("Symbolic link") : isFolder ? qsTr("Folder") : sizeText
            Accessible.onPressAction: browser.files.activate(index)
            onClicked: {
                browser.focusView();
                browser.select(index);
            }
            onDoubleClicked: browser.files.activate(index)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: point => {
                    browser.focusView();
                    browser.select(tile.index);
                    const pos = tile.mapToItem(browser, point.position);
                    browser.contextRequested(pos.x, pos.y);
                }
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
                visible: tile.selectedOption && view.activeFocus && ControlMetrics.highContrast
                anchors.fill: parent
                color: "transparent"
                border.color: ControlMetrics.focusColor
                border.width: ControlMetrics.focusWidth
                radius: ControlMetrics.fieldRadius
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
