pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

FocusScope {
    id: root
    required property var windows
    required property Component preview
    signal chosen(var windowData)
    signal dismissed()
    readonly property int edge: Math.min(96, Math.round(width * 0.06))
    readonly property int columns: {
        const count = windows.length;
        const desired = Math.round(Math.sqrt(count * width / Math.max(1, height) / 1.65));
        return Math.max(1, Math.min(count, desired, Math.floor((width - 2 * edge) / 190)));
    }
    readonly property int rows: Math.max(1, Math.ceil(windows.length / columns))
    readonly property int availableHeight: Math.max(1, height - 32)
    property bool keyboardSelection: false

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(ShellTheme.sidebar, ShellTheme.isLight ? 0.8 : 0.78)
    }
    focus: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Window overview")
    MouseArea {
        anchors.fill: parent
        onClicked: root.dismissed()
    }
    Label {
        anchors.centerIn: parent
        visible: root.windows.length === 0
        text: qsTr("No windows on this display")
        color: ShellTheme.onSurface
        font.pixelSize: 18
        font.weight: Font.DemiBold
    }

    GridView {
        id: grid
        objectName: "overviewWindows"
        anchors.centerIn: parent
        width: Math.max(1, root.width - 2 * root.edge)
        height: Math.min(root.availableHeight, cellHeight * root.rows)
        cellWidth: Math.floor(width / root.columns)
        cellHeight: Math.min(root.availableHeight, Math.max(136, Math.min(
            Math.floor(root.availableHeight / root.rows), cellWidth * 0.86, 560)))
        model: root.windows
        cacheBuffer: 0
        clip: true
        focus: true
        keyNavigationEnabled: false
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        ScrollBar.vertical: ShellScrollBar {}
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape) {
                root.dismissed();
            } else if (count > 0) {
                let next = Math.max(0, currentIndex);
                switch (event.key) {
                case Qt.Key_Return:
                case Qt.Key_Enter:
                case Qt.Key_Space:
                    root.chosen(root.windows[next]);
                    break;
                case Qt.Key_Home: next = 0; break;
                case Qt.Key_End: next = count - 1; break;
                case Qt.Key_Tab: next = (next + 1) % count; break;
                case Qt.Key_Backtab: next = (next + count - 1) % count; break;
                case Qt.Key_Up: next -= root.columns; break;
                case Qt.Key_Down: next += root.columns; break;
                case Qt.Key_Left: next += effectiveLayoutDirection === Qt.RightToLeft ? 1 : -1; break;
                case Qt.Key_Right: next += effectiveLayoutDirection === Qt.RightToLeft ? -1 : 1; break;
                default: return;
                }
                root.keyboardSelection = true;
                currentIndex = Math.max(0, Math.min(count - 1, next));
                positionViewAtIndex(currentIndex, GridView.Contain);
            } else {
                return;
            }
            event.accepted = true;
        }
        delegate: AbstractButton {
            id: tile
            required property int index
            required property var modelData
            readonly property int rowItems: Math.min(root.columns, grid.count - Math.floor(index / root.columns) * root.columns)
            readonly property bool selectedTile: hovered || (root.keyboardSelection && GridView.isCurrentItem)
            objectName: "overviewWindow" + index
            width: grid.cellWidth
            height: grid.cellHeight
            transform: Translate {
                x: (root.columns - tile.rowItems) * grid.cellWidth / 2
                    * (grid.effectiveLayoutDirection === Qt.RightToLeft ? -1 : 1)
            }
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            Accessible.name: caption.text
            Accessible.description: qsTr("Switch to this window")
            onClicked: root.chosen(modelData)
            Rectangle {
                anchors.fill: parent
                anchors.margins: 2
                color: "transparent"
                radius: ControlMetrics.menuRadius
                border.width: tile.selectedTile ? ControlMetrics.focusWidth : 0
                border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.windowFocus
            }
            Loader {
                anchors.fill: parent
                anchors.topMargin: 8
                anchors.bottomMargin: 28
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                property var windowData: tile.modelData
                sourceComponent: root.preview
            }
            Label {
                id: caption
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(1, parent.width - 26)
                text: tile.modelData?.title || tile.modelData?.appId || qsTr("Window")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: 14
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
