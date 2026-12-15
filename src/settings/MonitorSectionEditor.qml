pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root
    required property var settings
    required property Flickable viewport
    signal edited(string key, var value)

    readonly property var ids: SystemMonitorWidgetSettings.defaults.sectionOrder.split(",")
    readonly property var order: settings.sectionOrder.split(",")
    readonly property var expanded: settings.expandedSections.split(",")
    readonly property var labels: ({
        cpu: qsTr("CPU"), memory: qsTr("Memory"), storage: qsTr("Storage"),
        sensors: qsTr("Hardware sensors"), gpu: qsTr("GPU"),
        virtualMachines: qsTr("Virtual machines"), applications: qsTr("Top Applications")
    })
    readonly property bool narrow: width < 390
    readonly property int rowHeight: narrow ? 78 : 46
    readonly property int showWidth: narrow ? 56 : 80
    readonly property int expandWidth: narrow ? 84 : 112
    readonly property int arrowWidth: narrow ? 30 : 36
    spacing: 4

    property int moving: -1
    property real origin: 0
    property real pointerY: 0
    readonly property real dragTop: Math.max(0, Math.min((ids.length - 1) * rowHeight,
        moving * rowHeight + pointerY + viewport.contentY - origin))
    readonly property int destination: Math.round(dragTop / rowHeight)
    onEnabledChanged: if (!enabled) moving = -1

    function position(index: int): real {
        if (moving === -1)
            return index * rowHeight;
        if (index === moving)
            return dragTop;
        if (index > moving && index <= destination)
            return (index - 1) * rowHeight;
        if (index < moving && index >= destination)
            return (index + 1) * rowHeight;
        return index * rowHeight;
    }

    function reveal(row: Item): void {
        const top = row.mapToItem(viewport.contentItem, 0, 0).y;
        viewport.contentY = Math.max(0, Math.min(top, Math.max(viewport.contentY, top + row.height - viewport.height)));
    }

    function move(from: int, to: int, keyboard: bool): void {
        if (!enabled || from < 0 || to < 0 || to >= order.length || to === from)
            return;
        const next = order.slice();
        next.splice(to, 0, next.splice(from, 1)[0]);
        edited("sectionOrder", next.join(","));
        const row = rows.itemAt(to) as SectionRow;
        row.handle.forceActiveFocus(keyboard ? Qt.TabFocusReason : Qt.MouseFocusReason);
        reveal(row);
    }

    Timer {
        interval: 16
        repeat: true
        running: root.moving >= 0 && (root.pointerY < 30 || root.pointerY > root.viewport.height - 30)
        onTriggered: {
            const view = root.viewport;
            const top = list.mapToItem(view.contentItem, 0, 0).y;
            if (root.pointerY < 30 && view.contentY > top)
                view.contentY = Math.max(top, view.contentY - 6);
            else if (root.pointerY > view.height - 30 && view.contentY + view.height < top + list.height)
                view.contentY = Math.min(top + list.height - view.height, view.contentY + 6);
        }
    }

    Label {
        text: qsTr("Panel sections")
        font.pixelSize: 15
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: qsTr("Drag the handles or use the arrows to change the order.")
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }
    component Heading: Label {
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        Layout.minimumWidth: 0
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 0
        Heading { Layout.fillWidth: true; text: root.narrow ? "" : qsTr("Section"); horizontalAlignment: Text.AlignLeft }
        Heading { Layout.preferredWidth: root.showWidth; text: qsTr("Show") }
        Heading { Layout.preferredWidth: root.expandWidth; text: qsTr("Start expanded") }
        Heading { Layout.preferredWidth: 2 * root.arrowWidth; text: qsTr("Move") }
    }
    Item {
        id: list
        Layout.fillWidth: true
        implicitHeight: root.ids.length * root.rowHeight

        // The seven slots keep their tab order while the dragged row previews its destination.
        Repeater {
            id: rows
            model: root.ids.length
            delegate: SectionRow {
                width: list.width
                height: root.rowHeight
                y: root.position(index)
            }
        }
    }
    component SectionRow: FocusScope {
        id: row
        required property int index
        readonly property string section: root.order[index]
        readonly property string title: root.labels[section]
        readonly property string key: "show" + section.charAt(0).toUpperCase() + section.slice(1)
        readonly property bool dragging: root.moving === index
        property alias handle: grip
        z: dragging ? 1 : 0
        onActiveFocusChanged: if (activeFocus && root.moving < 0) root.reveal(row)

        Rectangle {
            anchors.fill: parent
            anchors.bottomMargin: 2
            radius: ControlMetrics.fieldRadius
            color: row.dragging ? ShellTheme.primaryContainer : ShellTheme.well
            border.width: row.dragging ? 1 : 0
            border.color: ShellTheme.primary
        }
        GridLayout {
            anchors.fill: parent
            columns: 6
            columnSpacing: 0
            rowSpacing: 0
            Control {
                id: grip
                objectName: "monitorSectionDrag-" + row.section
                Layout.preferredWidth: 34
                Layout.preferredHeight: 34
                focusPolicy: Qt.StrongFocus
                Accessible.role: Accessible.Grip
                Accessible.name: qsTr("Move %1").arg(row.title)
                Accessible.description: qsTr("Use the Up and Down keys to reorder this section.")
                Keys.onUpPressed: root.move(row.index, row.index - 1, true)
                Keys.onDownPressed: root.move(row.index, row.index + 1, true)
                Keys.onEscapePressed: event => {
                    event.accepted = row.dragging;
                    if (event.accepted)
                        root.moving = -1;
                }
                background: ControlSurface {
                    flat: true
                    hovered: drag.containsMouse
                    focused: grip.visualFocus
                }
                Grid {
                    anchors.centerIn: parent
                    columns: 2
                    spacing: 3
                    Repeater {
                        model: 6
                        Rectangle {
                            width: 3
                            height: 3
                            radius: 1.5
                            color: row.dragging ? ShellTheme.primaryContainerForeground : ShellTheme.onSurfaceMuted
                        }
                    }
                }
                MouseArea {
                    id: drag
                    anchors.fill: parent
                    preventStealing: true
                    hoverEnabled: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    onPressed: mouse => {
                        root.viewport.cancelFlick();
                        root.pointerY = mapToItem(root.viewport, mouse.x, mouse.y).y;
                        root.origin = root.pointerY + root.viewport.contentY;
                        root.moving = row.index;
                        grip.forceActiveFocus(Qt.MouseFocusReason);
                    }
                    onPositionChanged: mouse => {
                        if (row.dragging)
                            root.pointerY = mapToItem(root.viewport, mouse.x, mouse.y).y;
                    }
                    onReleased: mouse => {
                        if (!row.dragging)
                            return;
                        const point = mapToItem(root.viewport, mouse.x, mouse.y);
                        const to = root.destination;
                        root.moving = -1;
                        if (root.viewport.contains(point))
                            root.move(row.index, to, false);
                    }
                    onCanceled: root.moving = -1
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.columnSpan: root.narrow ? 5 : 1
                text: row.title
                color: row.dragging ? ShellTheme.primaryContainerForeground
                    : shown.checked ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                elide: Text.ElideRight
            }
            Item { visible: root.narrow; Layout.columnSpan: 2; Layout.fillWidth: true }
            ShellSwitch {
                id: shown
                objectName: "componentSettingBoolean-" + row.key
                Layout.preferredWidth: root.showWidth
                Layout.minimumWidth: 0
                checked: root.settings[row.key] === true
                Accessible.name: qsTr("Show %1").arg(row.title)
                onClicked: root.edited(row.key, checked)
            }
            ShellCheckBox {
                objectName: "monitorSectionExpanded-" + row.section
                Layout.preferredWidth: root.expandWidth
                Layout.minimumWidth: 0
                Layout.preferredHeight: 38
                enabled: shown.checked
                checked: root.expanded.includes(row.section)
                Accessible.name: qsTr("Start %1 expanded").arg(row.title)
                onClicked: root.edited("expandedSections", root.ids.filter(
                    id => id === row.section ? checked : root.expanded.includes(id)).join(","))
            }
            Repeater {
                model: [-1, 1]
                delegate: ShellToolButton {
                    required property int modelData
                    objectName: (modelData < 0 ? "monitorSectionUp-" : "monitorSectionDown-") + row.section
                    Layout.preferredWidth: root.arrowWidth
                    Layout.minimumWidth: 0
                    text: modelData < 0 ? "↑" : "↓"
                    Accessible.name: modelData < 0 ? qsTr("Move %1 up").arg(row.title) : qsTr("Move %1 down").arg(row.title)
                    enabled: modelData < 0 ? row.index > 0 : row.index < root.ids.length - 1
                    onClicked: root.move(row.index, row.index + modelData, visualFocus)
                }
            }
        }
    }
}
